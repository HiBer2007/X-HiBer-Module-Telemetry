// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    test_encode_ring.cpp
 * @brief   主机单测：编码 / 环形缓冲 / 遥测服务全链路（X-HiBer-OS 与 X-HiBer-UART 用桩）。
 *
 * 编译（在仓库根目录）：
 *   g++ -std=c++20 -O2 -Wall -Wextra -I include -I <X-HiBer-OS>/Interface/include \
 *       -I <X-HiBer-UART>/include tests/test_encode_ring.cpp tests/xh_stubs.cpp \
 *       src/encode.cpp src/telemetry.cpp src/transports/uart.cpp -o build/test_encode_ring
 */
#include <cstdio>
#include <cstring>
#include <vector>

#include "xh_telemetry.hpp"
#include "xh_telemetry_cans.hpp"
#include "xh_telemetry.h"
#include "transports/xh_transport_uart.hpp"

using namespace XH::Telemetry::v1;

/* 桩侧测试辅助（xh_stubs.cpp 提供） */
extern "C"
{
void XH_TEST_AdvanceTick(uint32_t ms);
void XH_TEST_SetUartAccept(bool accept);
const uint8_t* XH_TEST_UartData(uint32_t* len);
void XH_TEST_UartClear(void);
}

static int g_fail = 0;

static void Check(bool ok, const char* what)
{
    if (!ok)
    {
        std::printf("FAIL: %s\n", what);
        g_fail++;
    }
}

static void TestJustFloat()
{
    const float values[2] = {1.0f, -2.5f};
    uint8_t out[16] = {};
    const size_t n = EncodeJustFloat(values, 2, out);
    Check(n == 12, "JustFloat size");
    const uint8_t expected[12] = {0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0, 0x00, 0x00, 0x80,
                                   0x7F};
    Check(std::memcmp(out, expected, sizeof(expected)) == 0, "JustFloat bytes");
}

static void TestFireWater()
{
    const float values[2] = {1.0f, -2.5f};
    uint8_t out[64] = {};
    const size_t n = EncodeFireWater("bal", values, 2, out, sizeof(out));
    const char* expected = "bal:1,-2.5\n";
    Check(n == std::strlen(expected), "FireWater size");
    Check(std::memcmp(out, expected, n) == 0, "FireWater text");

    Check(EncodeFireWater("bal", values, 2, out, 4) == 0, "FireWater buffer full");
}

static void TestRing()
{
    float storage[4] = {};
    SpscRing<float> ring;
    ring.Init(storage, 4);
    Check(ring.Capacity() == 4, "ring capacity");

    const float a[3] = {1, 2, 3};
    Check(ring.PushBulk(a, 3), "ring push 3");
    Check(ring.Available() == 3, "ring available");
    Check(!ring.PushBulk(a, 3), "ring overflow drop");
    Check(ring.Dropped() == 3, "ring dropped count");

    Check(ring.PeekAt(0)[0] == 1.0f, "ring peek 0");
    Check(ring.ContiguousAt(0) == 3, "ring contiguous before wrap");
    ring.Commit(3);
    Check(ring.Available() == 0, "ring drained");

    const float b[4] = {4, 5, 6, 7};
    Check(ring.PushBulk(b, 4), "ring push 4");
    Check(ring.ContiguousAt(0) == 1, "ring wrap split point");
    ring.Commit(2);
    Check(ring.Available() == 2, "ring after commit");
}

/* ---------------------- 遥测服务全链路（C++ 接口） ---------------------- */

static std::vector<uint8_t> g_capture;

class CaptureTransport final : public Transport
{
 public:
    bool Write(const uint8_t* data, size_t len) override
    {
        g_capture.insert(g_capture.end(), data, data + len);
        return true;
    }
    size_t Mtu() const override { return 512U; }
};

static void TestServiceJustFloat()
{
    static CaptureTransport capture;

    auto& telemetry = Telemetry::Instance();
    Check(telemetry.Init({.period_ms = 1, .cpu_budget_us = 1000}), "telemetry init");

    Pipe* pipe = telemetry.CreatePipe({.name = "bal",
                                       .channels = nullptr,
                                       .channel_count = 2,
                                       .protocol = Protocol::kJustFloat,
                                       .transport = &capture,
                                       .period_ms = 1,
                                       .ring_frames = 8});
    Check(pipe != nullptr, "create pipe");
    Check(telemetry.Start(), "telemetry start");

    const float values[2] = {1.0f, -2.5f};
    Check(pipe->Push(values, 2), "pipe push");

    XH_TEST_AdvanceTick(10);
    telemetry.Poll();

    const uint8_t expected[12] = {0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0, 0x00, 0x00, 0x80,
                                  0x7F};
    Check(g_capture.size() == sizeof(expected), "flushed frame size");
    Check(std::memcmp(g_capture.data(), expected, sizeof(expected)) == 0, "flushed frame bytes");
    Check(pipe->queued() == 0, "pipe drained");
    Check(pipe->dropped() == 0, "pipe no drop");
}

static void TestServiceFireWater()
{
    static CaptureTransport capture;
    g_capture.clear();

    Pipe* pipe = Telemetry::Instance().CreatePipe({.name = "fw",
                                                   .channels = nullptr,
                                                   .channel_count = 2,
                                                   .protocol = Protocol::kFireWater,
                                                   .transport = &capture,
                                                   .period_ms = 1,
                                                   .ring_frames = 8});
    Check(pipe != nullptr, "create firewater pipe");

    const float values[2] = {1.0f, -2.5f};
    Check(pipe->Push(values, 2), "firewater push");

    XH_TEST_AdvanceTick(10);
    Telemetry::Instance().Poll();

    const char* expected = "fw:1,-2.5\n";
    Check(g_capture.size() == std::strlen(expected), "firewater flushed size");
    Check(std::memcmp(g_capture.data(), expected, g_capture.size()) == 0, "firewater flushed text");
}

/* ---------------------- 遥测服务全链路（C 接口 + UART 出口） ---------------------- */

static void TestCApiUart()
{
    Check(XH_TELEMETRY_v1_Init(nullptr), "c init default");

    void* port = reinterpret_cast<void*>(0x10);
    XH_TELEMETRY_Transport* tr = XH_TELEMETRY_v1_UartTransport(port);
    Check(tr != nullptr, "c uart transport");
    Check(XH_TELEMETRY_v1_UartTransport(port) == tr, "c uart transport reuse");

    XH_TELEMETRY_PipeCfg pc{};
    pc.name = "cpipe";
    pc.channel_count = 1;
    pc.protocol = XH_TELEMETRY_PROTOCOL_JUSTFLOAT;
    pc.transport = tr;
    pc.period_ms = 1;
    pc.ring_frames = 8;
    XH_TELEMETRY_Pipe* pipe = XH_TELEMETRY_v1_CreatePipe(&pc);
    Check(pipe != nullptr, "c create pipe");
    Check(XH_TELEMETRY_v1_Start(), "c start");

    const float values[1] = {3.5f};
    Check(XH_TELEMETRY_v1_PushF32(pipe, values, 1), "c push");

    XH_TEST_SetUartAccept(true);
    XH_TEST_UartClear();
    XH_TEST_AdvanceTick(10);
    XH_TELEMETRY_v1_Poll();

    const uint8_t expected[8] = {0x00, 0x00, 0x60, 0x40, 0x00, 0x00, 0x80, 0x7F};
    uint32_t len = 0;
    const uint8_t* data = XH_TEST_UartData(&len);
    Check(len == 8, "uart flushed len");
    Check((data != nullptr) && (std::memcmp(data, expected, 8) == 0), "uart flushed bytes");
    Check(XH_TELEMETRY_v1_PipeQueued(pipe) == 0, "uart pipe drained");

    /* 出口失败路径：UART 写拒绝 → 数据留在管道里下一周期重试 */
    XH_TEST_SetUartAccept(false);
    XH_TEST_UartClear();
    XH_TELEMETRY_v1_PushF32(pipe, values, 1);
    XH_TEST_AdvanceTick(10);
    XH_TELEMETRY_v1_Poll();
    Check(XH_TELEMETRY_v1_PipeQueued(pipe) == 1, "uart busy keeps frame");
    Check(XH_TELEMETRY_v1_PipeDropped(pipe) == 0, "no drop on retry");

    XH_TEST_SetUartAccept(true);
    XH_TEST_AdvanceTick(10);
    XH_TELEMETRY_v1_Poll();
    Check(XH_TELEMETRY_v1_PipeQueued(pipe) == 0, "retry drains pipe");

    Check(std::strcmp(XH_TELEMETRY_v1_Version(), "0.2.0") == 0, "version string");
}

/* ---------------------- CANStream 流式源（环搬运语义） ---------------------- */

static void TestCansSourceRing()
{
    XH_TELEMETRY_CansSourceCfg cc{};
    cc.ring_bytes = 16;
    void* src = nullptr;
    Check(XH_TELEMETRY_v1_CansSourceCreate(&cc, &src) == XH_STATUS_OK, "cans source create");
    if (src == nullptr)
    {
        return;
    }

    XH_TELEMETRY_Transport* tr = XH_TELEMETRY_v1_CansSourceTransport(src);
    Check(tr != nullptr, "cans source transport");
    auto* ctr = reinterpret_cast<Transport*>(tr);
    Check(ctr->Mtu() == 16, "cans mtu = ring capacity");

    const uint8_t a[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    Check(ctr->Write(a, 8), "cans write 8");
    Check(XH_TELEMETRY_v1_CansSourceTransport(src) == tr, "cans transport reuse");

    uint8_t buf[5] = {};
    Check(XH_TELEMETRY_v1_CansSource(src, buf, 5) == 5, "cans pull 5");
    Check(std::memcmp(buf, a, 5) == 0, "cans pull head");
    Check(XH_TELEMETRY_v1_CansSource(src, buf, 5) == 3, "cans pull rest 3");
    Check(std::memcmp(buf, a + 5, 3) == 0, "cans pull tail");
    Check(XH_TELEMETRY_v1_CansSource(src, buf, 5) == 0, "cans pull empty -> 0");

    /* 溢出即丢并计数 */
    const uint8_t big[16] = {0};
    Check(ctr->Write(big, 16), "cans write full ring");
    Check(!ctr->Write(a, 1), "cans overflow drop");
    auto* csrc = static_cast<CansSource*>(src);
    Check(csrc->queued() == 16, "cans queued");
    Check(csrc->dropped() == 1, "cans dropped count");

    /* 池满：TestPipeToCans 已占 1 槽 + 本源占第 2 槽 */
    XH_TELEMETRY_CansSourceCfg cc2{};
    void* src2 = nullptr;
    Check(XH_TELEMETRY_v1_CansSourceCreate(&cc2, &src2) == XH_STATUS_FULL, "cans pool full");

    Check(XH_TELEMETRY_v1_CansSource(nullptr, buf, 5) == 0, "cans null ctx");
    Check(XH_TELEMETRY_v1_CansSourceTransport(nullptr) == nullptr, "cans null transport");
}

/* ---------------------- 管道 -> CANStream 源全链路 ---------------------- */

static void TestPipeToCans()
{
    XH_TELEMETRY_CansSourceCfg cc{};
    cc.ring_bytes = 0;  /* 默认 512 */
    void* src = nullptr;
    Check(XH_TELEMETRY_v1_CansSourceCreate(&cc, &src) == XH_STATUS_OK, "cans source default 512");
    if (src == nullptr)
    {
        return;
    }
    auto* csrc = static_cast<CansSource*>(src);

    /* RawData 管道直接透传到 CANStream 源 */
    Pipe* pipe = Telemetry::Instance().CreatePipe({.name = "raw",
                                                   .channels = nullptr,
                                                   .channel_count = 1,
                                                   .protocol = Protocol::kRawData,
                                                   .transport = csrc->transport(),
                                                   .period_ms = 1,
                                                   .ring_frames = 64});
    Check(pipe != nullptr, "raw pipe to cans");

    const uint8_t frame[6] = {0xA0, 0x5A, 1, 2, 3, 4};
    Check(pipe->PushRaw(frame, 6), "push raw");
    XH_TEST_AdvanceTick(10);
    Telemetry::Instance().Poll();

    uint8_t out[16] = {};
    Check(XH_TELEMETRY_v1_CansSource(src, out, 16) == 6, "raw via cans");
    Check(std::memcmp(out, frame, 6) == 0, "raw content via cans");
    Check(csrc->queued() == 0, "cans drained");
}

int main()
{
    TestJustFloat();
    TestFireWater();
    TestRing();
    TestServiceJustFloat();
    TestServiceFireWater();
    TestCApiUart();
    TestPipeToCans();
    TestCansSourceRing();

    if (g_fail == 0)
    {
        std::printf("ALL PASS\n");
        return 0;
    }
    std::printf("%d FAILED\n", g_fail);
    return 1;
}
