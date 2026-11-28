# Vector Engine 规范

## 1. 能力范围

Vector Engine 只对 Device SRAM 中已经就位的数据做逐元素运算。它不访问 Host DRAM，也不负责搬运。

| 操作码 | 名称 | 输入 | 输出 | v1 |
| --- | --- | --- | --- | --- |
| 0 | `ADD` | 两个向量 | 同类型 | 支持 |
| 1 | `MUL` | 两个向量 | 同类型 | 支持 |
| 2 | `MAX` | 两个向量 | 同类型 | 支持 |
| 3 | `RELU` | 一个向量 | 同类型 | 支持 |
| 4 | `REQUANT` | INT32 | INT8 | 支持 |

数据类型：

| 值 | 类型 | 元素宽度 |
| --- | --- | --- |
| 0 | INT8 | 1 字节 |
| 1 | INT32 | 4 字节 |

限制：

- `length` 范围是 `1 ~ 65535`。
- 一元操作是 `RELU` 和 `REQUANT`，`SRC1_ADDR` 被忽略。
- 二元操作的两个输入和输出类型相同。
- INT8 的 `ADD/MUL` 饱和到 `[-128,127]`。
- INT32 运算按二进制补码回绕，不报溢出。
- `RELU` 允许 `SRC0_ADDR == DST_ADDR`。
- 其他操作的源区间和目标区间不得重叠。
- 不支持跨步、mask、广播和向量寄存器。

## 2. Core 如何调用

没有 Vector 机器指令。以 ReLU 为例，Core 执行：

```asm
LUI   r12, 0xFFFF
ORI   r12, r12, 0x3000      # VECTOR_BASE

SW    rSrc,    0x00(r12)
SW    r0,      0x04(r12)    # RELU 不使用 SRC1
SW    rDst,    0x08(r12)
SW    rLen,    0x0C(r12)
SW    rType,   0x10(r12)    # 0=INT8, 1=INT32
ADDI  r1, r0, 3
SW    r1,      0x14(r12)    # OP=RELU

ADDI  r1, r0, 1
SW    r1, 0x24(r12)         # CONTROL.START

.wait:
LW    r2, 0x28(r12)         # STATUS
ADDI  r3, r0, 1
BEQ   r2, r3, .wait
```

Runtime 在调用前必须已经用 DMA 把输入放入 SRAM。

## 3. 寄存器

基地址 `0xFFFF3000`。

| 偏移 | 名称 | 复位 | 说明 |
| --- | --- | --- | --- |
| `0x00` | `SRC0_ADDR` | 0 | 第一源 SRAM 地址 |
| `0x04` | `SRC1_ADDR` | 0 | 第二源 SRAM 地址 |
| `0x08` | `DST_ADDR` | 0 | 目标 SRAM 地址 |
| `0x0C` | `LENGTH` | 0 | 元素数量 |
| `0x10` | `DATA_TYPE` | 0 | 输入类型 |
| `0x14` | `OP` | 0 | 操作码 |
| `0x18` | `MULTIPLIER` | 0 | 有符号乘数，仅 REQUANT |
| `0x1C` | `RIGHT_SHIFT` | 0 | `0~31`，仅 REQUANT |
| `0x20` | `OUT_ZERO_POINT` | 0 | 低 8 位为有符号 INT8 |
| `0x24` | `CONTROL` | 0 | bit0=`START`，bit1=`CLEAR` |
| `0x28` | `STATUS` | 0 | IDLE/BUSY/DONE/ERROR |
| `0x2C` | `ERROR` | 0 | 错误码 |

`START` 锁存全部配置。

## 4. 运算定义

元素下标从 0 到 `LENGTH-1`：

- INT8 地址：`base + index`
- INT32 地址：`base + index * 4`

运算：

- `ADD`：`dst = src0 + src1`
- `MUL`：`dst = src0 * src1`
- `MAX`：有符号最大值
- `RELU`：`dst = max(src0, 0)`
- `REQUANT`：`q = clamp_int8(round((int64_t)src0 * multiplier / 2^rightShift) + outZeroPoint)`

`round` 采用远离 0 的四舍五入。除法只是算术右移前的舍入定义，不要求硬件除法器。INT8 饱和在写回前执行。

## 5. 检查与错误

启动前检查，失败则不写 SRAM：

| 条件 | 错误 |
| --- | --- |
| `OP > 4` 或 `DATA_TYPE > 1` | `BAD_CONFIG` |
| `LENGTH == 0` 或 `LENGTH > 65535` | `BAD_CONFIG` |
| REQUANT 的 `RIGHT_SHIFT > 31` | `BAD_CONFIG` |
| REQUANT 的 `DATA_TYPE != INT32` | `UNSUPPORTED` |
| INT32 地址未 4 字节对齐 | `MISALIGNED` |
| 任一使用中的区间超出 SRAM | `SRAM_OOB` |
| 除 RELU 原地外发生重叠 | `OVERLAP` |

成功后写完所有元素并进入 `DONE`。

## 6. 明确不做

- 从 Host DRAM 直接读取
- 向量长度运行时推断
- 每个元素一个独立量化参数
- 比较掩码、gather、scatter
- 多 lane 和向量寄存器文件
