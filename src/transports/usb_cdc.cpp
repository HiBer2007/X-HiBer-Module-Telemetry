#include "transports/xh_transport_usb_cdc.hpp"

#include <cstring>

namespace
{
xh::telemetry::UsbCdcTransport* g_usb = nullptr;
}

namespace xh::telemetry
{
UsbCdcTransport::UsbCdcTransport() noexcept { g_usb = this; }

bool UsbCdcTransport::Write(const uint8_t* data, size_t len)
{
    if ((busy_ != 0U) || (data == nullptr) || (len == 0U) || (len > sizeof(tx_)))
    {
        return false;
    }

    std::memcpy(tx_, data, len);
    if (CDC_Transmit_FS(tx_, static_cast<uint16_t>(len)) != USBD_OK)
    {
        return false;
    }
    busy_ = 1U;
    return true;
}
}  // namespace xh::telemetry

extern "C" void xh_usb_tx_complete(void)
{
    if (g_usb != nullptr)
    {
        g_usb->OnTxComplete();
    }
}

extern "C" void* xh_transport_usb_cdc(void)
{
    static xh::telemetry::UsbCdcTransport s_usb;
    return &s_usb;
}
