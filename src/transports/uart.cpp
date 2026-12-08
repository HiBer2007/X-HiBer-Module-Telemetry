// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    uart.cpp
 * @brief   X-HiBer-UART 端口适配器（替代原 uart.cpp + usb_cdc.cpp 两个 HAL 传输）。
 */
#include "transports/xh_transport_uart.hpp"

#include "xh_telemetry.h"
#include "xh_uart.h"

#ifndef XH_TELEMETRY_UART_TRANSPORTS
#define XH_TELEMETRY_UART_TRANSPORTS 4
#endif

namespace XH::Telemetry
{
inline namespace v1
{
bool UartTransport::Write(const uint8_t* data, size_t len)
{
    if ((port_ == nullptr) || (data == nullptr) || (len == 0U))
    {
        return false;
    }

    /* 非阻塞（timeout=0）：X-HiBer-UART 按端口内部缓冲接收，写不满即本轮失败，
     * 数据留在遥测管道里等下一个周期，绝不阻塞控制任务。 */
    return XH_UART_v1_Write(port_, data, static_cast<uint32_t>(len), 0U) ==
           static_cast<uint32_t>(len);
}
}  // namespace v1
}  // namespace XH::Telemetry

extern "C" XH_TELEMETRY_Transport* XH_TELEMETRY_v1_UartTransport(void* uart_port)
{
    using XH::Telemetry::v1::Transport;
    using XH::Telemetry::v1::UartTransport;

    static UartTransport s_pool[XH_TELEMETRY_UART_TRANSPORTS];
    static uint8_t s_used[XH_TELEMETRY_UART_TRANSPORTS] = {};

    if (uart_port == nullptr)
    {
        return nullptr;
    }

    /* 同一端口复用同一适配器；新端口占用空闲槽位，池满返回 NULL。 */
    for (uint32_t i = 0; i < XH_TELEMETRY_UART_TRANSPORTS; i++)
    {
        if ((s_used[i] != 0U) && (s_pool[i].port() == uart_port))
        {
            return reinterpret_cast<XH_TELEMETRY_Transport*>(static_cast<Transport*>(&s_pool[i]));
        }
    }
    for (uint32_t i = 0; i < XH_TELEMETRY_UART_TRANSPORTS; i++)
    {
        if (s_used[i] == 0U)
        {
            s_used[i] = 1U;
            s_pool[i].Attach(uart_port);
            return reinterpret_cast<XH_TELEMETRY_Transport*>(static_cast<Transport*>(&s_pool[i]));
        }
    }
    return nullptr;
}
