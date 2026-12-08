# 快速上手（面向集成工程师）

本文给出两个完整最小集成示例：**UART 出口** 与 **CANStream 流式源出口**。
代码标识符英文、注释中文；编译期依赖见 [README.md](../README.md)。

> 分层说明：库的权威实现是 C++（`XH::Telemetry::v1`），`xh_telemetry.h` 的
> `XH_TELEMETRY_v1_*` 为浅转接层（字段透传 + 状态码映射）。示例以 C 为主
> （多数固件集成习惯），C++ 等价写法在各节给出。

## 前置条件

1. 工程已引入 X-HiBer-OS 并选定后端（CMSIS-RTOS V1/V2 或裸机 NONE）；
2. UART 示例需 X-HiBer-UART；CANStream 示例另需 X-HiBer-CANStream 与至少一条
   X-HiBer CAN 总线；
3. CMake 集成：

```cmake
add_subdirectory(submodules/X-HiBer-OS)      # 必需
add_subdirectory(submodules/X-HiBer-UART)     # UART 出口 / CANStream 均建议引入
add_subdirectory(submodules/X-HiBer-Module-Telemetry)
target_link_libraries(app PRIVATE xhiber_telemetry)
# 可选：set(XH_TELEMETRY_LWIP ON) 启用 lwIP 出口
```

`xhiber_telemetry` 以 `if(TARGET xhiber_os)` / `if(TARGET xhiber_uart)` 守卫链接，
两个依赖目标缺失时对应能力自动裁剪（仅编码器可用）。

---

## 示例 A：UART 出口（JustFloat）

### 1. 注册 X-HiBer-UART 端口（固件初始化阶段，RTOS 启动前）

```c
#include "xh_uart.h"

extern UART_HandleTypeDef huart1;   /* CubeMX 生成 */

void Tele_UartSetup(void)
{
    XH_UART_PortCfg cfg = {
        .kind = XH_UART_KIND_USART,
        .instance = &huart1,
        .baud = 115200,
        .rx_size = 512,
        .tx_size = 512,
        .use_ccm = false,
        .name = "tele",
        .thread = {.name = NULL},      /* 不额外建泵线程 */
        .rx_mode = XH_UART_MODE_AUTO,
        .tx_mode = XH_UART_MODE_AUTO,
    };
    void* port = NULL;
    XH_UART_v1_Init();
    XH_UART_v1_Register(&cfg, &port);
    XH_UART_v1_Start();

    Tele_SetPort(port);   /* 交给遥测初始化，见下 */
}
```

USB CDC 场景完全一致，只是 `kind` 换 `XH_UART_KIND_USB_CDC_ST`、
`instance` 传设备句柄——遥测侧没有任何差别。

### 2. 创建管道并启动（C）

```c
#include "xh_telemetry.h"

static XH_TELEMETRY_Pipe* s_pipe;

void Tele_Init(void* uart_port)
{
    XH_TELEMETRY_v1_Init(NULL);            /* 默认配置：LOW 优先级 + 200 us 预算 */

    XH_TELEMETRY_PipeCfg pc = {
        .name = "bal",
        .channels = NULL,
        .channel_count = 4,
        .protocol = XH_TELEMETRY_PROTOCOL_JUSTFLOAT,
        .transport = XH_TELEMETRY_v1_UartTransport(uart_port),
        .period_ms = 10,
        .ring_frames = 16,
    };
    s_pipe = XH_TELEMETRY_v1_CreatePipe(&pc);
    XH_TELEMETRY_v1_Start();
}
```

### 3. 控制任务里推数据

```c
float values[4] = {pitch, gyro, target, out};
XH_TELEMETRY_v1_PushF32(s_pipe, values, 4);
```

C++ 等价写法（`xh_telemetry.hpp`，命名空间 `XH::Telemetry::v1`）：

```cpp
#include "xh_telemetry.hpp"
#include "transports/xh_transport_uart.hpp"

using namespace XH::Telemetry::v1;

static UartTransport s_uart;        /* 在拿到端口句柄后 s_uart.Attach(port); */

void TeleInit(void* port)
{
    s_uart.Attach(port);
    auto& t = Telemetry::Instance();
    t.Init({.period_ms = 5, .cpu_budget_us = 200});
    Pipe* pipe = t.CreatePipe({.name = "bal", .channel_count = 4,
                               .protocol = Protocol::kJustFloat, .transport = &s_uart,
                               .period_ms = 10, .ring_frames = 16});
    t.Start();
}
```

裸机（`XH_OS_STYLE_NONE`）后端：跳过信号量语义，主循环追加
`XH_TELEMETRY_v1_Poll();` 即可，其余代码不变。

**验收**：上位机选 JustFloat 模式收 `huart1`，能看到 4 通道波形；
遥测侧 `XH_TELEMETRY_v1_PipeDropped(s_pipe)` 恒为 0（偶发非 0 说明控制周期快于
`period_ms` 或 UART 带宽不足，先调大 `period_ms` 或波特率）。

---

## 示例 B：CANStream 流式源出口（FireWater）

遥测库本身作为 CANStream 的**内部数据源**注册：编码后的帧进流式源内部 SPSC 环，
CANStream 会话线程经 `src_fn` 拉取并分帧到 CAN 总线，由对端设备重组为字节流。

### 1. 创建流式源并挂管道

```c
#include "xh_cans.h"
#include "xh_telemetry.h"

static XH_TELEMETRY_Pipe* s_pipe;

void Tele_CansSetup(void)
{
    /* 1) 创建流式源（静态池，默认环 512 字节） */
    XH_TELEMETRY_CansSourceCfg scc = {.ring_bytes = 512};
    void* src = NULL;
    XH_TELEMETRY_v1_CansSourceCreate(&scc, &src);

    /* 2) 遥测服务 + 管道，出口指向该源 */
    XH_TELEMETRY_v1_Init(NULL);
    XH_TELEMETRY_PipeCfg pc = {
        .name = "chassis",
        .channels = NULL,
        .channel_count = 6,
        .protocol = XH_TELEMETRY_PROTOCOL_FIREWATER,
        .transport = XH_TELEMETRY_v1_CansSourceTransport(src),
        .period_ms = 20,
        .ring_frames = 8,
    };
    s_pipe = XH_TELEMETRY_v1_CreatePipe(&pc);
    XH_TELEMETRY_v1_Start();

    /* 3) 打开 CANStream 会话：src_fn 直接填遥测源函数，字节流模式 */
    XH_CANS_Config cc = {
        .name = "tele",
        .src_fn = XH_TELEMETRY_v1_CansSource,   /* 签名与 src_fn 契约完全一致 */
        .src_ctx = src,
        .bus_index = 0,
        .type_id = 0x20,
        .chunk = 6,
        .credit = 8,
        .record = XH_CANS_RECORD_STREAM,        /* 按字节流拉取 */
    };
    void* session = NULL;
    XH_CANS_v1_Init();
    XH_CANS_v1_Open(&cc, &session);
    XH_CANS_v1_Start();      /* 或裸机主循环 XH_CANS_v1_Poll() */
}
```

### 2. 控制任务里推数据（与示例 A 完全相同）

```c
XH_TELEMETRY_v1_PushF32(s_pipe, values, 6);
```

### 配法要点

- `record` 必须用 **`XH_CANS_RECORD_STREAM`**（字节流）：JustFloat/FireWater 帧自带
  边界（帧尾 `00 00 80 7F` / 文本换行），接收侧按流重组即可；不要用 `RECORD_FIXED`。
- `chunk`（每 CAN 帧载荷）与 `credit`（流控窗口）决定 CAN 侧吞吐；遥测带宽需求
  `≈ period_ms` 周期内的编码字节数，超出时源环会满丢并计数。
- 会话线程（`XH_CANS_Config.thread`）与遥测服务线程各自独立、互不阻塞；
  流式源环是单生产者（遥测线程）单消费者（会话线程）SPSC，单核无锁。
- 源环观测：C 侧 `XH_TELEMETRY_v1_CansSourceQueued(src)` / `_CansSourceDropped(src)`
  查积压与丢弃计数；C++ 侧可用 `CansSource::queued()/dropped()`
  （`xh_telemetry_cans.hpp`）。

**验收**：对端设备把该会话的 `dst` 输出接到串口/文件，可看到
`chassis:v0,v1,...\n` 文本行按推流节奏出现。

---

## 排查清单（无数据时）

1. `s_pipe == NULL`：`XH_TELEMETRY_MAX_PIPES` 用尽或 arena 不足（调大
   `XH_TELEMETRY_ARENA_SIZE`）；
2. 管道 `queued` 持续增长、`dropped` 为 0：出口 `transport` 为 NULL 或
   `period_ms` 配置过小、发送一直失败（UART 忙 / CAN 无 credit）；
3. `dropped` 增长：控制周期快于 `period_ms`，或出口带宽不足（提高波特率 / `chunk`）；
4. `XH_TELEMETRY_v1_BusyUs()` 常态贴近 `cpu_budget_us` 且 `BudgetSkips()` 增长：
   预算过小，先增大 `cpu_budget_us` 或减小 `max_frames_per_flush`；
5. 裸机后端忘了在主循环调 `XH_TELEMETRY_v1_Poll()` / `XH_CANS_v1_Poll()`。
