#ifndef XH_TELEMETRY_TRANSPORT_UART_HPP
#define XH_TELEMETRY_TRANSPORT_UART_HPP

#include "stm32f4xx_hal.h"
#include "xh_telemetry.hpp"

namespace xh::telemetry
{
/** UART 传输：DMA 非阻塞发送，内部自带发送缓冲（调用方无需持有数据） */
class UartTransport : public Transport
{
 public:
    void Configure(UART_HandleTypeDef* huart, uint8_t* tx_buf, size_t tx_cap) noexcept
    {
        huart_ = huart;
        tx_ = tx_buf;
        tx_cap_ = tx_cap;
    }

    bool Write(const uint8_t* data, size_t len) override;
    size_t Mtu() const override { return tx_cap_; }
    bool Ready() const override;

 private:
    UART_HandleTypeDef* huart_ = nullptr;
    uint8_t* tx_ = nullptr;
    size_t tx_cap_ = 0;
};
}  // namespace xh::telemetry

#endif
