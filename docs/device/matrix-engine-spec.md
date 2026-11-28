# Matrix Engine 规范

## 1. 能力范围

Matrix Engine v1 只有一个操作：INT8 批量矩阵乘 `BMM`。

```text
A[batch, M, K] × B[batch, K, N] = C[batch, M, N]
```

| 项目 | v1 规定 |
| --- | --- |
| 输入 | INT8 |
| 累加 | INT32 |
| 输出 | INT32，或逐张量 requant 后的 INT8 |
| 布局 | row-major |
| batch/M/N/K | 每个维度 `1 ~ 255` |
| zero point | 每个张量一个 INT8 值 |
| 量化 | 一个乘数、一个右移、一个输出 zero point |
| 并行度 | 功能上一次只跑一个 BMM |

不支持卷积、转置、逐通道量化、FP16、稀疏或 Winograd。

## 2. Core 如何调用

没有 `BMM` 机器指令。Core 先用 DMA 把 A、B 搬进 SRAM，再写 Matrix MMIO：

```asm
LUI   r12, 0xFFFF
ORI   r12, r12, 0x2000       # MATRIX_BASE

SW    rA,      0x00(r12)
SW    rB,      0x04(r12)
SW    rC,      0x08(r12)
SW    rBatch,  0x0C(r12)
SW    rM,      0x10(r12)
SW    rN,      0x14(r12)
SW    rK,      0x18(r12)
SW    r0,      0x1C(r12)     # stride=0 表示紧凑布局
SW    r0,      0x20(r12)
SW    r0,      0x24(r12)
SW    rType,   0x28(r12)     # 0=INT32, 1=INT8
SW    rAzp,    0x2C(r12)
SW    rBzp,    0x30(r12)
SW    rOzp,    0x34(r12)
SW    rMul,    0x38(r12)
SW    rShift,  0x3C(r12)

ADDI  r1, r0, 1
SW    r1, 0x40(r12)          # CONTROL.START

.wait:
LW    r2, 0x44(r12)          # STATUS
ADDI  r3, r0, 1
BEQ   r2, r3, .wait
```

`DONE` 后，C 仍然在 SRAM。要回到 Host DRAM，Core 必须再启动一次 DMA `D2H`。

## 3. 寄存器

基地址 `0xFFFF2000`。

| 偏移 | 名称 | 复位 | 说明 |
| --- | --- | --- | --- |
| `0x00` | `A_ADDR` | 0 | A 的 SRAM 地址 |
| `0x04` | `B_ADDR` | 0 | B 的 SRAM 地址 |
| `0x08` | `C_ADDR` | 0 | C 的 SRAM 地址 |
| `0x0C` | `BATCH` | 0 | batch |
| `0x10` | `M` | 0 | M |
| `0x14` | `N` | 0 | N |
| `0x18` | `K` | 0 | K |
| `0x1C` | `A_BATCH_STRIDE` | 0 | batch 间字节间隔；0 表示紧凑 |
| `0x20` | `B_BATCH_STRIDE` | 0 | 同上 |
| `0x24` | `C_BATCH_STRIDE` | 0 | 同上 |
| `0x28` | `OUTPUT_TYPE` | 0 | `0=INT32`，`1=INT8` |
| `0x2C` | `A_ZERO_POINT` | 0 | 低 8 位，按 INT8 解释 |
| `0x30` | `B_ZERO_POINT` | 0 | 低 8 位，按 INT8 解释 |
| `0x34` | `OUT_ZERO_POINT` | 0 | 低 8 位，按 INT8 解释 |
| `0x38` | `MULTIPLIER` | 0 | 有符号 32 位 |
| `0x3C` | `RIGHT_SHIFT` | 0 | `0~31` |
| `0x40` | `CONTROL` | 0 | bit0=`START`，bit1=`CLEAR` |
| `0x44` | `STATUS` | 0 | IDLE/BUSY/DONE/ERROR |
| `0x48` | `ERROR` | 0 | 错误码 |

紧凑 stride：

- A：`M * K`
- B：`K * N`
- C：`M * N * 4`（INT32）或 `M * N`（INT8）

非零 stride 必须不小于对应紧凑大小，并且 C 的 stride 按输出元素对齐。

## 4. 运算定义

对每个 `b, m, n`：

```text
acc = 0
for k in 0..K-1:
    a = int32(A[b,m,k]) - int32(A_ZERO_POINT)
    b = int32(B[b,k,n]) - int32(B_ZERO_POINT)
    acc += a * b
```

`acc` 使用有符号 32 位累加。v1 不检测累加溢出，软件必须保证结果仍在 INT32 范围内。

输出：

- `OUTPUT_TYPE=0`：写 4 字节 `acc`。
- `OUTPUT_TYPE=1`：`q = clamp_int8(round((int64_t)acc * MULTIPLIER / 2^RIGHT_SHIFT) + OUT_ZERO_POINT)`，写 1 字节。

舍入规则与 Vector `REQUANT` 相同。

地址：

```text
A = A_ADDR + b*A_BATCH_STRIDE + m*K + k
B = B_ADDR + b*B_BATCH_STRIDE + k*N + n
C = C_ADDR + b*C_BATCH_STRIDE + (m*N + n)*elementSize
```

## 5. 检查与错误

全部检查在第一笔写入前完成：

| 条件 | 错误 |
| --- | --- |
| 维度不在 `1~255` | `BAD_CONFIG` |
| `OUTPUT_TYPE > 1` 或 `RIGHT_SHIFT > 31` | `BAD_CONFIG` |
| stride 小于紧凑大小或对齐非法 | `BAD_CONFIG` |
| A、B、C 任一区间越界 | `SRAM_OOB` |
| A、B、C 区间有重叠 | `OVERLAP` |

INT32 输出地址和 C stride 必须 4 字节对齐。A、B 地址按字节对齐即可。

## 6. 与另外两个 Engine 的关系

一次完整计算由 Core 串行驱动：

1. DMA `H2D` 搬运 A。
2. DMA `H2D` 搬运 B。
3. Matrix `BMM` 在 SRAM 中产生 C。
4. 可选 Vector `RELU` 或 `REQUANT` 继续处理 C。
5. DMA `D2H` 把最终结果搬回 Host DRAM。

Matrix Engine 不隐含这些 DMA 操作。任一前序 DMA 未 `DONE` 时，Core 不应启动 Matrix。

## 7. 明确不做

- 一个 START 中包含多组地址
- 在 Engine 内自动分块和双缓冲
- 转置 B 或隐式 im2col
- 逐通道 scale/zero point
- 多 MAC、systolic array 和 cycle 数承诺
