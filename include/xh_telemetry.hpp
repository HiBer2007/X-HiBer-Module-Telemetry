#ifndef XH_TELEMETRY_HPP
#define XH_TELEMETRY_HPP

#include <cstddef>
#include <cstdint>

#include "xh_telemetry_encode.hpp"
#include "xh_telemetry_ring.hpp"

#ifndef XH_TELEMETRY_MAX_PIPES
#define XH_TELEMETRY_MAX_PIPES 8
#endif

#ifndef XH_TELEMETRY_ARENA_SIZE
#define XH_TELEMETRY_ARENA_SIZE 4096
#endif

#ifndef XH_TELEMETRY_TX_SIZE
#define XH_TELEMETRY_TX_SIZE 512
#endif

namespace xh::telemetry
{
enum class Protocol : uint8_t
{
    kJustFloat = 0,
    kFireWater = 1,
    kRawData = 2,
};

/** 传输后端接口：Write 必须非阻塞，失败返回 false（本周期丢弃，不重试阻塞） */
class Transport
{
 public:
    virtual ~Transport() = default;

    virtual bool Write(const uint8_t* data, size_t len) = 0;
    virtual size_t Mtu() const = 0;
    virtual bool Ready() const { return true; }
};

struct PipeConfig
{
    const char* name = "data";
    const char* const* channels = nullptr;  ///< FireWater 可选通道名（暂未使用）
    uint8_t channel_count = 0;              ///< 每帧通道数（JustFloat/FireWater）
    Protocol protocol = Protocol::kJustFloat;
    Transport* transport = nullptr;
    uint16_t period_ms = 10;   ///< 该管道最快发送周期
    uint16_t ring_frames = 8;  ///< 环形缓冲：浮点管道=帧数，RawData=字节数
};

/**
 * @brief 一个数据管道：数据源持有它并 Push，Telemetry 线程负责编码与发送
 *
 * 单生产者：Push 只应由一个任务调用；Push 内部只在缓冲由空变非空时唤醒发送线程，
 * 缓冲满时整帧丢弃并计数，绝不阻塞控制任务。
 */
class Pipe
{
 public:
    bool Push(const float* values, size_t count) noexcept;
    bool PushRaw(const uint8_t* data, size_t len) noexcept;

    void SetEnabled(bool enabled) noexcept { enabled_ = enabled ? 1U : 0U; }
    bool enabled() const noexcept { return enabled_ != 0U; }

    uint32_t dropped() const noexcept { return dropped_; }
    const char* name() const noexcept { return name_; }
    uint32_t queued() const noexcept;
    bool idle() const noexcept;

 private:
    friend class Telemetry;

    void Flush(uint32_t now, uint8_t* out, size_t cap, uint16_t max_frames) noexcept;

    const char* name_ = "data";
    uint8_t channel_count_ = 0;
    Protocol protocol_ = Protocol::kJustFloat;
    Transport* transport_ = nullptr;
    uint32_t period_ticks_ = 1;
    uint32_t last_flush_ = 0;
    bool used_ = false;
    volatile uint32_t dropped_ = 0;
    volatile uint8_t enabled_ = 1;
    volatile uint8_t notified_ = 0;
    void (*notify_)(void* arg) = nullptr;
    void* notify_arg_ = nullptr;
    SpscRing<float> fring_;
    SpscRing<uint8_t> rring_;
};

/**
 * @brief 遥测服务：独立线程 + 管道注册表 + 每个唤醒的 CPU 时间预算
 *
 * CPU 占用控制：
 *  - 任务优先级默认最低档，绝不抢占控制回路；
 *  - 无数据时阻塞在任务通知上，只有“缓冲空 -> 非空”才唤醒；
 *  - 每个唤醒周期只发一轮，受 cpu_budget_us 限制，超预算立即停止；
 *  - 发送失败不重试阻塞，等下一个周期。
 */
class Telemetry
{
 public:
    struct Config
    {
        uint8_t task_priority = 1;     ///< FreeRTOS 优先级（1 = 低于控制任务）
        uint16_t stack_words = 512;
        uint16_t period_ms = 5;        ///< 空闲轮询周期（同时是最大发送延迟）
        uint32_t cpu_budget_us = 200;  ///< 单次唤醒允许占用的 CPU 时间
        uint16_t max_frames_per_flush = 8;
    };

    static Telemetry& Instance();

    bool Init(const Config& cfg) noexcept;
    bool Init() noexcept { return Init(Config{}); }
    Pipe* CreatePipe(const PipeConfig& cfg) noexcept;
    bool Start() noexcept;

    bool initialized() const noexcept { return initialized_; }

    void SetCpuBudget(uint32_t us) noexcept { cfg_.cpu_budget_us = us; }
    uint32_t budget_skips() const noexcept { return budget_skips_; }
    uint32_t busy_us_last() const noexcept { return busy_us_last_; }

 private:
    static void TaskEntry(void* arg);
    static void NotifyThunk(void* arg);
    void FlushAll() noexcept;

    Config cfg_{};
    bool initialized_ = false;
    bool started_ = false;
    void* task_ = nullptr;
    volatile uint32_t budget_skips_ = 0;
    volatile uint32_t busy_us_last_ = 0;
    Pipe pipes_[XH_TELEMETRY_MAX_PIPES];
    uint8_t* arena_ = nullptr;
    size_t arena_left_ = 0;
    uint8_t tx_[XH_TELEMETRY_TX_SIZE];
};
}  // namespace xh::telemetry

#endif
