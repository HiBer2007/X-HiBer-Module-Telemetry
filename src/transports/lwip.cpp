#include "transports/xh_transport_lwip.hpp"

#ifdef XH_TELEMETRY_LWIP

#include <cstring>

namespace xh::telemetry
{
void UdpTransport::Configure(const char* ip, uint16_t port) noexcept
{
    port_ = port;
    ipaddr_aton(ip, &addr_);
    if (pcb_ == nullptr)
    {
        pcb_ = udp_new();
    }
    if (pcb_ != nullptr)
    {
        udp_bind(pcb_, IP_ADDR_ANY, 0);
    }
}

bool UdpTransport::Write(const uint8_t* data, size_t len)
{
    if ((pcb_ == nullptr) || (data == nullptr) || (len == 0U))
    {
        return false;
    }

    pbuf* p = pbuf_alloc(PBUF_TRANSPORT, static_cast<u16_t>(len), PBUF_RAM);
    if (p == nullptr)
    {
        return false;
    }
    pbuf_take(p, data, static_cast<u16_t>(len));
    const err_t err = udp_sendto(pcb_, p, &addr_, port_);
    pbuf_free(p);
    return err == ERR_OK;
}

void TcpTransport::Configure(const char* ip, uint16_t port) noexcept
{
    port_ = port;
    ipaddr_aton(ip, &addr_);
}

bool TcpTransport::EnsureConnected()
{
    if (conn_ != nullptr)
    {
        return true;
    }

    conn_ = netconn_new(NETCONN_TCP);
    if (conn_ == nullptr)
    {
        return false;
    }
    netconn_set_nonblocking(conn_, 1);
    if (netconn_connect(conn_, &addr_, port_) != ERR_OK)
    {
        netconn_delete(conn_);
        conn_ = nullptr;
        return false;
    }
    return true;
}

bool TcpTransport::Write(const uint8_t* data, size_t len)
{
    if ((data == nullptr) || (len == 0U))
    {
        return false;
    }
    if (!EnsureConnected())
    {
        return false;
    }
    return netconn_write(conn_, data, len, NETCONN_COPY) == ERR_OK;
}
}  // namespace xh::telemetry

extern "C" void* xh_transport_udp(const char* ip, uint16_t port)
{
    static xh::telemetry::UdpTransport s_udp;
    s_udp.Configure(ip, port);
    return &s_udp;
}

extern "C" void* xh_transport_tcp(const char* ip, uint16_t port)
{
    static xh::telemetry::TcpTransport s_tcp;
    s_tcp.Configure(ip, port);
    return &s_tcp;
}

#else

extern "C" void* xh_transport_udp(const char* ip, uint16_t port)
{
    (void)ip;
    (void)port;
    return nullptr;
}

extern "C" void* xh_transport_tcp(const char* ip, uint16_t port)
{
    (void)ip;
    (void)port;
    return nullptr;
}

#endif
