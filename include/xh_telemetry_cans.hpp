// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    xh_telemetry_cans.hpp
 * @brief   CANStream 流式源：遥测管道 -> 内部 SPSC 环 -> XH_CANS_Config.src_fn。
 *
 * 数据通路（两侧各自单线程，单核 SPSC，无锁）：
 *   生产者 = 遥测服务线程：编码后的帧经 CansSourceTransport::Write 进环；
 *   消费者 = CANStream 会话线程：经 Pull（即 XH_TELEMETRY_v1_CansSource）搬出。
 * 环满即丢并计数，绝不阻塞任何一侧。
 */
#ifndef XH_TELEMETRY_CANS_HPP
#define XH_TELEMETRY_CANS_HPP

#include <cstdint>

#include "xh_telemetry.hpp"

#ifndef XH_TELEMETRY_MAX_CANS_SOURCES
#define XH_TELEMETRY_MAX_CANS_SOURCES 2
#endif

#ifndef XH_TELEMETRY_CANS_ARENA_SIZE
#define XH_TELEMETRY_CANS_ARENA_SIZE 1024
#endif

namespace XH::Telemetry
{
inline namespace v1
{
/**
 * @brief CANStream 流式源上下文
 *
 * 用法：
 *   1. CansSourceCreate 创建源（返回 src_ctx）；
 *   2. XH_CANS_Config 的 .src_fn 填 XH_TELEMETRY_v1_CansSource，.src_ctx 填本源；
 *      record 用 XH_CANS_RECORD_STREAM（字节流模式）；
 *   3. 遥测管道的 PipeConfig::transport 填 transport()，编码帧即进本源。
 */
class CansSource
{
 public:
    struct Config
    {
        uint16_t ring_bytes = 512;  ///< 内部 SPSC 环容量（字节，自动取 2 的幂；0 = 512）
    };

    /**
     * @brief 从静态池申请一个源（C++ 权威入口，池上限 XH_TELEMETRY_MAX_CANS_SOURCES）
     * @param cfg       配置（ring_bytes = 0 → 512）
     * @param pool_full 可为空；失败时写入是否因池满（区分 arena 不足 / 池满）
     * @return 源指针；失败返回 nullptr
     */
    static CansSource* Create(const Config& cfg, bool* pool_full) noexcept;

    /// 从内部环申请容量；静态池内分配，失败返回 false
    bool Init(const Config& cfg) noexcept;

    /** 搬出 <= cap 字节到 buf，返回搬出的字节数；0 = 本拍无数据（src_fn 本体） */
    uint32_t Pull(uint8_t* buf, uint32_t cap) noexcept;

    /** 该源的传输出口，填入 PipeConfig::transport */
    Transport* transport() noexcept { return &transport_; }

    uint32_t queued() const noexcept { return ring_.Available(); }
    uint32_t dropped() const noexcept { return ring_.Dropped(); }
    bool used() const noexcept { return used_; }

 private:
    class TransportImpl final : public Transport
    {
     public:
        explicit TransportImpl(CansSource* owner) noexcept : owner_(owner) {}

        bool Write(const uint8_t* data, size_t len) override
        {
            if ((owner_ == nullptr) || (data == nullptr) || (len == 0U))
            {
                return false;
            }
            /* 环满即丢：SpscRing 内部自行计数，绝不阻塞遥测线程 */
            return owner_->ring_.PushBulk(data, static_cast<uint32_t>(len));
        }

        size_t Mtu() const override
        {
            return (owner_ != nullptr) ? owner_->ring_.Capacity() : 0U;
        }

        bool Ready() const override { return true; }

     private:
        CansSource* owner_;
    };

    SpscRing<uint8_t> ring_;
    bool used_ = false;
    TransportImpl transport_{this};
};
}  // namespace v1
}  // namespace XH::Telemetry

#endif
