# DMA Engine 规范

## 1. 能力范围

DMA Engine 只在 Host DRAM 和 Device SRAM 之间搬 32 位数据。它不解析张量，也不执行算术。

| 操作 | 方向 | v1 |
| --- | --- | --- |
| `H2D` | Host DRAM → Device SRAM | 支持 |
| `D2H` | Device SRAM → Host DRAM | 支持 |
| `FILL` | 常量 → Device SRAM | 支持 |
| 二维搬运、stride、scatter-gather | - | 不支持 |
| Host DRAM ↔ Host DRAM | - | 不支持 |
| SRAM ↔ SRAM | - | 不支持 |

一次启动只完成一段连续传输。长度必须非 0，并且是 4 的倍数。地址也必须 4 字节对齐。

功能模型按字推进。第一版不保证每周期一个字，也不定义带宽。

## 2. Core 如何调用

没有 `DMA_H2D` 机器指令。`__builtin_lr_dma_h2d` 最终展开成普通 `SW/LW/BEQ`：

```asm
LUI   r12, 0xFFFF
ORI   r12, r12, 0x1000      # DMA_BASE

SW    rHost,  0x00(r12)     # HOST_ADDR
SW    rSram,  0x04(r12)     # SRAM_ADDR
SW    rBytes, 0x08(r12)     # BYTE_COUNT
SW    rDir,   0x0C(r12)     # DIRECTION
SW    rFill,  0x10(r12)     # FILL_VALUE

ADDI  r1, r0, 1
SW    r1, 0xF0(r12)         # CONTROL.START

.wait:
LW    r2, 0xF4(r12)         # STATUS
ADDI  r3, r0, 1             # BUSY
BEQ   r2, r3, .wait
```

`rDir` 为 0、1 或 2。Engine 返回 `DONE` 后，Core 才能启动 Matrix 或 Vector。

## 3. 寄存器

基地址 `0xFFFF1000`。状态寄存器遵循 `docs/device/mmio-status-spec.md`。

| 偏移 | 名称 | 复位 | 说明 |
| --- | --- | --- | --- |
| `0x00` | `HOST_ADDR` | 0 | Host DRAM 字节地址 |
| `0x04` | `SRAM_ADDR` | 0 | Device SRAM 字节地址 |
| `0x08` | `BYTE_COUNT` | 0 | 传输字节数 |
| `0x0C` | `DIRECTION` | 0 | `0=H2D`，`1=D2H`，`2=FILL` |
| `0x10` | `FILL_VALUE` | 0 | FILL 使用的 32 位小端值 |
| `0xF0` | `CONTROL` | 0 | bit0=`START`，bit1=`CLEAR` |
| `0xF4` | `STATUS` | 0 | IDLE/BUSY/DONE/ERROR |
| `0xF8` | `ERROR` | 0 | 错误码 |

`START` 时锁存上表前五项。BUSY 期间再写它们会被忽略。

## 4. 执行规则

启动前一次性检查：

- `DIRECTION` 只能是 0、1、2。
- `BYTE_COUNT > 0` 且 `BYTE_COUNT % 4 == 0`。
- `SRAM_ADDR` 4 字节对齐，区间落在 SRAM 容量内。
- `H2D/D2H` 还要求 `HOST_ADDR` 4 字节对齐，区间落在 DRAM 容量内。
- `FILL` 不读取 `HOST_ADDR`。

检查失败直接进入 `ERROR`，目的地不变。检查通过后才进入 `BUSY`。

传输顺序是地址从低到高，每次 4 字节：

- `H2D`：读 DRAM，写 SRAM。
- `D2H`：读 SRAM，写 DRAM。
- `FILL`：把 `FILL_VALUE` 重复写到 SRAM。

成功后状态变为 `DONE`。v1 预检查完整区间，因此 `HOST_OOB`、`SRAM_OOB` 和 `MISALIGNED` 不会产生半截传输。

## 5. 错误

| 条件 | 错误 |
| --- | --- |
| 方向或长度非法 | `BAD_CONFIG` |
| Host 区间越界 | `HOST_OOB` |
| SRAM 区间越界 | `SRAM_OOB` |
| 地址或长度未对齐 | `MISALIGNED` |

DMA 错误不会让 Core 进入 FAULT。Core 读取 `ERROR` 后决定是否 `CLEAR`。

Scalar Core BUSY 时 DMA 所有权不属于 Host，Host 启动 DMA 返回 `OWNERSHIP`。Scalar Core v1 不能配置 DMA。

## 6. 明确不做

- 跨页描述符和链表
- 非对齐拆分
- 传输过程中的暂停、恢复和取消
- 完成中断
- DRAM 到 DRAM 的拷贝
