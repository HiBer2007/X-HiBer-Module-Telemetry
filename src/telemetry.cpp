#include "xh_telemetry.hpp"

#include <cstring>

#include "FreeRTOS.h"
#include "task.h"

#include "stm32f4xx.h"

#include "xh_telemetry_c.h"

namespace xh::telemetry
{
namespace
{
alignas(8) uint8_t s_arena[XH_TELEMETRY_ARENA_SIZE];

Telemetry g_telemetry;

uint32_t CpuMhz() noexcept
{
    const uint32_t mhz = SystemCoreClock / 1000000U;
    return (mhz == 0U) ? 1U : mhz;
}

void EnableDwt() noexcept
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

inline uint32_t Dwt() noexcept { return DWT->CYCCNT; }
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
        dropped_++;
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
        dropped_++;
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
    if (cfg_.period_ms == 0U)
    {
        cfg_.period_ms = 5U;
    }
    if (cfg_.stack_words < 256U)
    {
        cfg_.stack_words = 256U;
    }

    arena_ = s_arena;
    arena_left_ = sizeof(s_arena);
    EnableDwt();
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
    slot->period_ticks_ = pdMS_TO_TICKS((cfg.period_ms == 0U) ? 10U : cfg.period_ms);
    slot->last_flush_ = xTaskGetTickCount();
    slot->used_ = true;
    slot->enabled_ = 1U;
    slot->notified_ = 0U;
    slot->dropped_ = 0U;
    return slot;
}

void Telemetry::NotifyThunk(void* arg) noexcept
{
    if (arg != nullptr)
    {
        xTaskNotifyGive(reinterpret_cast<TaskHandle_t>(arg));
    }
}

void Telemetry::TaskEntry(void* arg)
{
    auto* self = static_cast<Telemetry*>(arg);
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(self->cfg_.period_ms));
        self->FlushAll();
    }
}

bool Telemetry::Start() noexcept
{
    if (started_)
    {
        return true;
    }

    for (auto& pipe : pipes_)
    {
        if (pipe.used_)
        {
            pipe.notify_ = &Telemetry::NotifyThunk;
            pipe.notify_arg_ = nullptr;
        }
    }

    TaskHandle_t handle = nullptr;
    if (xTaskCreate(&Telemetry::TaskEntry, "xh_tele", cfg_.stack_words, this, cfg_.task_priority,
                    &handle) != pdPASS)
    {
        return false;
    }
    task_ = handle;

    for (auto& pipe : pipes_)
    {
        if (pipe.used_)
        {
            pipe.notify_arg_ = handle;
        }
    }

    started_ = true;
    return true;
}

void Telemetry::FlushAll() noexcept
{
    if (!started_)
    {
        return;
    }

    const uint32_t mhz = CpuMhz();
    const uint32_t t0 = Dwt();
    const uint32_t budget_cycles = mhz * cfg_.cpu_budget_us;
    const uint32_t now = xTaskGetTickCount();

    for (auto& pipe : pipes_)
    {
        if (!pipe.used_)
        {
            continue;
        }
        if ((Dwt() - t0) > budget_cycles)
        {
            budget_skips_ = budget_skips_ + 1U;
            break;
        }
        pipe.Flush(now, tx_, sizeof(tx_), cfg_.max_frames_per_flush);
    }

    busy_us_last_ = (Dwt() - t0) / mhz;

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
}  // namespace xh::telemetry

/* ------------------------------- C 接口 ------------------------------- */
extern "C"
{
    using xh::telemetry::Pipe;
    using xh::telemetry::PipeConfig;
    using xh::telemetry::Protocol;
    using xh::telemetry::Telemetry;

    void* xh_transport_usb_cdc(void);
    void* xh_transport_uart(void* huart);
    void* xh_transport_udp(const char* ip, uint16_t port);
    void* xh_transport_tcp(const char* ip, uint16_t port);

    bool xh_telemetry_init(void) { return Telemetry::Instance().Init(); }

    xh_telemetry_pipe_t* xh_telemetry_create_pipe(const xh_telemetry_pipe_cfg_t* cfg)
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
        pc.transport = static_cast<xh::telemetry::Transport*>(cfg->transport);
        pc.period_ms = (cfg->period_ms == 0U) ? 10U : cfg->period_ms;
        pc.ring_frames = (cfg->ring_frames == 0U) ? 8U : cfg->ring_frames;

        auto* pipe = Telemetry::Instance().CreatePipe(pc);
        return reinterpret_cast<xh_telemetry_pipe_t*>(static_cast<void*>(pipe));
    }

    bool xh_telemetry_start(void) { return Telemetry::Instance().Start(); }

    bool xh_telemetry_push_f32(xh_telemetry_pipe_t* pipe, const float* values, uint32_t count)
    {
        if (pipe == nullptr)
        {
            return false;
        }
        return reinterpret_cast<Pipe*>(static_cast<void*>(pipe))->Push(values, count);
    }

    bool xh_telemetry_push_raw(xh_telemetry_pipe_t* pipe, const uint8_t* data, uint32_t len)
    {
        if (pipe == nullptr)
        {
            return false;
        }
        return reinterpret_cast<Pipe*>(static_cast<void*>(pipe))->PushRaw(data, len);
    }

    void xh_telemetry_set_cpu_budget(uint32_t us) { Telemetry::Instance().SetCpuBudget(us); }

    uint32_t xh_telemetry_busy_us(void) { return Telemetry::Instance().busy_us_last(); }
}
