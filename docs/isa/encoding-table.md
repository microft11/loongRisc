# LoongRisc Core 指令编码总表

## LR32I 1.1

### R 格式

| 指令 | opcode | funct |
| --- | --- | --- |
| ADD | `0x00` | `0x00` |
| SUB | `0x00` | `0x01` |
| AND | `0x00` | `0x02` |
| OR | `0x00` | `0x03` |
| XOR | `0x00` | `0x04` |
| SLL | `0x00` | `0x05` |
| SRL | `0x00` | `0x06` |
| SRA | `0x00` | `0x07` |
| SLT | `0x00` | `0x08` |
| SLTU | `0x00` | `0x09` |
| JR | `0x08` | `0x00` |
| JALR | `0x08` | `0x01` |
| FENCE | `0x0F` | `0x00` |
| ECALL | `0x0F` | `0x01` |
| EBREAK | `0x0F` | `0x02` |
| HALT | `0x0F` | `0x03` |

### I 格式

| 指令 | opcode | 立即数规则 |
| --- | --- | --- |
| ADDI | `0x01` | 符号扩展 |
| ANDI | `0x02` | 零扩展 |
| ORI | `0x03` | 零扩展 |
| XORI | `0x04` | 零扩展 |
| LUI | `0x05` | 左移 16 位 |
| LW | `0x06` | 地址偏移符号扩展 |
| SW | `0x07` | 地址偏移符号扩展 |
| BEQ | `0x09` | PC 相对 |
| BNE | `0x0A` | PC 相对 |
| BLT | `0x0B` | signed |
| BLE | `0x0C` | signed |
| LB | `0x21` | 符号扩展结果 |
| LBU | `0x22` | 零扩展结果 |
| LH | `0x23` | 符号扩展结果 |
| LHU | `0x24` | 零扩展结果 |
| SB | `0x25` | 写低 8 位 |
| SH | `0x26` | 写低 16 位 |
| SLTI | `0x27` | signed |
| SLTIU | `0x28` | unsigned |
| SLLI | `0x29` | `imm16[4:0]` |
| SRLI | `0x2A` | `imm16[4:0]` |
| SRAI | `0x2B` | `imm16[4:0]` |
| BLTU | `0x2C` | unsigned |
| BLEU | `0x2D` | unsigned |
| AUIPC | `0x2E` | 高 16 位 PC 相对 |

### J 格式

| 指令 | opcode |
| --- | --- |
| J | `0x0D` |
| JAL | `0x0E` |

## LR32MUL / LR32DIV（opcode `0x20`）

| 扩展 | 指令 | funct |
| --- | --- | --- |
| LR32MUL | MUL | `0x00` |
| LR32MUL | MULH | `0x01` |
| LR32MUL | MULHU | `0x02` |
| LR32MUL | MULHSU | `0x03` |
| LR32DIV | DIV | `0x04` |
| LR32DIV | DIVU | `0x05` |
| LR32DIV | REM | `0x06` |
| LR32DIV | REMU | `0x07` |

## opcode 空间

| 范围 | 用途 |
| --- | --- |
| `0x00`~`0x0F` | 原始 LR32I 核心编码 |
| `0x10`~`0x1F` | 保留给未来异构/自定义扩展 |
| `0x20` | LR32MUL / LR32DIV |
| `0x21`~`0x2E` | LR32I 1.1 扩展编码 |
| `0x2F`~`0x3E` | 保留 |
| `0x3F` | 保留给未来 SYSTEM 扩展 |

## 解码规则

- `opcode=0x00`、`0x08`、`0x0F`、`0x20` 继续按 `funct` 二级解码。
- R 格式 `reserved[10:6]` 必须为 0。
- System 指令的 `rs/rt/rd/reserved` 必须全部为 0。
- 未定义 opcode/funct 或保留字段非零产生 `ILLEGAL_INSTRUCTION`。
