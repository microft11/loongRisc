# LoongRisc 异构设备硬件架构规范

## 1. 文档目标

本文定义 LoongRisc 异构设备 v2.0 的参考硬件结构。目标是在保留真实 NPU 基本数据流的同时，把第一版复杂度控制在个人项目可实现范围内。

本架构包含：

- Host CPU 与 Host DRAM
- Command Processor（命令处理器）
- DMA Engine
- Device SRAM
- Matrix Engine
- Vector Engine
- 状态、错误与可选中断模块

第一版明确不实现：

- 多设备、多命令队列或乱序执行
- 虚拟内存、IOMMU、页表或地址翻译
- SRAM bank 冲突建模
- 硬件 cache 一致性
- FP16/FP32、逐通道量化、稀疏计算
- Matrix/Vector 并行执行

## 2. 总体架构

```mermaid
flowchart LR
    HostCpu[Host CPU] --> HostMem[Host DRAM]
    HostCpu --> HostIf[Host Interface]
    HostIf --> CmdProc[Command Processor]
    CmdProc --> HostMem
    CmdProc --> Dma[DMA Engine]
    CmdProc --> Matrix[Matrix Engine]
    CmdProc --> Vector[Vector Engine]
    Dma <--> HostMem
    Dma <--> Sram[Device SRAM]
    Matrix <--> Sram
    Vector <--> Sram
    CmdProc --> Status[Status Error IRQ]
    Status --> HostCpu
```

Host 只负责准备命令包和描述符，并通过 `ACC_SUBMIT` 或等价 MMIO 操作启动设备。设备内部的 Command Processor 顺序执行命令，DMA/Matrix/Vector 在任意时刻最多只有一个处于执行状态。

## 3. 地址空间

### 3.1 Host 地址空间

- 32 位按字节编址。
- 包含程序、普通数据、命令缓冲和操作描述符。
- Command Processor 和 DMA 使用 Host 物理地址访问；第一版不做地址翻译。
- 命令缓冲必须 16 字节对齐，描述符至少 4 字节对齐。

### 3.2 Device SRAM 地址空间

- 与 Host 地址空间分离，从设备地址 `0` 开始。
- 参考容量：`64 KiB`；实际容量通过 `ACC_CAP(1)` 查询。
- Host 不能通过普通 `LW/SW` 直接访问。
- DMA、Matrix、Vector 共用该 SRAM。
- 最低合法对齐为 4 字节；推荐数据块按 16 字节对齐。

### 3.3 MMIO 控制窗口

参考平台在 `0xFFFF0000` 起保留 4 KiB：

| 偏移 | 寄存器 | 访问 | 说明 |
| --- | --- | --- | --- |
| `0x000` | `DEVICE_ID` | R | 固定设备标识 |
| `0x004` | `VERSION` | R | `0x00020000` |
| `0x008` | `SRAM_BYTES` | R | SRAM 容量 |
| `0x00C` | `MAX_COMMANDS` | R | 单次最大命令数 |
| `0x010` | `STATUS` | R | 设备空闲/忙碌/错误 |
| `0x014` | `CMD_BASE` | R/W | Host 命令缓冲地址 |
| `0x018` | `CMD_COUNT` | R/W | 命令数量 |
| `0x01C` | `DOORBELL` | W | 写 1 提交 |
| `0x020` | `LAST_SUBMIT_ID` | R | 最近成功生成的 ID |
| `0x024` | `COMPLETE_ID` | R | 最近完成的 ID |
| `0x028` | `ERROR_CODE` | R | 最近错误码 |
| `0x02C` | `ERROR_TAG` | R | 出错命令的 `userTag` |
| `0x030` | `IRQ_STATUS` | R/W1C | 完成/错误中断状态 |
| `0x034` | `IRQ_ENABLE` | R/W | 中断开关 |

`ACC_SUBMIT/WAIT/POLL/BARRIER/CAP` 可由 CPU 直接连到 Host Interface，也可由微架构降级成上述 MMIO 序列。软件看到的行为必须一致。

## 4. 模块说明

### 4.1 Host Interface

职责：

- 接收 Host 控制指令或 MMIO 请求。
- 检查命令缓冲地址、命令数量和设备忙闲状态。
- 分配单调递增的非零 `submission_id`。
- 向 Command Processor 发出启动请求。
- 为 `ACC_WAIT/POLL/CAP` 返回状态。

第一版单队列策略：

- 设备忙碌时仍可接受一个等待中的提交是可选能力。
- 最小实现可以在忙碌时拒绝新提交，并返回 `submission_id=0`。

### 4.2 Command Processor

职责：

1. 从 Host DRAM 读取 32 字节命令包。
2. 校验版本、长度、保留位和 opcode。
3. 读取对应操作描述符。
4. 启动 DMA、Matrix 或 Vector Engine。
5. 等待该命令完成，再读取下一条。
6. 更新完成计数、错误码和最终 submission 状态。

状态机：

| 状态 | 行为 |
| --- | --- |
| `IDLE` | 等待提交 |
| `FETCH_COMMAND` | 读取命令包 |
| `CHECK_COMMAND` | 校验头部 |
| `FETCH_DESCRIPTOR` | 读取描述符 |
| `DISPATCH` | 启动目标模块 |
| `WAIT_ENGINE` | 等待模块完成 |
| `NEXT` | 命令索引加 1 |
| `DONE` | 写完成状态 |
| `ERROR` | 记录错误并终止提交 |

第一版可以把 Host DRAM 读取抽象为简单同步端口，不要求实现 AXI 或 PCIe 协议。

### 4.3 DMA Engine

第一版 DMA 是 32 位字搬运器：

- `DMA_H2D`：逐字读取 Host DRAM 并写 SRAM。
- `DMA_D2H`：逐字读取 SRAM 并写 Host DRAM。
- `DMA_FILL`：把同一 32 位值写入指定 SRAM 区间。

最小状态机：`IDLE -> CHECK -> READ -> WRITE -> DONE/ERROR`。

限制：

- 地址与长度必须 4 字节对齐。
- 每周期处理一个字即可，不要求 burst。
- 不支持 scatter-gather、二维 stride、跨页检查。

### 4.4 Device SRAM

参考实现为单一逻辑 SRAM：

- 宽度：32 位。
- 容量：参考 `64 KiB`。
- 端口：最小实现可以是单端口。
- 仲裁：由于设备命令严格顺序，DMA/Matrix/Vector 不会并发，因此用模块选择 MUX 即可，不必实现复杂多主仲裁器。

仿真器使用字节数组建模；RTL 可使用 FPGA block RAM 或行为级数组。

### 4.5 Matrix Engine

第一版只实现 `M_BMM`。

数据流：

1. 从 SRAM 读取 A、B。
2. 按 `batch -> m -> n -> k` 四重循环计算。
3. 使用 INT32 累加。
4. 根据 `outputType` 写 INT32，或执行逐张量 requant 后写 INT8。

建议的入门实现：

- 只放置 1 个 INT8 乘法器与 1 个 INT32 累加器。
- 每周期完成一个 `A×B` 乘加，功能正确优先。
- 不实现 systolic array、tiling cache 或流水并行。
- INT8 写 SRAM 时可做 read-modify-write，或在 SRAM 接口增加字节写使能。

后续可在不改 ISA 的前提下，把内部实现替换为多 MAC 或 systolic array。

### 4.6 Vector Engine

第一版使用流式逐元素结构，支持：

- 二元：`V_ADD/V_MUL/V_MAX`
- 一元：`V_RELU`
- 类型转换：`V_REQUANT`

建议实现：

- 单 lane，每周期读取/计算/写回一个元素。
- INT8 运算执行饱和；INT32 运算由软件保证不溢出。
- `V_RELU` 允许原地执行，其余操作使用独立输出区。
- 第一版不实现向量寄存器文件；所有操作数都位于共享 SRAM。

### 4.7 状态、错误与中断

设备至少维护：

- 当前 `submission_id`
- 当前命令索引
- 最近完成 ID
- 设备状态
- 错误码
- 出错命令 `userTag`

中断是可选模块。没有中断时，Runtime 使用 `ACC_POLL` 或 `ACC_WAIT`。第一版仿真器可只实现轮询。

## 5. 提交与执行流程

一次 BMM 的典型流程：

1. Runtime 在 Host DRAM 准备 A、B 和输出缓冲。
2. Runtime 分配 Device SRAM 区域。
3. 构造 `DMA_H2D(A)`、`DMA_H2D(B)` 命令。
4. 构造 `M_BMM` 描述符与命令。
5. 构造 `DMA_D2H(C)` 命令。
6. Host 执行 `ACC_SUBMIT`。
7. Command Processor 顺序执行三类命令。
8. Host 执行 `ACC_WAIT`。
9. Runtime 从 Host 输出缓冲读取 C。

Vector 命令可插在 BMM 与下载之间，对 BMM 的 SRAM 输出继续处理，从而避免中间结果回传 Host。

## 6. 内存顺序

- Host 提交边界提供 release：命令、描述符和 DMA 输入在设备读取前可见。
- 设备内部命令严格顺序：前一命令完成后，后一命令必定看到其 SRAM 写入。
- Host 完成边界提供 acquire：`DMA_D2H` 的结果在 `ACC_WAIT` 返回后可见。
- 无硬件一致性平台应使用 coherent/non-cacheable 命令与 DMA 缓冲，或由 Host Interface/Runtime 执行 cache 维护。

## 7. 错误处理

任一模块发现错误：

1. 停止当前命令。
2. 向 Command Processor 返回错误码。
3. Command Processor 记录 `userTag` 和命令索引。
4. 当前提交进入 ERROR，剩余命令不执行。
5. 已执行命令产生的内存写入不回滚。

复位后设备回到 IDLE；是否保留错误寄存器由实现定义，参考实现清零。

## 8. 第一版实现顺序

1. Command Processor + 设备状态寄存器
2. Device SRAM + `DMA_FILL`
3. `DMA_H2D/D2H`
4. Vector Engine：先 `V_RELU`，再二元操作与 requant
5. Matrix Engine：INT32 输出 BMM
6. Matrix INT8 requant 输出
7. 可选中断

每增加一个模块，都应先在仿真器中通过同一命令包做参考模型，再实现 RTL。

## 9. 后续扩展

- 多队列与命令依赖事件
- 双缓冲和 DMA/计算重叠
- SRAM 多 bank 与冲突建模
- FP16、逐通道量化、卷积命令
- Matrix systolic array
- IOMMU 与虚拟地址
- 性能计数器和 cycle-accurate 模式
