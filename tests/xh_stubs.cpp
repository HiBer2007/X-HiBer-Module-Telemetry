// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    xh_stubs.cpp
 * @brief   主机测试桩：X-HiBer-OS 与 X-HiBer-UART 的最小可链接实现。
 *
 * 仅用于主机单测：无 RTOS 后端语义（ThreadCreate 返回 NOT_SUPPORT，
 * 由测试用 XH_TEST_AdvanceTick + Poll 推进时间线）。
 */
#include <chrono>
#include <cstdint>
#include <vector>

#include "xh_os.h"
#include "xh_uart.h"

extern "C"
{
/* ------------------------------ X-HiBer-OS 桩 ------------------------------ */

static uint32_t s_tick = 0;
static uint64_t s_fake_sem = 1;

XH_Status XH_OS_v1_Init(const XH_OS_Config* cfg)
{
    (void)cfg;
    return XH_STATUS_OK;
}

bool XH_OS_v1_IsRunning(void) { return false; }

uint32_t XH_OS_v1_TickGet(void) { return s_tick; }

void XH_OS_v1_Delay(uint32_t ms) { s_tick += ms; }

void XH_OS_v1_Yield(void) {}

uint32_t XH_OS_v1_CriticalEnter(void) { return 0U; }

void XH_OS_v1_CriticalExit(uint32_t token) { (void)token; }

XH_Status XH_OS_v1_ThreadCreate(const XH_OS_ThreadCfg* cfg, XH_OS_ThreadFn fn, void* arg,
                                XH_OS_Thread* out)
{
    (void)cfg;
    (void)fn;
    (void)arg;
    if (out != nullptr)
    {
        *out = nullptr;
    }
    return XH_STATUS_NOT_SUPPORT;
}

XH_Status XH_OS_v1_ThreadTerminate(XH_OS_Thread thread)
{
    (void)thread;
    return XH_STATUS_NOT_SUPPORT;
}

XH_OS_Thread XH_OS_v1_ThreadSelf(void) { return nullptr; }

XH_OS_Sem XH_OS_v1_SemCreate(uint32_t initial, uint32_t max)
{
    (void)initial;
    (void)max;
    return reinterpret_cast<XH_OS_Sem>(&s_fake_sem);
}

XH_Status XH_OS_v1_SemWait(XH_OS_Sem sem, uint32_t timeout_ms)
{
    (void)sem;
    (void)timeout_ms;
    return XH_STATUS_TIMEOUT;
}

XH_Status XH_OS_v1_SemPost(XH_OS_Sem sem)
{
    (void)sem;
    return XH_STATUS_OK;
}

XH_Status XH_OS_v1_SemPostFromISR(XH_OS_Sem sem, bool* woken)
{
    (void)sem;
    if (woken != nullptr)
    {
        *woken = false;
    }
    return XH_STATUS_OK;
}

uint32_t XH_OS_v1_SemGetCount(XH_OS_Sem sem)
{
    (void)sem;
    return 0U;
}

void XH_OS_v1_SemDelete(XH_OS_Sem sem) { (void)sem; }

XH_OS_Mutex XH_OS_v1_MutexCreate(void) { return reinterpret_cast<XH_OS_Mutex>(&s_fake_sem); }

XH_Status XH_OS_v1_MutexLock(XH_OS_Mutex mutex, uint32_t timeout_ms)
{
    (void)mutex;
    (void)timeout_ms;
    return XH_STATUS_OK;
}

XH_Status XH_OS_v1_MutexUnlock(XH_OS_Mutex mutex)
{
    (void)mutex;
    return XH_STATUS_OK;
}

void XH_OS_v1_MutexDelete(XH_OS_Mutex mutex) { (void)mutex; }

/* 周期计数桩：退化模式，per_us = 1（计数即微秒），基于 steady_clock */
uint32_t XH_OS_v1_CycleCount(void)
{
    return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch())
                                    .count());
}

uint32_t XH_OS_v1_CyclesPerUs(void) { return 1U; }

/* 测试辅助：推进假节拍 */
void XH_TEST_AdvanceTick(uint32_t ms) { s_tick += ms; }

/* ----------------------------- X-HiBer-UART 桩 ----------------------------- */

static bool s_accept = true;
static std::vector<uint8_t> s_uart_data;

uint32_t XH_UART_v1_Write(void* port, const void* data, uint32_t len, uint32_t timeout_ms)
{
    (void)port;
    (void)timeout_ms;
    if (!s_accept)
    {
        return 0U;
    }
    const auto* p = static_cast<const uint8_t*>(data);
    s_uart_data.insert(s_uart_data.end(), p, p + len);
    return len;
}

void XH_TEST_SetUartAccept(bool accept) { s_accept = accept; }

const uint8_t* XH_TEST_UartData(uint32_t* len)
{
    if (len != nullptr)
    {
        *len = static_cast<uint32_t>(s_uart_data.size());
    }
    return s_uart_data.empty() ? nullptr : s_uart_data.data();
}

void XH_TEST_UartClear(void) { s_uart_data.clear(); }

}  // extern "C"
