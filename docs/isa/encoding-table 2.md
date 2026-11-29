# LoongRisc 指令编码总表

该表用于汇编器/反汇编器和仿真器解码模块的统一参考。

| 指令 | 格式 | opcode | funct | 说明 |
| --- | --- | --- | --- | --- |
| ADD | R | `0x00` | `0x00` |  |
| SUB | R | `0x00` | `0x01` |  |
| AND | R | `0x00` | `0x02` |  |
| OR | R | `0x00` | `0x03` |  |
| XOR | R | `0x00` | `0x04` |  |
| SLL | R | `0x00` | `0x05` |  |
| SRL | R | `0x00` | `0x06` |  |
| SRA | R | `0x00` | `0x07` |  |
| JR | R | `0x08` | `0x00` | 跳转控制 |
| JALR | R | `0x08` | `0x01` | 跳转控制 |
| ADDI | I | `0x01` | `-` |  |
| ANDI | I | `0x02` | `-` | 立即数零扩展 |
| ORI | I | `0x03` | `-` | 立即数零扩展 |
| XORI | I | `0x04` | `-` | 立即数零扩展 |
| LUI | I | `0x05` | `-` |  |
| LW | I | `0x06` | `-` | 字对齐访存 |
| SW | I | `0x07` | `-` | 字对齐访存 |
| BEQ | I | `0x09` | `-` |  |
| BNE | I | `0x0A` | `-` |  |
| BLT | I | `0x0B` | `-` | 有符号比较 |
| BLE | I | `0x0C` | `-` | 有符号比较 |
| J | J | `0x0D` | `-` |  |
| JAL | J | `0x0E` | `-` | 链接到 `r14` |
| ACC_SUBMIT | R | `0x10` | `0x00` | 提交设备命令流 |
| ACC_WAIT | R | `0x10` | `0x01` | 等待指定 submission |
| ACC_POLL | R | `0x10` | `0x02` | 查询 submission 状态 |
| ACC_BARRIER | R | `0x10` | `0x03` | 等待设备全部任务 |
| ACC_CAP | R | `0x10` | `0x04` | 查询设备能力 |

## 解码优先级说明

- `opcode = 0x00`：按 `funct` 区分 R 格式 ALU 指令
- `opcode = 0x08`：按 `funct` 区分 `JR`/`JALR`
- `opcode = 0x10`：按 `funct` 区分 Host 异构控制指令
- 其余 opcode：仅由 opcode 唯一确定

## Device Command opcode

Device Command 是 Command Processor 读取的 32 字节命令包，不是 CPU 指令。

| 命令 | opcode | 模块 |
| --- | --- | --- |
| NOP | `0x00` | Command Processor |
| DMA_H2D | `0x01` | DMA |
| DMA_D2H | `0x02` | DMA |
| DMA_FILL | `0x03` | DMA |
| M_BMM | `0x10` | Matrix Engine |
| V_ADD | `0x20` | Vector Engine |
| V_MUL | `0x21` | Vector Engine |
| V_MAX | `0x22` | Vector Engine |
| V_RELU | `0x23` | Vector Engine |
| V_REQUANT | `0x24` | Vector Engine |
