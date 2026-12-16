# X-HiBer-Module-Telemetry

面向嵌入式（STM32 等）与 X-HiBer 库群的遥测库：把控制任务里的浮点/原始数据编码为
**JustFloat / FireWater / RawData** 三种协议之一，经多管道汇聚后从两种出口发出——
**X-HiBer-UART 端口直发** 或 **X-HiBer-CANStream 流式源**。数据源只持有管道对象并推数据，
编码与发送全部由低优先级遥测服务线程完成，CPU 占用受预算硬约束。

## 定位

- **JustFloat**：`N × float32` 小端 + 帧尾 `00 00 80 7F`，VOFA+/FluxScope 原生格式，带宽最低；
- **FireWater**：`name:v0,v1,...\n` 文本行，串口终端可直接读；
- **RawData**：原样字节透传，自定义帧结构走 `PushRaw()`；
- **多管道**：最多 `XH_TELEMETRY_MAX_PIPES` 条，各管道独立协议/周期/出口；
- **CPU 预算**：服务线程优先级默认最低档（`XH_OS_PRIO_LOW`），每轮发送受
  `cpu_budget_us` 硬限制（X-HiBer-OS 周期计数接口），超预算立即停本轮。

```
数据源任务（控制回路）              遥测服务线程（低优先级）                出口
┌────────────┐   Push/PushRaw   ┌──────────────┐   批量编码+合并   ┌──────────────────────┐
│ chassis /  │ ───────────────▶ │ Pipe × N     │ ───────────────▶ │ X-HiBer-UART 端口    │
│ imu / ...  │   SPSC 环形缓冲   │ (协议编码)    │   非阻塞 Write   │ X-HiBer-CANStream 源 │
└────────────┘                  └──────────────┘                  │ lwIP UDP/TCP（可选） │
                                                                  └──────────────────────┘
```

## 两种出口

| 出口 | 入口 API | 说明 |
|---|---|---|
| X-HiBer-UART 端口直发 | `XH_TELEMETRY_v1_UartTransport(port)` | USART 与 USB CDC（`XH_UART_KIND_USB_CDC_ST`）端口通用；内部走 `XH_UART_v1_Write(port, data, len, 0)` 非阻塞 |
| CANStream 流式源 | `XH_TELEMETRY_v1_CansSourceCreate` + `XH_TELEMETRY_v1_CansSource` | 编码帧进内部 SPSC 环，CANStream 会话线程以字节流模式（`XH_CANS_RECORD_STREAM`）经 `src_fn` 拉取 |
| lwIP UDP/TCP（可选） | `XH_TELEMETRY_v1_UdpTransport` / `XH_TELEMETRY_v1_TcpTransport` | 需 `XH_TELEMETRY_LWIP=ON` 编译 |

USB CDC 无需单独传输类：向 X-HiBer-UART 注册 `XH_UART_KIND_USB_CDC_ST` 端口后，
与 USART 端口一样传给 `XH_TELEMETRY_v1_UartTransport` 即可。

## 依赖与集成

| 依赖 | 用途 | 链接 |
|---|---|---|
| X-HiBer-OS | 线程 / 信号量 / 毫秒节拍 / 优先级档位 / 周期计数（CPU 预算计量） | `if(TARGET xhiber_os)` → PUBLIC |
| X-HiBer-UART | UART 出口端口适配 | `if(TARGET xhiber_uart)` → PUBLIC |
| X-HiBer-CANStream | （可选，消费侧）流式源出口 | 应用侧自行链接 |
| lwIP | （可选）UDP/TCP 出口 | `XH_TELEMETRY_LWIP` 选项 + `if(TARGET lwip)` |

家族铁律：**不得依赖 LibXR**。

```cmake
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-UART)
add_subdirectory(submodules/X-HiBer-Module-Telemetry)
target_link_libraries(app PRIVATE xhiber_telemetry)
```

### 构建变量

| 变量 | 默认 | 含义 |
|---|---|---|
| `XH_TELEMETRY_LIB_TYPE` | `STATIC` | 库类型，`STATIC` 或 `OBJECT`（缓存变量） |
| `XH_TELEMETRY_LWIP` | `OFF` | 编译 lwIP UDP/TCP 出口 |

### 可覆盖宏

| 宏 | 默认 | 含义 |
|---|---|---|
| `XH_TELEMETRY_MAX_PIPES` | 8 | 管道数上限 |
| `XH_TELEMETRY_ARENA_SIZE` | 4096 | 管道环形缓冲总内存（字节） |
| `XH_TELEMETRY_TX_SIZE` | 512 | 单次合并编码缓冲 |
| `XH_TELEMETRY_MAX_CANS_SOURCES` | 2 | CANStream 流式源数上限 |
| `XH_TELEMETRY_CANS_ARENA_SIZE` | 1024 | 流式源环形缓冲总内存（字节） |
| `XH_TELEMETRY_UART_MTU` | 512 | UART 出口单次写入上限（RawData 分块） |
| `XH_TELEMETRY_UART_TRANSPORTS` | 4 | `XH_TELEMETRY_v1_UartTransport` 适配器池大小 |

## 快速上手

完整可编译示例见 [docs/quickstart.md](docs/quickstart.md)。最小形态：

```cpp
#include "xh_telemetry.hpp"
#include "transports/xh_transport_uart.hpp"

using namespace XH::Telemetry::v1;

/* port = XH_UART_v1_Register 得到的 X-HiBer-UART 端口句柄 */
UartTransport uart(port);

Telemetry& telemetry = Telemetry::Instance();
telemetry.Init();
Pipe* pipe = telemetry.CreatePipe({
    .name = "bal", .channels = nullptr, .channel_count = 4,
    .protocol = Protocol::kJustFloat, .transport = &uart,
    .period_ms = 10, .ring_frames = 16});
telemetry.Start();

/* 控制任务里，每次更新： */
float values[4] = {/* ... */};
pipe->Push(values, 4);
```

## C API 清单（`xh_telemetry.h`，统一 `XH_TELEMETRY_v1_*`）

C++ 为权威实现（`XH::Telemetry::v1`），C 接口为浅转接层：空指针防护 + 字段透传 +
状态码映射，配置归一化与全部逻辑均在 C++ 侧，功能演进以 C++ 头为准。

| 函数 | 说明 |
|---|---|
| `XH_TELEMETRY_v1_Init(cfg)` | 初始化服务（`NULL` = 全默认配置） |
| `XH_TELEMETRY_v1_CreatePipe(cfg)` | 创建管道 |
| `XH_TELEMETRY_v1_Start()` | 启动服务线程（NONE 后端进入 Poll 模式） |
| `XH_TELEMETRY_v1_Poll()` | 无 RTOS 后端的泵，主循环调用 |
| `XH_TELEMETRY_v1_PushF32(pipe, v, n)` | 推一帧浮点（JustFloat/FireWater） |
| `XH_TELEMETRY_v1_PushRaw(pipe, p, len)` | 推原始字节（RawData） |
| `XH_TELEMETRY_v1_PipeQueued / _PipeDropped` | 管道观测（积压帧数 / 丢弃计数） |
| `XH_TELEMETRY_v1_SetCpuBudget(us)` / `_BusyUs()` / `_BudgetSkips()` | CPU 预算调整与观测 |
| `XH_TELEMETRY_v1_UartTransport(port)` | UART/USB CDC 端口出口 |
| `XH_TELEMETRY_v1_UdpTransport / _TcpTransport(ip, port)` | lwIP 出口（可选） |
| `XH_TELEMETRY_v1_CansSourceCreate(cfg, out)` | 创建 CANStream 流式源 |
| `XH_TELEMETRY_v1_CansSourceTransport(src)` | 该源的传输出口，填入管道配置 |
| `XH_TELEMETRY_v1_CansSource(ctx, buf, cap)` | 源函数本体，直接填 `XH_CANS_Config.src_fn` |
| `XH_TELEMETRY_v1_CansSourceQueued / _CansSourceDropped` | 流式源观测（积压字节 / 丢弃计数） |
| `XH_TELEMETRY_v1_Version()` | 版本字符串 |

## 配置逐字段

### `PipeConfig`（C：`XH_TELEMETRY_PipeCfg`）

| 字段 | 类型/默认 | 说明 |
|---|---|---|
| `name` | `const char*` / `"data"` | 管道名，FireWater 行前缀 |
| `channels` | `const char* const*` / `nullptr` | FireWater 可选通道名（当前未参与编码） |
| `channel_count` | `uint8_t` / 0 | 每帧通道数（JustFloat/FireWater；0 视为 1） |
| `protocol` | `Protocol` / `kJustFloat` | `kJustFloat` / `kFireWater` / `kRawData` |
| `transport` | `Transport*` / `nullptr` | 出口；`nullptr` 管道只积压不发送 |
| `period_ms` | `uint16_t` / 10 | 最快发送周期；多帧合并为一次写入 |
| `ring_frames` | `uint16_t` / 8 | 环形缓冲容量：浮点管道=帧数，RawData=字节数 |

### `Telemetry::Config`（C：`XH_TELEMETRY_Cfg`）

| 字段 | 类型/默认 | 说明 |
|---|---|---|
| `priority` | `XH_OS_Priority` / `XH_OS_PRIO_LOW` | 服务线程优先级档位；控制任务应取 `XH_OS_PRIO_NORMAL` 及以上 |
| `stack_size` | `uint32_t` / 2048 | 服务线程栈（字节） |
| `thread_name` | `const char*` / `"xh_tele"` | 调试名 |
| `period_ms` | `uint16_t` / 5 | 空闲轮询周期，同时是最大发送延迟 |
| `cpu_budget_us` | `uint32_t` / 200 | 单次唤醒允许占用的 CPU 时间，超出立即停止本轮 |
| `max_frames_per_flush` | `uint16_t` / 8 | 单轮每管道最多编码帧数 |

### `CansSource::Config`（C：`XH_TELEMETRY_CansSourceCfg`）

| 字段 | 类型/默认 | 说明 |
|---|---|---|
| `ring_bytes` | `uint16_t` / 512 | 内部 SPSC 环容量（字节，自动取 2 的幂）；满即丢并计数 |

## 行为与约束

- **单生产者**：每条管道的 `Push`/`PushRaw` 只应由一个任务调用；内部 SPSC 环生产者只写
  head、消费者只写 tail，单核无需关中断。
- **满丢不阻塞**：环形缓冲满时整帧丢弃并计数（`dropped`），`Push` 永不阻塞控制任务。
- **空→非空才唤醒**：`Push` 只在缓冲由空变非空时投递信号量；服务线程平时阻塞在信号量上，
  超时兜底周期为 `period_ms`。
- **出口失败不重试**：`Transport::Write` 契约为非阻塞；失败数据留在管道内等下一个周期。
- **CPU 预算**：每轮发送用 X-HiBer-OS 周期计数接口计量（`XH_OS_v1_CycleCount`，
  Cortex-M 为 DWT CYCCNT，无硬件周期计数器的环境退化为微秒计数），超 `cpu_budget_us`
  立即停止本轮并计 `budget_skips`；`XH_OS_v1_CyclesPerUs()` 返回 0（无时间基准）时
  预算计量禁用，按无预算处理，耗时差一律按无符号减法处理回绕。
- **线程要求**：`Push`/`PushRaw` 应在任务上下文调用（信号量投递走线程接口）；
  无 RTOS 后端（`XH_OS_STYLE_NONE`）时 `Start()` 不创建线程，主循环调
  `XH_TELEMETRY_v1_Poll()` 推进。
- **CANStream 源**：生产者（遥测线程）与消费者（CANStream 会话线程）各自单线程；
  拉取按字节流模式配置（`record = XH_CANS_RECORD_STREAM`），JustFloat/FireWater
  帧自带边界标记，接收侧按字节流重组即可，不使用 `RECORD_FIXED`。
- 无堆分配：管道环形缓冲与流式源环均取自静态 arena（`XH_TELEMETRY_ARENA_SIZE` /
  `XH_TELEMETRY_CANS_ARENA_SIZE`），创建失败返回空句柄。

## 测试

主机单测覆盖编码字节序列、环形缓冲溢出/回绕/提交、遥测服务全链路（JustFloat/FireWater/
RawData）、UART 出口重试语义、CANStream 源环搬运与池管理（OS/UART 用桩）：

```powershell
g++ -std=c++20 -O2 -Wall -Wextra -I include -I ..\X-HiBer-OS\Interface\include `
    -I ..\X-HiBer-UART\include tests\test_encode_ring.cpp tests\xh_stubs.cpp `
    src\encode.cpp src\telemetry.cpp src\cans_source.cpp src\transports\uart.cpp `
    -o build\test_encode_ring.exe
.\build\test_encode_ring.exe   # 期望输出 ALL PASS
```

## 性能与资源开销

独立编译（同工具链同 `-Os` 档，不含可选 lwIP 出口）：FLASH 3455 B / SRAM 6448 B；SRAM 主体为管道 arena（默认 4096 B，`XH_TELEMETRY_ARENA_SIZE` 可调）。

## 许可证

本项目采用 **OH IT'S HiBer'S SHIT 私有许可证（OIHS）版本 1.2**。OIHS 是私有、源码可用的许可证，不是开源许可证，不向公众授予使用许可。

除 OIHS 1.2 明确允许的情形外，任何使用均须取得单独的书面 OIHS-UAL；商业使用须取得明确允许商业使用的 UAL。官方发布的二进制发行文件可无需 UAL 用于非商业用途。贡献受 OIHS-CLA 管辖（参见 https://github.com/HiBer2007/OIHS）。

- 英文正式文本：[LICENSE](LICENSE)
- 中文译本：[LICENSE.CN](LICENSE.CN)

SPDX-License-Identifier: LicenseRef-OIHS-1.2
