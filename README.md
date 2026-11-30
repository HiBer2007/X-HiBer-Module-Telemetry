# xh-telemetry

面向 STM32（FreeRTOS）的遥测静态库：内置 **JustFloat / FireWater / RawData** 三种协议，
**USB CDC / UART / TCP / UDP** 多种发送后端，独立线程发送，数据源只持有管道对象并推数据。

## 设计

```
数据源任务                          xh-telemetry 任务（独立，低优先级）
┌────────────┐   Push()   ┌─────────┐   Flush()   ┌───────────┐
│ chassis    │ ─────────▶ │  Pipe   │ ──────────▶ │ Transport │ ──▶ USB / UART / TCP / UDP
│ imu / ...  │  环形缓冲   │ (编码)  │   批量编码   │ (非阻塞)  │
└────────────┘            └─────────┘             └───────────┘
```

- 每个数据源通过 `CreatePipe()` 申请一条管道，之后每次更新调用 `Push()`；
- Push 只做一次 memcpy + 索引更新，缓冲满时整帧丢弃并计数，**绝不阻塞控制任务**；
- 只有「缓冲空 → 非空」时才唤醒发送任务，其余时间任务阻塞在通知上；
- 发送任务按 `period_ms` 把多条帧合并成一次传输，受 `cpu_budget_us` 限制，超预算立即停止。

## C++ 接口

```cpp
#include "xh_telemetry.hpp"
#include "transports/xh_transport_usb_cdc.hpp"

using namespace xh::telemetry;

UsbCdcTransport usb;                       // 传输后端
Telemetry& telemetry = Telemetry::Instance();
telemetry.Init({.period_ms = 5, .cpu_budget_us = 200});

static const char* kChannels[] = {"pitch", "rate", "target", "torque", "out", "iout"};
Pipe* pipe = telemetry.CreatePipe({
    .name = "bal",
    .channels = kChannels,
    .channel_count = 6,
    .protocol = Protocol::kJustFloat,
    .transport = &usb,
    .period_ms = 10,
    .ring_frames = 16,
});
telemetry.Start();

// 数据源任务里：
float values[6] = {...};
pipe->Push(values, 6);
```

## C 接口（现有 C 代码用）

```c
#include "xh_telemetry_c.h"

xh_telemetry_init();
void* usb = xh_transport_usb_cdc();

static const char* ch[] = {"pitch", "rate", "target", "torque", "out", "iout"};
xh_telemetry_pipe_cfg_t cfg = {
    .name = "bal", .channels = ch, .channel_count = 6,
    .protocol = XH_TELEMETRY_JUSTFLOAT, .transport = usb,
    .period_ms = 10, .ring_frames = 16,
};
xh_telemetry_pipe_t* pipe = xh_telemetry_create_pipe(&cfg);
xh_telemetry_start();

/* 数据源 */
xh_telemetry_push_f32(pipe, values, 6);
```

## 协议

| 协议 | 编码 | 说明 |
|---|---|---|
| JustFloat | N×float32 小端 + `00 00 80 7F` | VOFA/FluxScope 原生，带宽最低 |
| FireWater | `name:v0,v1,...\n` | 文本，便于串口终端直接看 |
| RawData | 原样透传 | 自定义帧结构，`PushRaw()` |

## 传输后端

| 后端 | 说明 |
|---|---|
| `UsbCdcTransport` | 单缓冲 + 发送完成回调（需要在 `usbd_cdc_if.c` 的 `CDC_TransmitCplt_FS` 里调用 `xh_usb_tx_complete()`） |
| `UartTransport` | DMA 非阻塞；`gState` 未就绪时直接丢帧 |
| `UdpTransport` / `TcpTransport` | lwIP，需 `-DXH_TELEMETRY_LWIP=ON` 且工程里有 lwIP |

## CPU 占用控制

- 任务优先级默认 1（低于所有控制任务）；
- 环形缓冲 + 仅空→非空唤醒，空闲时零开销；
- 单次唤醒 CPU 预算 `cpu_budget_us`（DWT 周期计数），超出即停止本轮；
- 每条管道有最小发送周期 `period_ms`，多帧合并成一次传输；
- 传输后端全部非阻塞，忙时丢帧不重试。

运行时可用 `SetCpuBudget()` 调整，`busy_us_last()` 查看最近一次发送耗时。

## 内存

| 宏 | 默认 | 含义 |
|---|---|---|
| `XH_TELEMETRY_MAX_PIPES` | 8 | 管道数上限 |
| `XH_TELEMETRY_ARENA_SIZE` | 6144 | 环形缓冲总内存（字节） |
| `XH_TELEMETRY_TX_SIZE` | 512 | 单次合并发送缓冲 |

## 构建

```cmake
add_subdirectory(third_party/xh-telemetry)
target_link_libraries(xh_telemetry PUBLIC br_includes)  # 由上层注入 HAL/FreeRTOS 头文件
```

选项：`XH_TELEMETRY_PLATFORM`（默认 ON，关闭时只编译编码器）、`XH_TELEMETRY_LWIP`（默认 OFF）。

## 测试

```powershell
g++ -std=c++20 -O2 -I include tests/test_encode_ring.cpp src/encode.cpp -o test && ./test
```

覆盖 JustFloat 字节序列、FireWater 文本、环形缓冲溢出/回绕/提交。
