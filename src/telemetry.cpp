// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    telemetry.cpp
 * @brief   遥测服务实现：管道注册表 + X-HiBer-OS 线程/信号量 + C ABI。
 */
#include "xh_telemetry.hpp"

#include <cstring>

#include "xh_telemetry.h"

/* CPU 预算计量：ARM（Cortex-M）用 DWT 周期计数，照搬原实现；
 * 其他平台（主机测试）退化为 steady_clock 微秒计数。 */
#if defined(__arm__) || defined(__ARMCC_VERSION) || defined(__ICCARM__)
#define XH_TELEMETRY_CYCLE_DWT 1
#ifndef XH_TELEMETRY_MCU_HEADER
#define XH_TELEMETRY_MCU_HEADER "stm32f4xx.h"
#endif
#include XH_TELEMETRY_MCU_HEADER
#else
#include <chrono>
#endif

namespace XH::Telemetry
{
inline namespace v1
{
namespace
{
alignas(8) uint8_t s_arena[XH_TELEMETRY_ARENA_SIZE];

Telemetry g_telemetry;

#if XH_TELEMETRY_CYCLE_DWT
void CycleCounterEnable() noexcept
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

inline uint32_t CycleNow() noexcept { return DWT->CYCCNT; }

uint32_t CycleHz() noexcept
{
    const uint32_t mhz = SystemCoreClock / 1000000U;
    return ((mhz == 0U) ? 1U : mhz) * 1000000U;
}
#else
void CycleCounterEnable() noexcept {}

inline uint32_t CycleNow() noexcept
{
    return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

uint32_t CycleHz() noexcept { return 1000000U; }
#endif
}  // namespace

uint32_t Pipe::queued() const noexcept
{
    if (protocol_ == Protocol::kRawData)
    {
        return rring_.Available();
    }
    return (channel_count_ == 0U) ? 0U : (fring_.Available() / channel_count_);
}

bool Pipe::idle() const noexcept
{
    return (fring_.Available() == 0U) && (rring_.Available() == 0U);
}

bool Pipe::Push(const float* values, size_t count) noexcept
{
    if ((protocol_ == Protocol::kRawData) || (values == nullptr) || (channel_count_ == 0U))
    {
        return false;
    }

    if (count > channel_count_)
    {
        count = channel_count_;
    }
    if (count == 0U)
    {
        return false;
    }

    if (!fring_.PushBulk(values, static_cast<uint32_t>(count)))
    {
        dropped_ = dropped_ + 1U;
        return false;
    }

    if ((notified_ == 0U) && (notify_ != nullptr))
    {
        notified_ = 1U;
        notify_(notify_arg_);
    }
    return true;
}

bool Pipe::PushRaw(const uint8_t* data, size_t len) noexcept
{
    if ((protocol_ != Protocol::kRawData) || (data == nullptr) || (len == 0U))
    {
        return false;
    }

    if (!rring_.PushBulk(data, static_cast<uint32_t>(len)))
    {
        dropped_ = dropped_ + 1U;
        return false;
    }

    if ((notified_ == 0U) && (notify_ != nullptr))
    {
        notified_ = 1U;
        notify_(notify_arg_);
    }
    return true;
}

void Pipe::Flush(uint32_t now, uint8_t* out, size_t cap, uint16_t max_frames) noexcept
{
    if ((enabled_ == 0U) || (transport_ == nullptr))
    {
        return;
    }
    if ((now - last_flush_) < period_ticks_)
    {
        return;
    }
    if (!transport_->Ready())
    {
        return;
    }

    if (protocol_ == Protocol::kRawData)
    {
        const uint32_t avail = rring_.Available();
        if (avail == 0U)
        {
            return;
        }
        size_t limit = (cap < transport_->Mtu()) ? cap : transport_->Mtu();
        if (limit > avail)
        {
            limit = avail;
        }

        size_t done = 0;
        while (done < limit)
        {
            const uint32_t cont = rring_.ContiguousAt(static_cast<uint32_t>(done));
            const uint32_t room = static_cast<uint32_t>(limit - done);
            const uint32_t n = (cont < room) ? cont : room;
            std::memcpy(out + done, rring_.PeekAt(static_cast<uint32_t>(done)), n);
            done += n;
        }

        if (transport_->Write(out, done))
        {
            rring_.Commit(static_cast<uint32_t>(done));
            last_flush_ = now;
        }
        return;
    }

    const uint32_t ch = channel_count_;
    const uint32_t avail_frames = fring_.Available() / ch;
    if (avail_frames == 0U)
    {
        return;
    }

    const uint32_t frames = (avail_frames > max_frames) ? max_frames : avail_frames;
    size_t pos = 0;
    uint32_t used = 0;

    for (uint32_t i = 0; i < frames; i++)
    {
        const float* values = fring_.PeekAt(i * ch);
        if (protocol_ == Protocol::kJustFloat)
        {
            const size_t need = JustFloatSize(ch);
            if ((pos + need) > cap)
            {
                break;
            }
            pos += EncodeJustFloat(values, ch, out + pos);
            used = i + 1U;
        }
        else
        {
            const size_t n = EncodeFireWater(name_, values, ch, out + pos, cap - pos);
            if (n == 0U)
            {
                break;
            }
            pos += n;
            used = i + 1U;
        }
    }

    if ((pos > 0U) && transport_->Write(out, pos))
    {
        fring_.Commit(used * ch);
        last_flush_ = now;
    }
}

Telemetry& Telemetry::Instance() noexcept { return g_telemetry; }

bool Telemetry::Init(const Config& cfg) noexcept
{
    cfg_ = cfg;
    if (static_cast<int32_t>(cfg_.priority) <= 0)
    {
        cfg_.priority = XH_OS_PRIO_LOW;
    }
    if (cfg_.stack_size == 0U)
    {
        cfg_.stack_size = 2048U;
    }
    if (cfg_.period_ms == 0U)
    {
        cfg_.period_ms = 5U;
    }
    if (cfg_.cpu_budget_us == 0U)
    {
        cfg_.cpu_budget_us = 200U;
    }
    if (cfg_.max_frames_per_flush == 0U)
    {
        cfg_.max_frames_per_flush = 8U;
    }
    if (cfg_.thread_name == nullptr)
    {
        cfg_.thread_name = "xh_tele";
    }

    arena_ = s_arena;
    arena_left_ = sizeof(s_arena);
    CycleCounterEnable();
    initialized_ = true;
    return true;
}

Pipe* Telemetry::CreatePipe(const PipeConfig& cfg) noexcept
{
    if (!initialized_)
    {
        Init();
    }

    Pipe* slot = nullptr;
    for (auto& pipe : pipes_)
    {
        if (!pipe.used_)
        {
            slot = &pipe;
            break;
        }
    }
    if (slot == nullptr)
    {
        return nullptr;
    }

    const uint8_t channels = (cfg.channel_count == 0U) ? 1U : cfg.channel_count;
    const uint16_t ring = (cfg.ring_frames == 0U) ? 8U : cfg.ring_frames;

    if (cfg.protocol == Protocol::kRawData)
    {
        const size_t need = (ring + 3U) & ~static_cast<size_t>(3U);
        if (need > arena_left_)
        {
            return nullptr;
        }
        slot->rring_.Init(arena_, ring);
        arena_ += need;
        arena_left_ -= need;
    }
    else
    {
        const size_t elems = static_cast<size_t>(ring) * channels;
        const size_t need = elems * sizeof(float);
        if (need > arena_left_)
        {
            return nullptr;
        }
        slot->fring_.Init(reinterpret_cast<float*>(arena_), static_cast<uint32_t>(elems));
        arena_ += need;
        arena_left_ -= need;
    }

    slot->name_ = (cfg.name != nullptr) ? cfg.name : "data";
    slot->channel_count_ = channels;
    slot->protocol_ = cfg.protocol;
    slot->transport_ = cfg.transport;
    slot->period_ticks_ = (cfg.period_ms == 0U) ? 10U : cfg.period_ms;
    slot->last_flush_ = XH_OS_v1_TickGet();
    slot->used_ = true;
    slot->enabled_ = 1U;
    slot->notified_ = 0U;
    slot->dropped_ = 0U;
    return slot;
}

void Telemetry::NotifyThunk(void* arg) noexcept
{
    auto* self = static_cast<Telemetry*>(arg);
    if ((self != nullptr) && (self->sem_ != nullptr))
    {
        XH_OS_v1_SemPost(self->sem_);
    }
}

void Telemetry::TaskEntry(void* arg)
{
    auto* self = static_cast<Telemetry*>(arg);
    for (;;)
    {
        /* 等待“缓冲空 -> 非空”信号；超时兜底保证最大发送延迟 */
        XH_OS_v1_SemWait(self->sem_, self->cfg_.period_ms);
        self->FlushAll();
    }
}

bool Telemetry::Start() noexcept
{
    if (started_)
    {
        return true;
    }

    if (sem_ == nullptr)
    {
        sem_ = XH_OS_v1_SemCreate(0U, 1U);
        if (sem_ == nullptr)
        {
            return false;
        }
    }

    for (auto& pipe : pipes_)
    {
        if (pipe.used_)
        {
            pipe.notify_ = &Telemetry::NotifyThunk;
            pipe.notify_arg_ = this;
        }
    }

    XH_OS_ThreadCfg thread_cfg{};
    thread_cfg.name = cfg_.thread_name;
    thread_cfg.stack_size = cfg_.stack_size;
    thread_cfg.priority = cfg_.priority;
    thread_cfg.stack_in_ccm = false;

    XH_OS_Thread handle = nullptr;
    const XH_Status st =
        XH_OS_v1_ThreadCreate(&thread_cfg, &Telemetry::TaskEntry, this, &handle);
    if ((st != XH_STATUS_OK) && (st != XH_STATUS_NOT_SUPPORT))
    {
        return false;
    }
    thread_ = (st == XH_STATUS_OK) ? handle : nullptr;

    started_ = true;
    return true;
}

void Telemetry::Poll() noexcept { FlushAll(); }

void Telemetry::FlushAll() noexcept
{
    if (!started_)
    {
        return;
    }

    const uint32_t hz = CycleHz();
    const uint32_t t0 = CycleNow();
    const uint32_t budget_cycles =
        static_cast<uint32_t>((static_cast<uint64_t>(hz) * cfg_.cpu_budget_us) / 1000000ULL);
    const uint32_t now = XH_OS_v1_TickGet();

    for (auto& pipe : pipes_)
    {
        if (!pipe.used_)
        {
            continue;
        }
        if ((CycleNow() - t0) > budget_cycles)
        {
            budget_skips_ = budget_skips_ + 1U;
            break;
        }
        pipe.Flush(now, tx_, sizeof(tx_), cfg_.max_frames_per_flush);
    }

    busy_us_last_ = static_cast<uint32_t>(((CycleNow() - t0) * 1000000ULL) / hz);

    /* 排空的管道复位通知标志；有残留数据的保持置位，等下一个周期重试，
     * 避免发送失败时自唤醒形成忙等。 */
    for (auto& pipe : pipes_)
    {
        if (pipe.used_ && pipe.idle())
        {
            pipe.notified_ = 0U;
        }
    }
}
}  // namespace v1
}  // namespace XH::Telemetry

/* ------------------------------- C 接口 ------------------------------- */
extern "C"
{
    using XH::Telemetry::v1::Pipe;
    using XH::Telemetry::v1::PipeConfig;
    using XH::Telemetry::v1::Protocol;
    using XH::Telemetry::v1::Telemetry;

    bool XH_TELEMETRY_v1_Init(const XH_TELEMETRY_Cfg* cfg)
    {
        Telemetry::Config c{};
        if (cfg != nullptr)
        {
            if (cfg->priority != 0)
            {
                c.priority = static_cast<XH_OS_Priority>(cfg->priority);
            }
            if (cfg->stack_size != 0U)
            {
                c.stack_size = cfg->stack_size;
            }
            if (cfg->period_ms != 0U)
            {
                c.period_ms = cfg->period_ms;
            }
            if (cfg->cpu_budget_us != 0U)
            {
                c.cpu_budget_us = cfg->cpu_budget_us;
            }
            if (cfg->max_frames_per_flush != 0U)
            {
                c.max_frames_per_flush = cfg->max_frames_per_flush;
            }
        }
        return Telemetry::Instance().Init(c);
    }

    XH_TELEMETRY_Pipe* XH_TELEMETRY_v1_CreatePipe(const XH_TELEMETRY_PipeCfg* cfg)
    {
        if (cfg == nullptr)
        {
            return nullptr;
        }

        PipeConfig pc{};
        pc.name = cfg->name;
        pc.channels = cfg->channels;
        pc.channel_count = cfg->channel_count;
        pc.protocol = static_cast<Protocol>(cfg->protocol);
        pc.transport = reinterpret_cast<XH::Telemetry::v1::Transport*>(cfg->transport);
        pc.period_ms = (cfg->period_ms == 0U) ? 10U : cfg->period_ms;
        pc.ring_frames = (cfg->ring_frames == 0U) ? 8U : cfg->ring_frames;

        auto* pipe = Telemetry::Instance().CreatePipe(pc);
        return reinterpret_cast<XH_TELEMETRY_Pipe*>(pipe);
    }

    bool XH_TELEMETRY_v1_Start(void) { return Telemetry::Instance().Start(); }

    void XH_TELEMETRY_v1_Poll(void) { Telemetry::Instance().Poll(); }

    bool XH_TELEMETRY_v1_PushF32(XH_TELEMETRY_Pipe* pipe, const float* values, uint32_t count)
    {
        if (pipe == nullptr)
        {
            return false;
        }
        return reinterpret_cast<Pipe*>(pipe)->Push(values, count);
    }

    bool XH_TELEMETRY_v1_PushRaw(XH_TELEMETRY_Pipe* pipe, const uint8_t* data, uint32_t len)
    {
        if (pipe == nullptr)
        {
            return false;
        }
        return reinterpret_cast<Pipe*>(pipe)->PushRaw(data, len);
    }

    uint32_t XH_TELEMETRY_v1_PipeQueued(const XH_TELEMETRY_Pipe* pipe)
    {
        return (pipe == nullptr) ? 0U : reinterpret_cast<const Pipe*>(pipe)->queued();
    }

    uint32_t XH_TELEMETRY_v1_PipeDropped(const XH_TELEMETRY_Pipe* pipe)
    {
        return (pipe == nullptr) ? 0U : reinterpret_cast<const Pipe*>(pipe)->dropped();
    }

    void XH_TELEMETRY_v1_SetCpuBudget(uint32_t us) { Telemetry::Instance().SetCpuBudget(us); }

    uint32_t XH_TELEMETRY_v1_BusyUs(void) { return Telemetry::Instance().busy_us_last(); }

    uint32_t XH_TELEMETRY_v1_BudgetSkips(void) { return Telemetry::Instance().budget_skips(); }
}
