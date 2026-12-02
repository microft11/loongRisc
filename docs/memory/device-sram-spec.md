# Device SRAM 规范

## 1. 定位

Device SRAM 是加速器内部的共享片上存储。它有自己的地址空间，不出现在 Host 物理地址中，也不能通过 Core 的普通 Load/Store 访问。

可以访问它的模块只有：

- DMA Engine
- Matrix Engine
- Vector Engine
- Device Scalar Core（取指、Load/Store）

```text
DMA ────────┐
Matrix ─────┼── Device SRAM
Vector ─────┤
Scalar Core ┘
```

Host DRAM 与 Device SRAM 之间只有 DMA 可以搬数据。

## 2. 能力范围

| 项目 | v1 规定 |
| --- | --- |
| 地址 | 从 0 开始的独立地址空间 |
| 参考容量 | `64 KiB` |
| 最小容量 | `4 KiB` |
| 最大容量 | `256 KiB` |
| 编址 | 按字节，小端 |
| 存储宽度 | 32 位，带字节写使能 |
| 端口 | 单端口 |
| 访问宽度 | 1 字节或 4 字节 |
| 对齐 | 4 字节访问必须 4 字节对齐 |
| 复位值 | 全 0 |
| 并发 | 同一时刻只有一个 SRAM 使用者 |

容量由 Global MMIO 的 `SRAM_BYTES` 报告。v1 不支持运行时改变容量，也不支持多个 SRAM bank。

## 3. 访问接口

```cpp
enum class SramStatus : uint8_t { Ok, Misaligned, OutOfBounds };

SramStatus readByte(uint32_t addr, uint8_t* data) const;
SramStatus readWord(uint32_t addr, uint32_t* data) const;
SramStatus writeByte(uint32_t addr, uint8_t data);
SramStatus writeWord(uint32_t addr, uint32_t data);
```

规则：

- SRAM 本身不发起总线事务。
- 越界和未对齐由 SRAM 返回错误，调用它的 Engine 转成自己的 `SRAM_OOB` 或 `MISALIGNED`。
- 错误访问不修改任何字节。
- 不支持 half-word 作为第一版公开接口；需要 16 位数据时由 Engine 用字节访问组合。
- 不检查两个缓冲区是否重叠。重叠规则由 Matrix/Vector 操作定义。

## 4. 数据布局

- INT8 元素占 1 字节，按地址递增。
- INT32 元素占 4 字节，小端，并且必须 4 字节对齐。
- DMA v1 只搬 4 字节块，因此 Host 与 SRAM 之间的数据长度必须是 4 的倍数。
- Matrix/Vector 可以字节写回 INT8 结果。
- Scalar kernel 代码、栈、数据和 M/V descriptor 都位于 SRAM，由 Runtime 分区，硬件不自动保护区域。

## 5. 所有权与顺序

v1 使用固定优先级：

1. BUSY 的 Matrix/Vector Engine。
2. Scalar Core 数据访问。
3. Scalar Core 取指。
4. Host 模式下的 DMA。

Scalar Core BUSY 时 Host 不得启动 DMA。M/V BUSY 时 Scalar Core 的取指和数据访问暂停，完成后恢复。

Engine 进入 ERROR 时，本次操作已经写入的字节保留，不回滚。

系统复位会把 SRAM 清零。Engine 的 MMIO RESET 只复位 Engine 状态，不清 SRAM。

## 6. 明确不做

- Core 直接访问或 MMIO 窗口映射
- 多端口、多 bank 和 bank 冲突
- Cache、预取和原子操作
- 权限、分区和虚拟地址
- ECC、保留区和不可写区域
- 双缓冲硬件
