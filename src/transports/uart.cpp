#include "transports/xh_transport_uart.hpp"

#include <cstring>

namespace xh::telemetry
{
bool UartTransport::Write(const uint8_t* data, size_t len)
{
    if ((huart_ == nullptr) || (tx_ == nullptr) || (data == nullptr) || (len == 0U) ||
        (len > tx_cap_))
    {
        return false;
    }
    if (huart_->gState != HAL_UART_STATE_READY)
    {
        return false;
    }

    std::memcpy(tx_, data, len);
    return HAL_UART_Transmit_DMA(huart_, tx_, static_cast<uint16_t>(len)) == HAL_OK;
}

bool UartTransport::Ready() const
{
    return (huart_ != nullptr) && (huart_->gState == HAL_UART_STATE_READY);
}
}  // namespace xh::telemetry

extern "C" void* xh_transport_uart(void* huart)
{
    static uint8_t s_tx[256];
    static xh::telemetry::UartTransport s_uart;
    s_uart.Configure(static_cast<UART_HandleTypeDef*>(huart), s_tx, sizeof(s_tx));
    return &s_uart;
}
