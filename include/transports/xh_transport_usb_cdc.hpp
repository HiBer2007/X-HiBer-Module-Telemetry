#ifndef XH_TELEMETRY_TRANSPORT_USB_CDC_HPP
#define XH_TELEMETRY_TRANSPORT_USB_CDC_HPP

#include <cstddef>
#include <cstdint>

#include "usbd_cdc_if.h"
#include "xh_telemetry.hpp"

namespace xh::telemetry
{
/**
 * @brief USB CDC 传输：单缓冲 + 完成回调
 *
 * 发送完成由 usbd_cdc_if.c 的 CDC_TransmitCplt_FS 调用 xh_usb_tx_complete() 通知，
 * 未完成前 Ready() 为 false，写入直接返回 false（丢帧不阻塞）。
 */
class UsbCdcTransport : public Transport
{
 public:
    UsbCdcTransport() noexcept;
    ~UsbCdcTransport() override = default;

    bool Write(const uint8_t* data, size_t len) override;
    size_t Mtu() const override { return sizeof(tx_); }
    bool Ready() const override { return busy_ == 0U; }

    void OnTxComplete() noexcept { busy_ = 0U; }

 private:
    uint8_t tx_[256] = {};
    volatile uint8_t busy_ = 0U;
};
}  // namespace xh::telemetry

#endif
