#ifndef XH_TELEMETRY_C_H
#define XH_TELEMETRY_C_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct xh_telemetry_pipe xh_telemetry_pipe_t;

    typedef enum
    {
        XH_TELEMETRY_JUSTFLOAT = 0,
        XH_TELEMETRY_FIREWATER = 1,
        XH_TELEMETRY_RAWDATA = 2,
    } xh_telemetry_protocol_t;

    typedef struct
    {
        const char* name;
        const char* const* channels;
        uint8_t channel_count;
        uint8_t protocol;   /* xh_telemetry_protocol_t */
        void* transport;    /* xh_transport_* 返回的句柄 */
        uint16_t period_ms;
        uint16_t ring_frames;
    } xh_telemetry_pipe_cfg_t;

    /* 传输后端（全部为进程内单例，重复调用返回同一对象） */
    void* xh_transport_usb_cdc(void);
    void* xh_transport_uart(void* huart); /* 传 UART_HandleTypeDef* */
    void* xh_transport_udp(const char* ip, uint16_t port);
    void* xh_transport_tcp(const char* ip, uint16_t port);

    bool xh_telemetry_init(void);
    xh_telemetry_pipe_t* xh_telemetry_create_pipe(const xh_telemetry_pipe_cfg_t* cfg);
    bool xh_telemetry_start(void);

    bool xh_telemetry_push_f32(xh_telemetry_pipe_t* pipe, const float* values, uint32_t count);
    bool xh_telemetry_push_raw(xh_telemetry_pipe_t* pipe, const uint8_t* data, uint32_t len);

    void xh_telemetry_set_cpu_budget(uint32_t us);
    uint32_t xh_telemetry_busy_us(void);

#ifdef __cplusplus
}
#endif

#endif
