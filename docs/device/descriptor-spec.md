# Matrix / Vector Descriptor 规范

## 1. 通用规则

Descriptor 存放在 Device SRAM，由 Scalar Core 或 Host 预先构造。Matrix/Vector Engine 在 START 时读取 descriptor，校验通过后才执行。

- 地址必须 16 字节对齐。
- 所有字段为 32 位小端字。
- Descriptor 在 Engine BUSY 期间不得修改。
- Engine 必须在第一笔输出写入前完成全部校验。
- 非法 descriptor 进入 ERROR，不产生输出写入。

## 2. 通用头

前 4 字（16 字节）固定：

| 字 | 字段 | 说明 |
| --- | --- | --- |
| `0` | `magic` | 固定 `0x4C524453` |
| `1` | `version` | 当前为 1 |
| `2` | `engineType` | `1=Matrix`，`2=Vector` |
| `3` | `totalWords` | 整个 descriptor 的字数 |

不支持的版本、engineType 或长度返回 `BAD_DESCRIPTOR`。

## 3. Matrix Descriptor

固定 20 字（80 字节）：

| 字 | 字段 |
| --- | --- |
| `0`~`3` | 通用头；`engineType=1`，`totalWords=20` |
| `4`~`6` | `A_ADDR/B_ADDR/C_ADDR` |
| `7`~`10` | `BATCH/M/N/K` |
| `11`~`13` | `A/B/C_BATCH_STRIDE` |
| `14` | `OUTPUT_TYPE` |
| `15` | `A_ZERO_POINT` |
| `16` | `B_ZERO_POINT` |
| `17` | `OUT_ZERO_POINT` |
| `18` | `MULTIPLIER` |
| `19` | `RIGHT_SHIFT` |

字段语义与 `docs/device/matrix-engine-spec.md` 一致。

## 4. Vector Descriptor

固定 16 字（64 字节）：

| 字 | 字段 |
| --- | --- |
| `0`~`3` | 通用头；`engineType=2`，`totalWords=16` |
| `4`~`6` | `SRC0_ADDR/SRC1_ADDR/DST_ADDR` |
| `7` | `LENGTH` |
| `8` | `DATA_TYPE` |
| `9` | `OP` |
| `10` | `MULTIPLIER` |
| `11` | `RIGHT_SHIFT` |
| `12` | `OUT_ZERO_POINT` |
| `13`~`15` | 保留，必须为 0 |

字段语义与 `docs/device/vector-engine-spec.md` 一致。

## 5. Engine MMIO

Matrix 和 Vector 不再暴露逐字段配置寄存器，只保留：

| 偏移 | 名称 | 说明 |
| --- | --- | --- |
| `0x00` | `DESC_ADDR` | Device SRAM descriptor 地址 |
| `0xF0` | `CONTROL` | START/CLEAR |
| `0xF4` | `STATUS` | IDLE/BUSY/DONE/ERROR |
| `0xF8` | `ERROR` | 错误码 |

START 时锁存 DESC_ADDR。Engine 先独占 SRAM 读取 descriptor，再执行数据操作。

## 6. 构造顺序

Scalar kernel 典型流程：

1. 用 `SW` 写 descriptor 的全部字段。
2. 执行 `FENCE`。
3. 把 descriptor 地址写入 M/V `DESC_ADDR`。
4. 写 `CONTROL.START`。
5. 轮询 STATUS。

Host 也可在调试阶段通过 DMA 把 descriptor 上传到 SRAM，再按相同方式启动 Engine。
