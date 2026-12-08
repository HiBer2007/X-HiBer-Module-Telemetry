// SPDX-License-Identifier: LGPL-3.0-or-later
/**
 * @file    xh_telemetry.h
 * @brief   X-HiBer-Module-Telemetry 的 C ABI 接口。
 *
 * 函数统一 XH_TELEMETRY_v1_* 前缀；管道 / 传输均为不透明句柄。
 */
#ifndef XH_TELEMETRY_H
#define XH_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

#include "xh_def.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** 管道句柄（XH::Telemetry::v1::Pipe 的不透明视图）。 */
    typedef struct XH_TELEMETRY_Pipe XH_TELEMETRY_Pipe;

    /** 传输句柄（XH::Telemetry::v1::Transport 的不透明视图）。 */
    typedef struct XH_TELEMETRY_Transport XH_TELEMETRY_Transport;

    typedef enum XH_TELEMETRY_Protocol : int32_t
    {
        XH_TELEMETRY_PROTOCOL_JUSTFLOAT = 0,
        XH_TELEMETRY_PROTOCOL_FIREWATER = 1,
        XH_TELEMETRY_PROTOCOL_RAWDATA = 2,
    } XH_TELEMETRY_Protocol;

    /** 遥测服务配置（0 值 = 默认）。 */
    typedef struct XH_TELEMETRY_Cfg
    {
        int32_t priority;             /* XH_OS_Priority 档位；0 = XH_OS_PRIO_LOW */
        uint32_t stack_size;           /* 服务线程栈（字节）；0 = 2048 */
        uint16_t period_ms;            /* 空闲轮询周期；0 = 5 */
        uint32_t cpu_budget_us;        /* 单次唤醒 CPU 预算；0 = 200 */
        uint16_t max_frames_per_flush; /* 单轮最多编码帧数；0 = 8 */
    } XH_TELEMETRY_Cfg;

    typedef struct XH_TELEMETRY_PipeCfg
    {
        const char* name;
        const char* const* channels; /* FireWater 可选通道名（可为 NULL） */
        uint8_t channel_count;       /* 每帧通道数（JustFloat/FireWater） */
        uint8_t protocol;            /* XH_TELEMETRY_Protocol */
        XH_TELEMETRY_Transport* transport;
        uint16_t period_ms;   /* 最快发送周期；0 = 10 */
        uint16_t ring_frames; /* 环形缓冲：浮点管道=帧数，RawData=字节数；0 = 8 */
    } XH_TELEMETRY_PipeCfg;

    /* ------------------------------ 服务生命周期 ------------------------------ */

    bool XH_TELEMETRY_v1_Init(const XH_TELEMETRY_Cfg* cfg); /* NULL = 全默认 */
    XH_TELEMETRY_Pipe* XH_TELEMETRY_v1_CreatePipe(const XH_TELEMETRY_PipeCfg* cfg);
    bool XH_TELEMETRY_v1_Start(void);

    /** 无 RTOS 后端（XH_OS_STYLE_NONE）的泵：主循环里调用，每次推进一轮发送。 */
    void XH_TELEMETRY_v1_Poll(void);

    /* ------------------------------ 数据源入口 ------------------------------ */

    bool XH_TELEMETRY_v1_PushF32(XH_TELEMETRY_Pipe* pipe, const float* values, uint32_t count);
    bool XH_TELEMETRY_v1_PushRaw(XH_TELEMETRY_Pipe* pipe, const uint8_t* data, uint32_t len);

    uint32_t XH_TELEMETRY_v1_PipeQueued(const XH_TELEMETRY_Pipe* pipe);
    uint32_t XH_TELEMETRY_v1_PipeDropped(const XH_TELEMETRY_Pipe* pipe);

    /* ------------------------------ 预算与观测 ------------------------------ */

    void XH_TELEMETRY_v1_SetCpuBudget(uint32_t us);
    uint32_t XH_TELEMETRY_v1_BusyUs(void);
    uint32_t XH_TELEMETRY_v1_BudgetSkips(void);

    /* ------------------------------ 传输出口 ------------------------------ */

    /**
     * X-HiBer-UART 端口适配器（USART 与 USB_CDC_ST 端口通用）。
     * 内部走 XH_UART_v1_Write(port, data, len, 0)：非阻塞，失败即丢本周期不重试。
     * 同一端口重复调用返回同一句柄。
     */
    XH_TELEMETRY_Transport* XH_TELEMETRY_v1_UartTransport(void* uart_port);

    /* lwIP UDP/TCP 出口（需编译选项 XH_TELEMETRY_LWIP=ON，未启用时返回 NULL）。 */
    XH_TELEMETRY_Transport* XH_TELEMETRY_v1_UdpTransport(const char* ip, uint16_t port);
    XH_TELEMETRY_Transport* XH_TELEMETRY_v1_TcpTransport(const char* ip, uint16_t port);

    /* ------------------------ CANStream 流式源出口 ------------------------ */

    typedef struct XH_TELEMETRY_CansSourceCfg
    {
        uint16_t ring_bytes; /* 内部 SPSC 环容量（字节）；0 = 512，实际取 2 的幂 */
    } XH_TELEMETRY_CansSourceCfg;

    /**
     * 创建流式源（静态池，上限 XH_TELEMETRY_MAX_CANS_SOURCES 个）。
     * 出来的句柄填入 XH_CANS_Config：.src_fn = XH_TELEMETRY_v1_CansSource，
     * .src_ctx = 句柄，.record = XH_CANS_RECORD_STREAM（字节流模式）。
     */
    XH_Status XH_TELEMETRY_v1_CansSourceCreate(const XH_TELEMETRY_CansSourceCfg* cfg, void** out);

    /** 该源的传输出口，填入 XH_TELEMETRY_PipeCfg::transport。 */
    XH_TELEMETRY_Transport* XH_TELEMETRY_v1_CansSourceTransport(void* cans_source);

    /**
     * CANStream 源函数（签名与 XH_CANS_Config.src_fn 完全一致，可直接填 .src_fn）：
     * 从源内部 SPSC 环搬 <= cap 字节到 buf，返回搬出的字节数，0 = 本拍无数据。
     */
    uint32_t XH_TELEMETRY_v1_CansSource(void* ctx, uint8_t* buf, uint32_t cap);

    /* 流式源观测：积压字节数 / 累计丢弃字节计数。 */
    uint32_t XH_TELEMETRY_v1_CansSourceQueued(void* cans_source);
    uint32_t XH_TELEMETRY_v1_CansSourceDropped(void* cans_source);

    const char* XH_TELEMETRY_v1_Version(void);

#ifdef __cplusplus
}
#endif

#endif
