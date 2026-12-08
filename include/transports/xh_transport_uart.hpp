// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    xh_transport_uart.hpp
 * @brief   X-HiBer-UART 端口适配器：USART / USB CDC（XH_UART_KIND_USB_CDC_ST）通用出口。
 */
#ifndef XH_TELEMETRY_TRANSPORT_UART_HPP
#define XH_TELEMETRY_TRANSPORT_UART_HPP

#include <cstddef>
#include <cstdint>

#include "xh_telemetry.hpp"

#ifndef XH_TELEMETRY_UART_MTU
#define XH_TELEMETRY_UART_MTU 512
#endif

namespace XH::Telemetry
{
inline namespace v1
{
/**
 * @brief X-HiBer-UART 端口传输：内部走 XH_UART_v1_Write(port, data, len, 0)
 *
 * 非阻塞语义：端口缓冲写不满即视为本轮失败（返回 false），数据留在遥测管道里
 * 等下一个周期重试，与 Transport::Write 契约一致。USB CDC 无需单独传输类，
 * 注册 XH_UART_KIND_USB_CDC_ST 端口后同样传入本适配器即可。
 */
class UartTransport : public Transport
{
 public:
    UartTransport() noexcept = default;
    explicit UartTransport(void* uart_port) noexcept : port_(uart_port) {}

    void Attach(void* uart_port) noexcept { port_ = uart_port; }
    void* port() const noexcept { return port_; }

    bool Write(const uint8_t* data, size_t len) override;
    size_t Mtu() const override { return XH_TELEMETRY_UART_MTU; }
    bool Ready() const override { return port_ != nullptr; }

 private:
    void* port_ = nullptr;
};
}  // namespace v1
}  // namespace XH::Telemetry

#endif
