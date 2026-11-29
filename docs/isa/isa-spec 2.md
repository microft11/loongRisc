# LoongRisc ISA 规范

## 1. 概述

LoongRisc 是面向学习与实验的精简指令集（RISC）架构，目标如下：

- 指令格式规整、易于手工编码和解码实现
- 能覆盖整数程序的基础执行需求
- 支持通过专用指令与异构加速器协同

### 关键参数

- 指令宽度：32 位定长
- 寄存器宽度：32 位
- 地址空间：32 位按字节编址
- 对齐约束：32 位字访问必须 4 字节对齐

## 2. 数据类型与存储

- 基础数据类型：32 位有符号/无符号整数
- 字节序：小端（Little-Endian）
- 立即数字段：
  - `imm16`：16 位立即数（算术/控制流按符号扩展，逻辑按零扩展）
  - `target26`：J 格式 26 位目标字段

## 3. 寄存器与状态

通用寄存器共 16 个（`r0`~`r15`）：

| 寄存器 | 别名 | 说明 |
| --- | --- | --- |
| `r0` | `zero` | 恒为 0，写入无效 |
| `r1` | `ra` | 返回地址别名（可选） |
| `r2` | `sp` | 旧栈指针别名 |
| `r3` | `gp` | 全局指针 |
| `r4-r11` |  | 被调用者保存组 |
| `r12` | `fp` | 帧指针（可选） |
| `r13` | `sp` | 推荐栈指针 |
| `r14` | `lr` | 链接寄存器 |
| `r15` | `pc` | 程序计数器（不可作为普通寄存器直接写） |

### 程序计数器（PC）

- 32 位指令地址
- 仅能由控制流指令修改

### 状态寄存器（SR）

- 仅低 2 位有效：
  - `SR[0]`：`Z`（零标志）
  - `SR[1]`：`N`（负标志）

## 4. 内存模型

- 32 位统一地址空间（代码/数据/MMIO）
- 可选 MMIO 保留区：`0xFFFF0000` ~ `0xFFFFFFFF`
- 基础访存仅定义字读写（`LW`/`SW`）
- 非对齐字访问属于未定义行为

## 5. 指令格式

所有指令均为 32 位定长。

### 5.1 R 格式

`opcode[31:26] rs[25:21] rt[20:16] rd[15:11] funct[5:0]`

### 5.2 I 格式

`opcode[31:26] rs[25:21] rt[20:16] imm16[15:0]`

### 5.3 J 格式

`opcode[31:26] target26[25:0]`

J 目标地址计算：

`PC = (PC & 0xF0000000) | (target26 << 2)`

## 6. 核心 ISA

### 6.1 R 格式算术逻辑

| 指令 | opcode | funct | 语义 |
| --- | --- | --- | --- |
| `ADD rd, rs, rt` | `0x00` | `0x00` | `rd = rs + rt`，更新 `Z/N` |
| `SUB rd, rs, rt` | `0x00` | `0x01` | `rd = rs - rt`，更新 `Z/N` |
| `AND rd, rs, rt` | `0x00` | `0x02` | `rd = rs & rt`，更新 `Z/N` |
| `OR rd, rs, rt` | `0x00` | `0x03` | `rd = rs \| rt`，更新 `Z/N` |
| `XOR rd, rs, rt` | `0x00` | `0x04` | `rd = rs ^ rt`，更新 `Z/N` |
| `SLL rd, rs, rt` | `0x00` | `0x05` | 左移，更新 `Z/N` |
| `SRL rd, rs, rt` | `0x00` | `0x06` | 逻辑右移，更新 `Z/N` |
| `SRA rd, rs, rt` | `0x00` | `0x07` | 算术右移，更新 `Z/N` |

### 6.2 I 格式立即数运算

| 指令 | opcode | 语义 |
| --- | --- | --- |
| `ADDI rt, rs, imm16` | `0x01` | `rt = rs + sext(imm16)`，更新 `Z/N` |
| `ANDI rt, rs, imm16` | `0x02` | `rt = rs & zext(imm16)`，更新 `Z/N` |
| `ORI rt, rs, imm16` | `0x03` | `rt = rs \| zext(imm16)`，更新 `Z/N` |
| `XORI rt, rs, imm16` | `0x04` | `rt = rs ^ zext(imm16)`，更新 `Z/N` |
| `LUI rt, imm16` | `0x05` | `rt = imm16 << 16`，更新 `Z/N` |

### 6.3 访存指令

| 指令 | opcode | 语义 |
| --- | --- | --- |
| `LW rt, imm16(rs)` | `0x06` | 字加载（需对齐） |
| `SW rt, imm16(rs)` | `0x07` | 字存储（需对齐） |

### 6.4 分支与跳转

| 指令 | 格式 | opcode/funct | 语义 |
| --- | --- | --- | --- |
| `BEQ rs, rt, imm16` | I | `0x09` | 相等则 `PC = PC + 4 + (sext(imm16) << 2)` |
| `BNE rs, rt, imm16` | I | `0x0A` | 不等则分支 |
| `BLT rs, rt, imm16` | I | `0x0B` | 有符号小于则分支 |
| `BLE rs, rt, imm16` | I | `0x0C` | 有符号小于等于则分支 |
| `J target26` | J | `0x0D` | 绝对跳转（同 256MB 区域） |
| `JAL target26` | J | `0x0E` | `r14 = PC + 4` 后跳转 |
| `JR rs` | R | `opcode=0x08, funct=0x00` | `PC = rs` |
| `JALR rd, rs` | R | `opcode=0x08, funct=0x01` | `rd = PC + 4`，`PC = rs` |

### 6.5 常见伪指令形式

- `NOP` = `ADDI r0, r0, 0`
- `MOV rd, rs` = `ADD rd, rs, r0`

## 7. 异构扩展 v2：Host/Device 命令流

LoongRisc v2 将异构系统拆为两个执行域：

- **Host 域**：LoongRisc CPU 与 Host DRAM。CPU 只负责构造命令缓冲、提交任务、查询与等待。
- **Device 域**：Command Processor、DMA、共享 SRAM、Matrix Engine 与 Vector Engine。设备按命令流执行数据搬运和计算。

Host 不能用普通 `LW/SW` 直接访问 Device SRAM；Host DRAM 与 SRAM 之间的数据必须由 DMA 命令搬运。MMIO 仍保留为平台级控制方式，Host 控制指令可由实现等价降级为 MMIO 序列。

### 7.1 参考执行配置

- 单设备、单命令队列。
- 每次提交包含 `1`~`65535` 条设备命令。
- 同一提交内严格按命令顺序执行；v2.0 不支持乱序、依赖图或多队列。
- Host 提交为非阻塞；设备返回 32 位 `submission_id`。
- Device SRAM 为按字节编址的独立地址空间；容量由 `ACC_CAP` 查询，参考实现为 `64 KiB`。
- 所有命令包、描述符和 DMA 传输必须至少 4 字节对齐。

### 7.2 Host 控制 ISA

Host 控制指令统一使用 R 格式 `opcode=0x10`，由 `funct` 区分。

| 指令 | funct | 操作数 | 语义 |
| --- | --- | --- | --- |
| `ACC_SUBMIT rd, rs, rt` | `0x00` | `rs=命令缓冲 Host 地址`，`rt=命令数` | 异步提交；成功时 `rd=submission_id` |
| `ACC_WAIT rs` | `0x01` | `rs=submission_id` | 阻塞直到提交完成或失败 |
| `ACC_POLL rd, rs` | `0x02` | `rs=submission_id` | 非阻塞读取提交状态到 `rd` |
| `ACC_BARRIER` | `0x03` | 无 | 等待当前设备上所有已提交任务结束 |
| `ACC_CAP rd, rs` | `0x04` | `rs=capability 索引` | 将能力值写入 `rd` |

约束：

- `ACC_SUBMIT` 的命令缓冲地址必须 16 字节对齐；命令缓冲在任务完成前不得修改或释放。
- `ACC_SUBMIT` 失败时将 `rd` 写为 `0`；合法 `submission_id` 从 `1` 开始。
- `ACC_WAIT` 遇到未知 ID 或任务错误时，设备错误状态可通过 `ACC_POLL` 或 MMIO 错误寄存器获取。
- `ACC_BARRIER` 只同步当前设备；v2.0 不定义多设备掩码。

`ACC_POLL` 返回状态字：

| 位 | 含义 |
| --- | --- |
| `[1:0]` | `0=INVALID`，`1=QUEUED/RUNNING`，`2=DONE`，`3=ERROR` |
| `[15:8]` | 错误码；非 ERROR 时为 0 |
| `[31:16]` | 实现定义的完成命令数或诊断信息 |

`ACC_CAP` 的基础索引：

| 索引 | 返回值 |
| --- | --- |
| `0` | 异构扩展版本，v2.0 返回 `0x00020000` |
| `1` | Device SRAM 字节数 |
| `2` | 单次提交最大命令数 |
| `3` | 支持的数据类型位图 |
| `4` | 支持的设备命令位图索引入口（实现可扩展） |

### 7.3 设备命令包

设备命令不是 CPU 指令，不占用 CPU opcode。每条命令固定为 **32 字节（8 字）**，存放于 Host DRAM，Command Processor 按序取指。

| 偏移 | 字段 | 说明 |
| --- | --- | --- |
| `0` | `header` | `[7:0] opcode`、`[15:8] version`、`[23:16] flags`、`[31:24] sizeWords` |
| `4` | `userTag` | 由 Runtime 填写，错误报告时原样返回 |
| `8` | `descriptorAddr` | 操作描述符的 Host 地址；无描述符时为 0 |
| `12` | `descriptorWords` | 描述符长度（32 位字数） |
| `16`~`28` | `reserved[4]` | v2.0 必须置 0 |

通用规则：

- `version=1`，`sizeWords=8`。
- 描述符位于 Host DRAM，至少 4 字节对齐，在提交完成前保持有效且不可修改。
- 未知 `opcode/version`、长度不匹配或保留位非零均产生 `BAD_COMMAND`。
- 新字段只能通过新版本或增大描述符扩展，不能改变已有字段语义。

### 7.4 Device Command ISA

| 命令 | opcode | 模块 | 说明 |
| --- | --- | --- | --- |
| `NOP` | `0x00` | CP | 不执行操作 |
| `DMA_H2D` | `0x01` | DMA | Host DRAM → Device SRAM |
| `DMA_D2H` | `0x02` | DMA | Device SRAM → Host DRAM |
| `DMA_FILL` | `0x03` | DMA | 用 32 位模式填充 SRAM |
| `M_BMM` | `0x10` | Matrix | 批量矩阵乘 |
| `V_ADD` | `0x20` | Vector | 逐元素加法 |
| `V_MUL` | `0x21` | Vector | 逐元素乘法 |
| `V_MAX` | `0x22` | Vector | 逐元素最大值 |
| `V_RELU` | `0x23` | Vector | 逐元素 `max(x, 0)` |
| `V_REQUANT` | `0x24` | Vector | INT32 → INT8 逐张量重量化 |

第一版所有设备命令均为“完成后才取下一条”的阻塞型设备命令；异步性仅存在于 Host 与整个提交之间。

### 7.5 DMA 描述符

DMA 描述符为 6 字（24 字节）：

| 字 | 字段 | 说明 |
| --- | --- | --- |
| `0` | `hostAddr` | Host DRAM 地址；`DMA_FILL` 时忽略 |
| `1` | `sramAddr` | Device SRAM 字节地址 |
| `2` | `byteCount` | 传输字节数，必须非 0 且为 4 的倍数 |
| `3` | `fillValue` | `DMA_FILL` 使用的 32 位模式；其它命令忽略 |
| `4`~`5` | `reserved` | 必须为 0 |

源、目标范围必须有效。DMA v2.0 按 4 字节粒度工作，不支持散列表、二维 DMA 或非对齐传输。

### 7.6 Matrix Engine：`M_BMM`

`M_BMM` 支持：

- 输入：`A/B` 均为 INT8。
- 累加：INT32。
- 输出：INT32，或通过逐张量 requant 输出 INT8。
- 布局：仅支持 row-major；`A=[batch,M,K]`，`B=[batch,K,N]`，`C=[batch,M,N]`。
- `batch/M/N/K` 均须大于 0；v2.0 每一维最大值为 255。

描述符为 16 字（64 字节）：

| 字 | 字段 | 说明 |
| --- | --- | --- |
| `0`~`2` | `aAddr/bAddr/cAddr` | 三个 Device SRAM 地址 |
| `3`~`6` | `batch/m/n/k` | 维度 |
| `7`~`9` | `aBatchStride/bBatchStride/cBatchStride` | 相邻 batch 起始地址的字节间隔 |
| `10` | `outputType` | `0=INT32`，`1=INT8_REQUANT` |
| `11` | `aZeroPoint` | 有符号 INT8，存于低 8 位 |
| `12` | `bZeroPoint` | 有符号 INT8，存于低 8 位 |
| `13` | `outZeroPoint` | 有符号 INT8，存于低 8 位 |
| `14` | `multiplier` | 有符号 32 位逐张量乘数 |
| `15` | `rightShift` | `0`~`31` |

计算定义：

`acc = Σ((A - aZeroPoint) * (B - bZeroPoint))`

- INT32 输出时直接写 `acc`；软件必须保证累加不溢出有符号 32 位范围。
- INT8 输出时：`q = clamp_int8(round((acc * multiplier) / 2^rightShift) + outZeroPoint)`，乘法使用有符号 64 位中间值。
- `A/B/C` 区域不得重叠；越界、非法维度或非法类型产生错误。

### 7.7 Vector Engine

Vector 描述符为 8 字（32 字节）：

| 字 | 字段 | 说明 |
| --- | --- | --- |
| `0`~`2` | `src0Addr/src1Addr/dstAddr` | Device SRAM 地址；一元操作忽略 `src1Addr` |
| `3` | `length` | 元素数，必须大于 0 |
| `4` | `dataType` | `0=INT8`，`1=INT32` |
| `5` | `multiplier` | `V_REQUANT` 使用 |
| `6` | `rightShift` | `V_REQUANT` 使用，范围 `0`~`31` |
| `7` | `outZeroPoint` | `V_REQUANT` 使用，有符号 INT8 |

语义：

- `V_ADD/V_MUL/V_MAX`：输入输出类型相同、长度相同。INT8 结果饱和到 `[-128,127]`；INT32 软件必须避免溢出。
- `V_RELU`：计算 `max(src0,0)`；允许 `dstAddr==src0Addr` 原地执行。
- `V_REQUANT`：输入必须为 INT32、输出为 INT8，公式与 `M_BMM` 的 requant 相同。
- 除 `V_RELU` 原地模式外，源和目标区域不得重叠。

### 7.8 SRAM 与顺序语义

- Device SRAM 地址从 `0` 开始，越界访问产生 `SRAM_OOB`。
- DMA、Matrix、Vector Engine 共用同一 SRAM；命令严格顺序完成，因此后续命令能看到前序命令的全部 SRAM 写入。
- 基础要求为 4 字节对齐；实现可通过 capability 声明更高性能的推荐对齐（参考值 16 字节），但不得拒绝合法的 4 字节对齐操作。
- v2.0 不定义 cache、bank 冲突或周期精确行为。

### 7.9 Host/Device 内存一致性

- `ACC_SUBMIT` 具有 **release** 语义：执行前的 Host 写入（命令包、描述符及 DMA 输入）在设备取命令前可见。
- `ACC_WAIT` 与成功返回 DONE 的 `ACC_POLL` 具有 **acquire** 语义：完成的 `DMA_D2H` 写入对后续 Host 读取可见。
- `ACC_BARRIER` 对所有先前提交提供 acquire 语义。
- 参考仿真器无 cache，按上述强序直接实现。
- 真实硬件若不具备硬件 cache 一致性，平台必须在上述边界隐含 cache 维护，或由 Runtime 使用 non-cacheable/coherent 内存；不得把该责任静默留给普通应用。

### 7.10 错误码

| 值 | 名称 | 说明 |
| --- | --- | --- |
| `0` | `NONE` | 无错误 |
| `1` | `BAD_COMMAND` | opcode、版本、长度或保留位非法 |
| `2` | `BAD_DESCRIPTOR` | 描述符地址、长度或字段非法 |
| `3` | `HOST_OOB` | Host 内存访问越界 |
| `4` | `SRAM_OOB` | SRAM 访问越界 |
| `5` | `MISALIGNED` | 地址或长度未满足对齐要求 |
| `6` | `UNSUPPORTED` | 数据类型或能力不支持 |
| `7` | `ARITHMETIC` | 软件未满足数值范围约束 |
| `255` | `INTERNAL` | 实现内部错误 |

发生错误时，当前提交停止，后续命令不再执行；已完成命令的写入不回滚。

## 8. 一致性与版本约束

- 本文档为 Host 指令、Device Command、描述符和内存可见性的规范来源。
- `docs/isa/encoding-table.md` 是编码速查表；若有歧义，以本文档为准。
- 编译器、Runtime、仿真器和硬件必须声明支持的异构扩展版本。
- v2.0 与旧 `ACC_CFG/ACC_START/ACC_CFG2/ACC_LAUNCH` 模型不兼容；旧模型从规范中移除。
