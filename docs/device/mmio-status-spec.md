# MMIO 状态框架规范

## 1. 定位

MMIO 是 Core 控制 DMA、Matrix 和 Vector 的唯一接口。第一版没有中断、事件队列和 Command Buffer。Core 用普通 `SW` 写配置，用 `SW` 发 START，再用 `LW` 轮询状态。

所有 MMIO 寄存器都是 32 位。Core 只能用对齐的 `LW/SW` 访问；byte、half 或未对齐访问返回总线错误，且不改变寄存器。

## 2. 地址分配

| 地址 | 模块 | 大小 |
| --- | --- | --- |
| `0xFFFF0000` | Global | 256 字节 |
| `0xFFFF1000` | DMA | 256 字节 |
| `0xFFFF2000` | Matrix | 256 字节 |
| `0xFFFF3000` | Vector | 256 字节 |
| `0xFFFF4000` | Scalar Core Host Control | 256 字节 |

每个 256 字节块内部未定义的偏移：

- 读返回 0。
- 写被忽略。

四个块之间的地址属于未映射 MMIO，返回 `UNMAPPED`。

## 3. 全局寄存器

基地址 `0xFFFF0000`：

| 偏移 | 名称 | 访问 | 复位值 | 说明 |
| --- | --- | --- | --- | --- |
| `0x00` | `DEVICE_ID` | R | `0x4C524143` | 固定标识 |
| `0x04` | `VERSION` | R | `0x00010000` | `LR-ACC-MMIO 1.0` |
| `0x08` | `SRAM_BYTES` | R | 实际容量 | 当前为 `65536` |
| `0x0C` | `DEVICE_STATUS` | R | `IDLE` | 汇总状态 |
| `0x10` | `LAST_ERROR` | R | 0 | 最近错误 |
| `0x14` | `RESET` | W | - | 写 1 复位全部 Engine |
| `0x18` | `DEVICE_OWNER` | R | 0 | `0=Host`，`1=Scalar Core` |

`DEVICE_STATUS` 优先级：

1. 任一 Engine 为 `BUSY`，结果为 `BUSY`。
2. 否则任一 Engine 为 `ERROR`，结果为 `ERROR`。
3. 否则任一 Engine 为 `DONE`，结果为 `DONE`。
4. 否则为 `IDLE`。

`LAST_ERROR` 格式：

| 位 | 内容 |
| --- | --- |
| `[7:0]` | 错误码 |
| `[11:8]` | `1=DMA`，`2=Matrix`，`3=Vector`，`4=Scalar Core` |
| `[31:12]` | 0 |

`RESET` 使 Scalar Core 和所有 Engine 回到 `IDLE`、清除错误并把所有权交回 Host。它不修改 Host DRAM，也不修改 Device SRAM。

## 4. Engine 通用寄存器

每个 Engine 的配置寄存器由各自规范定义。三个状态寄存器的相对位置固定：

| Engine | CONTROL | STATUS | ERROR |
| --- | --- | --- | --- |
| DMA | `0xFFFF10F0` | `0xFFFF10F4` | `0xFFFF10F8` |
| Matrix | `0xFFFF20F0` | `0xFFFF20F4` | `0xFFFF20F8` |
| Vector | `0xFFFF30F0` | `0xFFFF30F4` | `0xFFFF30F8` |
| Scalar Core | `0xFFFF40F0` | `0xFFFF40F4` | `0xFFFF40F8` |

`CONTROL`：

| 位 | 名称 | 说明 |
| --- | --- | --- |
| 0 | `START` | 写 1 启动 |
| 1 | `CLEAR` | 写 1 清除 DONE/ERROR |
| `[31:2]` | 保留 | 必须写 0，读为 0 |

`STATUS`：

| 值 | 名称 |
| --- | --- |
| 0 | `IDLE` |
| 1 | `BUSY` |
| 2 | `DONE` |
| 3 | `ERROR` |

读 `STATUS` 没有副作用，不会自动清除 `DONE`。

## 5. 状态机

```text
IDLE --START/配置合法--> BUSY --成功--> DONE --CLEAR--> IDLE
IDLE --START/配置非法--> ERROR
DONE --START/配置合法--> BUSY
DONE --START/配置非法--> ERROR
ERROR --CLEAR--> IDLE
```

约束：

- `START` 只在 `IDLE` 或 `DONE` 时有效。
- `BUSY` 或 `ERROR` 时写 `START` 被忽略。
- `CLEAR` 只在 `DONE` 或 `ERROR` 时有效，效果是回到 `IDLE` 并清 `ERROR`。
- `BUSY` 时写 `CLEAR` 或配置寄存器被忽略。
- `START` 成功时锁存配置或 `DESC_ADDR`。之后修改不影响本次操作。
- 同一 Engine 不支持排队。前一次没有 CLEAR 时可以直接用下一次合法 START 覆盖 `DONE`。

## 6. 错误码

| 值 | 名称 | 说明 |
| --- | --- | --- |
| 0 | `NONE` | 无错误 |
| 1 | `BAD_CONFIG` | 保留位、方向、维度或操作非法 |
| 2 | `HOST_OOB` | Host DRAM 区间越界 |
| 3 | `SRAM_OOB` | Device SRAM 区间越界 |
| 4 | `MISALIGNED` | 地址或长度未对齐 |
| 5 | `UNSUPPORTED` | v1 不支持的类型或操作 |
| 6 | `OVERLAP` | 不允许的源目标重叠 |
| 7 | `BAD_DESCRIPTOR` | descriptor 头、版本、类型或长度非法 |
| 8 | `OWNERSHIP` | 非当前所有者尝试配置或启动 Engine |
| 9 | `BREAKPOINT` | Scalar Core 执行 `EBREAK` |
| 10 | `ACCESS_FAULT` | Scalar Core 访问不允许的地址或取指越界 |
| 255 | `INTERNAL` | 实现内部错误 |

进入 `ERROR` 时更新本 Engine 的 `ERROR`，同时更新 Global `LAST_ERROR`。Scalar Core 的错误使用 `LAST_ERROR[11:8]=4`；详细 `faultPc/faultCause/faultAddress` 见 Scalar Core 规范。

## 7. Core 交互顺序

一次阻塞操作的唯一合法顺序：

1. 查询 `STATUS` 不是 `BUSY`。
2. 写全部配置寄存器。
3. 写 `CONTROL.START`。
4. 反复读 `STATUS`，直到不是 `BUSY`。
5. 若为 `ERROR`，读 `ERROR`。
6. 需要释放状态时写 `CLEAR`。

Host Core 不进入 FAULT。配置错误只表现为 Engine `ERROR`，Runtime 再把它变成返回值。Scalar Core 自身 fault 则反映为 Scalar Core `ERROR`。

## 8. 明确不做

- 中断、邮箱和 completion queue
- 一次 START 提交多条操作
- 运行中取消单个 Engine
- 寄存器访问产生 Core fault 以外的重试
- 写 1 清除状态位的 W1C 语义
- 多设备 MMIO 地址重定位
