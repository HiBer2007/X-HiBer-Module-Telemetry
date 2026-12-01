#include "transports/xh_transport_uart.hpp"

#include <cstring>

namespace xh::telemetry
{
namespace
{
/* 单块 DMA 完成的最长等待；256 B @115200 约 22 ms，留足余量 */
constexpr uint32_t kChunkTimeoutMs = 100U;
}  // namespace

/* 调用方（Pipe::Flush）一次可能给到整块发送缓冲（<= 512 B），而本传输层
 * 的静态发送窗口只有 tx_cap_ 字节。这里按窗口分块，逐块等待上一块 DMA
 * 完成后再启动下一块，避免 "len > tx_cap_ 直接丢弃" 导致遥测只出第一帧。 */
bool UartTransport::Write(const uint8_t* data, size_t len)
{
    if ((huart_ == nullptr) || (tx_ == nullptr) || (data == nullptr) || (len == 0U))
    {
        return false;
    }

    size_t sent = 0U;
    while (sent < len)
    {
        const uint32_t start = HAL_GetTick();
        while (huart_->gState != HAL_UART_STATE_READY)
        {
            if ((HAL_GetTick() - start) > kChunkTimeoutMs)
            {
                return false;
            }
        }

        size_t chunk = len - sent;
        if (chunk > tx_cap_)
        {
            chunk = tx_cap_;
        }

        std::memcpy(tx_, data + sent, chunk);
        if (HAL_UART_Transmit_DMA(huart_, tx_, static_cast<uint16_t>(chunk)) != HAL_OK)
        {
            return false;
        }
        sent += chunk;
    }

    return true;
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
