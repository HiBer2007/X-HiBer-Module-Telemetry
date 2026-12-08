// SPDX-License-Identifier: LGPL-3.0-or-later
#ifndef XH_TELEMETRY_RING_HPP
#define XH_TELEMETRY_RING_HPP

#include <cstdint>
#include <cstring>

namespace XH::Telemetry
{
inline namespace v1
{
/**
 * @brief 单生产者/单消费者环形缓冲（容量自动取 2 的幂）
 *
 * 生产者只写 head，消费者只写 tail，单核上无需关中断；PushBulk 在容量不足时
 * 整帧丢弃并计数，保证写指针区域永远有效。
 */
template <typename T>
class SpscRing
{
 public:
    void Init(T* storage, uint32_t capacity) noexcept
    {
        buf_ = storage;
        uint32_t cap = 1;
        while (cap < capacity)
        {
            cap <<= 1;
        }
        mask_ = cap - 1U;
        head_ = 0;
        tail_ = 0;
        dropped_ = 0;
    }

    bool PushBulk(const T* data, uint32_t n) noexcept
    {
        if ((buf_ == nullptr) || (n == 0U) || (n > Capacity()))
        {
            return false;
        }
        if (n > (Capacity() - Available()))
        {
            dropped_ += n;
            return false;
        }
        const uint32_t head = head_;
        const uint32_t idx = head & mask_;
        uint32_t first = Capacity() - idx;
        if (first > n)
        {
            first = n;
        }
        std::memcpy(&buf_[idx], data, static_cast<size_t>(first) * sizeof(T));
        if (n > first)
        {
            std::memcpy(buf_, data + first, static_cast<size_t>(n - first) * sizeof(T));
        }
        head_ = head + n;
        return true;
    }

    uint32_t Available() const noexcept { return head_ - tail_; }
    uint32_t Capacity() const noexcept { return mask_ + 1U; }
    uint32_t Dropped() const noexcept { return dropped_; }

    const T* PeekAt(uint32_t offset) const noexcept
    {
        return &buf_[(tail_ + offset) & mask_];
    }

    uint32_t ContiguousAt(uint32_t offset) const noexcept
    {
        const uint32_t idx = (tail_ + offset) & mask_;
        uint32_t cont = Capacity() - idx;
        const uint32_t rest = Available() - offset;
        return (rest < cont) ? rest : cont;
    }

    void Commit(uint32_t n) noexcept { tail_ += n; }

 private:
    T* buf_ = nullptr;
    uint32_t mask_ = 0;
    volatile uint32_t head_ = 0;
    volatile uint32_t tail_ = 0;
    volatile uint32_t dropped_ = 0;
};
}  // namespace v1
}  // namespace XH::Telemetry

#endif
