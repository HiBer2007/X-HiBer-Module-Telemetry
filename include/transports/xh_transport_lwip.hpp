// SPDX-License-Identifier: LGPL-3.0-or-later
#ifndef XH_TELEMETRY_TRANSPORT_LWIP_HPP
#define XH_TELEMETRY_TRANSPORT_LWIP_HPP

#include "xh_telemetry.hpp"

#ifdef XH_TELEMETRY_LWIP

#include "lwip/api.h"
#include "lwip/udp.h"

namespace XH::Telemetry
{
inline namespace v1
{
/** UDP 传输（lwIP raw API）：用于无线/局域网广播遥测，非阻塞，失败丢帧 */
class UdpTransport : public Transport
{
 public:
    void Configure(const char* ip, uint16_t port) noexcept;
    bool Write(const uint8_t* data, size_t len) override;
    size_t Mtu() const override { return 1472U; }

 private:
    udp_pcb* pcb_ = nullptr;
    ip_addr_t addr_{};
    uint16_t port_ = 0;
};

/** TCP 传输（lwIP netconn）：连接失败/发送阻塞时丢帧，由服务端主动接收 */
class TcpTransport : public Transport
{
 public:
    void Configure(const char* ip, uint16_t port) noexcept;
    bool Write(const uint8_t* data, size_t len) override;
    size_t Mtu() const override { return 1460U; }
    bool Ready() const override { return conn_ != nullptr; }

 private:
    bool EnsureConnected();

    struct netconn* conn_ = nullptr;
    ip_addr_t addr_{};
    uint16_t port_ = 0;
};
}  // namespace v1
}  // namespace XH::Telemetry

#endif  // XH_TELEMETRY_LWIP

#endif
