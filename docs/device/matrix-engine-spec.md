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

## 2. Scalar Core 如何调用

没有 `BMM` 机器指令。Scalar Core 在 SRAM 中构造 20 字 Matrix descriptor，然后只写 descriptor 地址和 START：

```asm
LUI   r12, 0xFFFF
ORI   r12, r12, 0x2000       # MATRIX_BASE

; rDesc 指向已写完并 16 字节对齐的 descriptor
FENCE
SW    rDesc,   0x00(r12)     # DESC_ADDR

ADDI  r1, r0, 1
SW    r1, 0xF0(r12)          # CONTROL.START

.wait:
LW    r2, 0xF4(r12)          # STATUS
ADDI  r3, r0, 1
BEQ   r2, r3, .wait
```

`DONE` 后，C 仍然在 SRAM。Scalar kernel 完成后，Host Core 再启动 DMA `D2H` 下载结果。

## 3. 寄存器

基地址 `0xFFFF2000`。

| 偏移 | 名称 | 复位 | 说明 |
| --- | --- | --- | --- |
| `0x00` | `DESC_ADDR` | 0 | SRAM descriptor 地址 |
| `0xF0` | `CONTROL` | 0 | bit0=`START`，bit1=`CLEAR` |
| `0xF4` | `STATUS` | 0 | IDLE/BUSY/DONE/ERROR |
| `0xF8` | `ERROR` | 0 | 错误码 |

Descriptor 格式见 `docs/device/descriptor-spec.md`。其中紧凑 stride：

- A：`M * K`
- B：`K * N`
- C：`M * N * 4`（INT32）或 `M * N`（INT8）

非零 stride 必须不小于对应紧凑大小，并且 C 的 stride 按输出元素对齐。START 时 Matrix Engine 先读取并锁存整个 descriptor。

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

一次完整计算由 Host Core 与 Scalar Core 分工：

1. Host Core 用 DMA `H2D` 搬运 kernel、A 和 B。
2. Host Core 启动 Scalar Core。
3. Scalar Core 构造 descriptor 并启动 Matrix `BMM`。
4. Scalar Core 可继续启动 Vector `RELU` 或 `REQUANT`。
5. Scalar kernel HALT。
6. Host Core 用 DMA `D2H` 把最终结果搬回 Host DRAM。

Matrix Engine 不隐含 DMA。Host Core 必须在启动 Scalar Core 前完成全部 H2D。

## 7. 明确不做

- 一个 START 中包含多组地址
- 在 Engine 内自动分块和双缓冲
- 转置 B 或隐式 im2col
- 逐通道 scale/zero point
- 多 MAC、systolic array 和 cycle 数承诺
