# Device Scalar Core 规范

## 1. 定位

Scalar Core 是 Device 内的小型可编程控制核，负责：

- 执行 Device kernel 中的标量计算和控制流。
- 在 Device SRAM 中构造 Matrix/Vector descriptor。
- 通过 Device 本地 MMIO 启动 Matrix/Vector Engine。
- 轮询 Engine 状态并处理错误。

它不负责：

- 直接访问 Host DRAM。
- 执行 DMA。
- 执行 Matrix/Vector 数据面计算。
- 与 Host Core 并行配置同一个 Engine。

Host Core 仍是系统管理者：上传 kernel/输入、启动 Scalar Core、等待完成、下载结果。

## 2. LR32S 1.0 ISA

LR32S 复用 LR32I 1.1 的编码和语义，但只允许 `r0`~`r15`；编码中的 `r16`~`r31` 为非法寄存器。

寄存器 ABI：

| 寄存器 | 用途 |
| --- | --- |
| `r0` | 常量 0 |
| `r1`~`r4` | 参数/返回值 |
| `r5`~`r7` | 临时 |
| `r8`~`r11` | 被调用者保存 |
| `r12` | 帧指针 |
| `r13` | 栈指针 |
| `r14` | 链接寄存器 |
| `r15` | 全局指针 |

必选指令：

- ALU：`ADD/SUB/AND/OR/XOR/SLL/SRL/SRA/SLT/SLTU/MUL`
- 立即数：`ADDI/ANDI/ORI/XORI/LUI/SLTI/SLTIU/SLLI/SRLI/SRAI/AUIPC`
- 访存：`LB/LBU/LH/LHU/LW/SB/SH/SW`
- 分支：`BEQ/BNE/BLT/BLE/BLTU/BLEU`
- 跳转：`J/JAL/JR/JALR`
- System：`FENCE/EBREAK/HALT`

不实现 `ECALL`、LR32DIV、特权级、中断或异常向量。

Fault 语义复用 Host Core：记录 `faultPc/faultCause/faultAddress` 并停止。`faultCause` 使用 LR32I 的原因码（非法指令、未对齐、访问错误、`ECALL`、`EBREAK`）。Fault 会反映到 Scalar Core 的 Host 可见 `STATUS/ERROR`，并通过 `FAULT_PC/FAULT_CAUSE/FAULT_ADDR` 暴露诊断信息。

## 3. Scalar Core 地址空间

| 地址范围 | 目标 |
| --- | --- |
| `0x00000000`~`SRAM_BYTES-1` | Device SRAM（代码、栈、数据、descriptor） |
| `0xFFFF2000`~`0xFFFF20FF` | Matrix 本地 MMIO |
| `0xFFFF3000`~`0xFFFF30FF` | Vector 本地 MMIO |
| 其它 | Access Fault |

Scalar Core 不能访问 Global、DMA 和自身 Host 控制 MMIO。

## 4. Host 控制寄存器

Host 可见基地址 `0xFFFF4000`：

| 偏移 | 名称 | 说明 |
| --- | --- | --- |
| `0x00` | `ENTRY_PC` | SRAM 中的 kernel 入口，4 字节对齐 |
| `0x04` | `STACK_TOP` | 初始 `r13`，4 字节对齐 |
| `0x08`~`0x14` | `ARG0`~`ARG3` | 初始 `r1`~`r4` |
| `0x18` | `CODE_BASE` | 可执行 SRAM 区起点 |
| `0x1C` | `CODE_BYTES` | 可执行区长度，4 字节倍数 |
| `0x20` | `EXIT_CODE` | HALT 时保存 `r1` |
| `0x24` | `FAULT_PC` | 最近一次 fault 的 PC |
| `0x28` | `FAULT_CAUSE` | 最近一次 fault 的 `faultCause`，无 fault 时为 0 |
| `0x2C` | `FAULT_ADDR` | 最近一次 fault 的相关地址 |
| `0xF0` | `CONTROL` | START/CLEAR |
| `0xF4` | `STATUS` | IDLE/BUSY/DONE/ERROR |
| `0xF8` | `ERROR` | Scalar fault/配置错误 |

START 前检查：

- ENTRY_PC 位于 `[CODE_BASE, CODE_BASE+CODE_BYTES)`。
- 代码区和 STACK_TOP 都在 SRAM 内。
- ENTRY_PC、CODE_BASE、CODE_BYTES、STACK_TOP 均满足 4 字节对齐。

## 5. 启动与完成

Host 启动流程：

1. DMA H2D 上传 kernel 到代码区。
2. DMA H2D 上传输入和可选常量。
3. 配置 ENTRY_PC、STACK_TOP、ARG、CODE 区。
4. 写 Scalar `CONTROL.START`。
5. 轮询 Scalar `STATUS`。
6. DONE 后按需 DMA D2H 下载结果。

START 时：

- `PC=ENTRY_PC`
- `r1~r4=ARG0~ARG3`
- `r13=STACK_TOP`
- 其它可写寄存器清 0
- Scalar Core 进入 RUNNING/BUSY

执行 `HALT` 时：

- `EXIT_CODE=r1`
- 状态变为 DONE

发生 fault 时：

- 状态变为 ERROR
- `ERROR` 保存 Scalar 错误码：非法或不支持的指令为 `UNSUPPORTED`，未对齐为 `MISALIGNED`，`EBREAK` 为 `BREAKPOINT`，访问不允许的地址为 `ACCESS_FAULT`
- `FAULT_PC/FAULT_CAUSE/FAULT_ADDR` 记录 `faultPc/faultCause/faultAddress`
- Global `LAST_ERROR` 记录 `ERROR | (4 << 8)`

## 6. Device 所有权

Scalar Core BUSY 期间：

- Matrix/Vector 的控制权属于 Scalar Core。
- Host 对 Matrix/Vector 配置寄存器的写入被忽略，不改变已有配置；Host 对 M/V 写 `CONTROL.START` 返回 `OWNERSHIP` 并进入 ERROR。
- Host 不得启动 DMA，避免 DMA 与 kernel 争用 SRAM。
- Host 只允许读取状态和执行全局 RESET。

Scalar Core DONE/ERROR 后，所有权回到 Host。

## 7. SRAM 争用

代码、栈、数据和 descriptor 共享单端口 SRAM。

优先级：

1. 正在 BUSY 的 Matrix/Vector Engine
2. Scalar Core 数据访问
3. Scalar Core 取指

Scalar Core 启动 M/V 后，其 SRAM 访问和取指暂停，直到 Engine 完成。它随后恢复并读取 STATUS。因此第一版不需要双端口 SRAM 或并行执行。

## 8. 明确不做

- Scalar Core 直接访问 Host DRAM/DMA
- 多线程、多 Scalar Core
- 中断和抢占
- Cache、MMU、保护域
- 与 M/V 并行执行
- 动态代码加载和自修改代码保证
