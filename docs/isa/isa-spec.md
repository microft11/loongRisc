# LoongRisc Core ISA 规范

## 1. 版本与目标

Core ISA 分为：

- **LR32I 1.1**：必选基础整数指令集。
- **LR32MUL 1.0**：可选乘法扩展。
- **LR32DIV 1.0**：可选除法/余数扩展。
- **LR32S 1.0**：Device Scalar Core 使用的 LR32I 子集，见独立 Scalar 规范。
- **LR-ACC-MMIO 1.0**：基于基础访存指令的异构平台规范，不增加 Core opcode。

目标：

- 支持 freestanding C 和异构 Runtime。
- 32 位定长指令、规则编码、容易实现仿真器与简单流水线。
- 不引入条件码、复杂异常向量、原子、浮点或压缩指令。

## 2. 架构状态

### 2.1 通用寄存器

32 个 32 位 GPR：`r0`~`r31`。

- `r0` 恒为 0，写入无效。
- `r1`~`r31` 可普通读写。
- PC 是独立 32 位架构状态，不占用 GPR。
- 不再定义 Z/N 状态标志；比较由 `SLT/SLTU` 或分支直接完成。

推荐 ABI：

| 寄存器 | 别名 | 用途 | 保存者 |
| --- | --- | --- | --- |
| `r0` | `zero` | 常量 0 | - |
| `r1`~`r4` | `a0`~`a3` | 参数；`a0` 为返回值 | 调用者 |
| `r5`~`r7` | `t0`~`t2` | 临时 | 调用者 |
| `r8`~`r15` | `s0`~`s7` | 保存寄存器 | 被调用者 |
| `r16`~`r23` | `t3`~`t10` | 临时 | 调用者 |
| `r24`~`r27` | `s8`~`s11` | 保存寄存器 | 被调用者 |
| `r28` | `fp` | 帧指针/保存寄存器 | 被调用者 |
| `r29` | `gp` | 全局指针 | 固定 |
| `r30` | `sp` | 栈指针 | 固定 |
| `r31` | `lr` | 链接寄存器 | 调用者 |

### 2.2 PC

- 指向当前指令地址。
- 正常顺序执行后 `PC += 4`。
- 无 delay slot。
- 指令地址必须 4 字节对齐。

### 2.3 执行状态

Core 处于以下状态之一：

- `RUNNING`：正常取指执行。
- `HALTED`：执行 `HALT` 或调试停止。
- `FAULT`：发生同步错误，停止取指并记录诊断信息。

诊断状态：

- `faultPc`：产生 fault 的指令 PC。
- `faultCause`：原因码。
- `faultAddress`：相关地址；无地址时为 0。

第一版没有异常向量、特权级和自动保存现场。诊断状态由仿真器 API 或硬件调试端口读取。

## 3. 数据与内存

- 寄存器与地址宽度：32 位。
- 地址空间：32 位按字节编址。
- 字节序：小端。
- 整数算术默认模 `2^32` 回绕。

对齐：

| 访问 | 对齐 |
| --- | --- |
| Byte | 无额外要求 |
| Halfword | 2 字节 |
| Word | 4 字节 |
| Instruction | 4 字节 |

未对齐、越界或总线拒绝进入 `FAULT`，不再定义为未定义行为。

## 4. 指令格式

### 4.1 R 格式

```text
31        26 25        21 20        16 15        11 10       6 5         0
+-----------+------------+------------+------------+-----------+-----------+
| opcode(6) | rs(5)      | rt(5)      | rd(5)      | reserved  | funct(6)  |
+-----------+------------+------------+------------+-----------+-----------+
```

`reserved[10:6]` 必须为 0。

### 4.2 I 格式

```text
31        26 25        21 20        16 15                              0
+-----------+------------+------------+---------------------------------+
| opcode(6) | rs(5)      | rt(5)      | imm16                           |
+-----------+------------+------------+---------------------------------+
```

### 4.3 J 格式

```text
31        26 25                                                    0
+-----------+-------------------------------------------------------+
| opcode(6) | target26                                              |
+-----------+-------------------------------------------------------+
```

## 5. LR32I 1.1

### 5.1 寄存器算术与逻辑

`opcode=0x00`，按 `funct` 解码。

| 指令 | funct | 语义 |
| --- | --- | --- |
| `ADD rd, rs, rt` | `0x00` | `rd = rs + rt` |
| `SUB rd, rs, rt` | `0x01` | `rd = rs - rt` |
| `AND rd, rs, rt` | `0x02` | `rd = rs & rt` |
| `OR rd, rs, rt` | `0x03` | `rd = rs \| rt` |
| `XOR rd, rs, rt` | `0x04` | `rd = rs ^ rt` |
| `SLL rd, rs, rt` | `0x05` | `rd = rs << (rt & 0x1F)` |
| `SRL rd, rs, rt` | `0x06` | 逻辑右移 |
| `SRA rd, rs, rt` | `0x07` | 算术右移 |
| `SLT rd, rs, rt` | `0x08` | 有符号小于则 1，否则 0 |
| `SLTU rd, rs, rt` | `0x09` | 无符号小于则 1，否则 0 |

所有写 `r0` 的结果丢弃。ADD/SUB 不产生 overflow fault。

### 5.2 立即数运算

| 指令 | opcode | 立即数 | 语义 |
| --- | --- | --- | --- |
| `ADDI rt, rs, imm16` | `0x01` | 符号扩展 | `rt = rs + sext(imm16)` |
| `ANDI rt, rs, imm16` | `0x02` | 零扩展 | 按位与 |
| `ORI rt, rs, imm16` | `0x03` | 零扩展 | 按位或 |
| `XORI rt, rs, imm16` | `0x04` | 零扩展 | 按位异或 |
| `LUI rt, imm16` | `0x05` | 原值 | `rt = imm16 << 16`，`rs` 必须为 0 |
| `SLTI rt, rs, imm16` | `0x27` | 符号扩展 | 有符号比较 |
| `SLTIU rt, rs, imm16` | `0x28` | 符号扩展后按无符号比较 | 结果 0/1 |
| `SLLI rt, rs, shamt` | `0x29` | `imm16[4:0]` | 左移 |
| `SRLI rt, rs, shamt` | `0x2A` | `imm16[4:0]` | 逻辑右移 |
| `SRAI rt, rs, shamt` | `0x2B` | `imm16[4:0]` | 算术右移 |
| `AUIPC rt, imm16` | `0x2E` | 原值 | `rt = PC + (imm16 << 16)` |

移位立即数的 `imm16[15:5]` 必须为 0，否则为非法指令。

### 5.3 访存

有效地址统一为：

`addr = rs + sext(imm16)`（模 `2^32`）。

| 指令 | opcode | 语义 |
| --- | --- | --- |
| `LW rt, imm16(rs)` | `0x06` | 加载 32 位 |
| `SW rt, imm16(rs)` | `0x07` | 存储 32 位 |
| `LB rt, imm16(rs)` | `0x21` | 加载 8 位并符号扩展 |
| `LBU rt, imm16(rs)` | `0x22` | 加载 8 位并零扩展 |
| `LH rt, imm16(rs)` | `0x23` | 加载 16 位并符号扩展 |
| `LHU rt, imm16(rs)` | `0x24` | 加载 16 位并零扩展 |
| `SB rt, imm16(rs)` | `0x25` | 存储 `rt[7:0]` |
| `SH rt, imm16(rs)` | `0x26` | 存储 `rt[15:0]` |

失败的 Store 不得产生部分写入。

### 5.4 条件分支

目标：

`target = PC + 4 + (sext(imm16) << 2)`。

| 指令 | opcode | 条件 |
| --- | --- | --- |
| `BEQ rs, rt, imm16` | `0x09` | `rs == rt` |
| `BNE rs, rt, imm16` | `0x0A` | `rs != rt` |
| `BLT rs, rt, imm16` | `0x0B` | signed `rs < rt` |
| `BLE rs, rt, imm16` | `0x0C` | signed `rs <= rt` |
| `BLTU rs, rt, imm16` | `0x2C` | unsigned `rs < rt` |
| `BLEU rs, rt, imm16` | `0x2D` | unsigned `rs <= rt` |

`BGT/BGE/BGTU/BGEU` 为交换操作数得到的伪指令。

### 5.5 跳转

| 指令 | 编码 | 语义 |
| --- | --- | --- |
| `J target26` | J，`opcode=0x0D` | `PC = (PC & 0xF0000000) \| (target26 << 2)` |
| `JAL target26` | J，`opcode=0x0E` | `r31 = PC + 4` 后跳转 |
| `JR rs` | R，`opcode=0x08, funct=0x00` | `PC = rs` |
| `JALR rd, rs` | R，`opcode=0x08, funct=0x01` | `rd = PC+4; PC=rs` |

跳转到非 4 字节对齐地址产生 `INSTRUCTION_MISALIGNED`。

### 5.6 System 指令

`opcode=0x0F`，R 格式，`rs/rt/rd/reserved` 必须为 0。

| 指令 | funct | 语义 |
| --- | --- | --- |
| `FENCE` | `0x00` | 先前内存/MMIO 操作完成后，后续操作才可开始 |
| `ECALL` | `0x01` | 进入 `FAULT(ENV_CALL)` |
| `EBREAK` | `0x02` | 进入 `FAULT(BREAKPOINT)`，调试器可拦截 |
| `HALT` | `0x03` | 进入 `HALTED` |

无 cache、顺序总线实现中 `FENCE` 可执行为空操作，但不得删除其架构排序语义。

## 6. 可选乘除扩展

`opcode=0x20`，R 格式。

### 6.1 LR32MUL 1.0

| 指令 | funct | 语义 |
| --- | --- | --- |
| `MUL rd, rs, rt` | `0x00` | 乘积低 32 位 |
| `MULH rd, rs, rt` | `0x01` | signed×signed 高 32 位 |
| `MULHU rd, rs, rt` | `0x02` | unsigned×unsigned 高 32 位 |
| `MULHSU rd, rs, rt` | `0x03` | signed×unsigned 高 32 位 |

### 6.2 LR32DIV 1.0

| 指令 | funct | 语义 |
| --- | --- | --- |
| `DIV rd, rs, rt` | `0x04` | 有符号除法 |
| `DIVU rd, rs, rt` | `0x05` | 无符号除法 |
| `REM rd, rs, rt` | `0x06` | 有符号余数 |
| `REMU rd, rs, rt` | `0x07` | 无符号余数 |

边界语义：

- 除数为 0：DIV/DIVU 返回 `0xFFFFFFFF`；REM/REMU 返回被除数。
- `INT32_MIN / -1`：DIV 返回 `INT32_MIN`，REM 返回 0。
- 不产生算术 fault。

实现分别声明是否支持 LR32MUL/LR32DIV。编译器在扩展未启用时调用软件 helper。首版硬件建议实现完整 LR32MUL；LR32DIV 可延后。

## 7. Fault 模型

| cause | 名称 |
| --- | --- |
| `1` | `ILLEGAL_INSTRUCTION` |
| `2` | `INSTRUCTION_MISALIGNED` |
| `3` | `INSTRUCTION_ACCESS_FAULT` |
| `4` | `LOAD_MISALIGNED` |
| `5` | `LOAD_ACCESS_FAULT` |
| `6` | `STORE_MISALIGNED` |
| `7` | `STORE_ACCESS_FAULT` |
| `8` | `ENV_CALL` |
| `9` | `BREAKPOINT` |
| `10` | `BUS_FAULT` |

进入 FAULT 后：

- 当前指令不提交寄存器或内存副作用。
- PC 保持为 `faultPc`。
- Core 停止取指，直到外部 reset。

## 8. 伪指令

| 伪指令 | 展开 |
| --- | --- |
| `NOP` | `ADDI r0, r0, 0` |
| `MOV rd, rs` | `ADD rd, rs, r0` |
| `LI rt, imm16` | `ADDI rt, r0, imm16` |
| `NEG rd, rs` | `SUB rd, r0, rs` |
| `RET` | `JR r31` |
| `CALL target` | `JAL target` |

完整 32 位常量使用 `LUI + ORI/ADDI`。

## 9. LR-ACC-MMIO 1.0

异构平台不增加 Core 指令。Compiler builtin 降级为：

- `LUI/ORI` 构造 MMIO 地址。
- `SW` 配置 DMA/Matrix/Vector 寄存器并 trigger。
- `LW + BEQ/BNE` 轮询状态。
- `FENCE` 在未来 cache/弱序平台提供顺序保证。

MMIO 状态机见 `docs/device/mmio-status-spec.md`。SRAM 能力见 `docs/memory/device-sram-spec.md`。DMA、Vector、Matrix 的寄存器和数值语义分别见 `docs/device/` 下的三份 Engine 规范。

Device Scalar Core 的 LR32S 子集、启动状态和地址空间见 `docs/device/scalar-core-spec.md`。M/V 配置强制使用 `docs/device/descriptor-spec.md`。

## 10. 暂不包含

- 浮点与向量寄存器
- 原子指令
- 压缩指令
- 特权级、页表和虚拟内存
- 中断与异常向量
- cache 管理指令

这些功能必须通过新 profile/extension 增加，不得改变 LR32I 1.1 已定义编码。
