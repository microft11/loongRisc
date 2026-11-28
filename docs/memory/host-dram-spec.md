# Host DRAM / HostMemory 规范

## 1. 定位

Host DRAM 就是 Core 外部的 HostMemory。它不是寄存器文件、不是 Device SRAM，也不属于 LoongRisc Core 内部。

Core 只通过 SystemBus 发起取指和 Load/Store；DMA 只通过 SystemBus 读写张量。两者都不持有 DRAM 的存储体。

```text
LoongRisc Core ──┐
                 ├─ SystemBus ── Host DRAM
DMA Engine ──────┘
```

Matrix Engine 和 Vector Engine 不访问 Host DRAM。

## 2. 第一版能力边界

第一版只保证功能正确，不模拟 DDR 时序。

| 项目 | v1 规定 |
| --- | --- |
| 地址 | 32 位物理地址，从 `0x00000000` 连续映射 |
| 编址 | 按字节，小端 |
| 参考容量 | `16 MiB`（`0x01000000`） |
| 最小容量 | `64 KiB` |
| 最大容量 | `0xFFFF0000` 字节 |
| 访问宽度 | 1、2、4 字节 |
| 对齐 | half 必须 2 字节对齐，word 和取指必须 4 字节对齐 |
| 初始值 | 复位后全 0 |
| Cache | 无 |
| ECC、刷新、bank、burst、页切换 | 不建模 |

容量由平台配置，不写死在指令编码里。任何配置都不得覆盖 `0xFFFF0000`~`0xFFFFFFFF`，该窗口永久属于 MMIO。

## 3. 地址地图

| 范围 | 归属 |
| --- | --- |
| `0x00000000` ~ `DRAM_SIZE-1` | Host DRAM |
| `DRAM_SIZE` ~ `0xFFFEFFFF` | 未映射，总线错误 |
| `0xFFFF0000` ~ `0xFFFFFFFF` | MMIO，不是 DRAM |

参考布局：

| 区域 | 地址 | 说明 |
| --- | --- | --- |
| Reset 程序 | `0x00000000` | Core 复位 PC |
| 代码与只读数据 | 低地址向上 | 由加载器放入 |
| 堆 | 代码之后向上 | Runtime 管理 |
| 栈 | `DRAM_SIZE` 向下 | `sp` 初值按 16 字节对齐 |

栈顶计算公式：

`sp0 = DRAM_SIZE & ~0xF`

## 4. 存储内容

Host DRAM 可以存放：

- 指令
- 栈、堆和全局变量
- Runtime 状态
- DMA 的源数据和目的数据

Host DRAM 不存放：

- Device SRAM 内容
- Matrix/Vector 的中间 tile
- MMIO 寄存器

## 5. 访问规则

一次访问由地址、宽度、读/写和数据组成。

- Load 返回目标宽度的数据；byte/half 的符号扩展由 Core 完成，DRAM 只返回原始字节。
- Store 只修改请求覆盖的字节。
- 未对齐、越界或命中未映射地址时，整次访问失败。
- 失败的 Store 不得留下部分写入。
- 写事务完成后，后续任何主设备都能读到新值。
- 没有写缓冲可见性延迟，也没有 cache 一致性问题。

取指固定为 4 字节对齐的 32 位读。PC 落在 DRAM 之外时由总线返回取指错误。

## 6. 与 Core 的交互

Core 的 Load/Store Unit 不直接调用 `HostMemory`。

```text
LW/LH/LB/SW/SH/SB/取指
        ↓
   Core Bus Master
        ↓
    SystemBus
        ↓
    Host DRAM
```

Core 侧结果：

| 总线结果 | Core 行为 |
| --- | --- |
| 成功 | Load 写寄存器，Store 完成，或取到指令 |
| 地址未对齐 | 对应 `*_MISALIGNED` fault |
| DRAM 越界或未映射 | 对应 `*_ACCESS_FAULT` |
| 从设备拒绝 | `BUS_FAULT` |

`FENCE` 在本模型中不产生 DRAM 操作。

## 7. 与 DMA 的交互

DMA 是第二个总线主设备，只能按 4 字节访问 Host DRAM。

- `H2D`：从 `HOST_ADDR` 连续读 `BYTE_COUNT` 字节。
- `D2H`：向 `HOST_ADDR` 连续写 `BYTE_COUNT` 字节。
- `FILL` 不访问 Host DRAM。

DMA 的 Host 地址和长度必须 4 字节对齐，并且整个区间位于 `0 ~ DRAM_SIZE-1`。只要有一个字越界，DMA 进入 ERROR，已经完成的字不回滚。

Core 正在轮询 MMIO 时，DMA 仍必须能够访问 DRAM。因此 MMIO 从设备和 DRAM 从设备的访问不能互相阻塞。

## 8. 仿真器要求

`HostMemory` 使用独立字节数组：

```cpp
class HostMemory {
    uint8_t loadByte(uint32_t addr) const;
    uint16_t loadHalf(uint32_t addr) const;
    uint32_t loadWord(uint32_t addr) const;
    void storeByte(uint32_t addr, uint8_t value);
    void storeHalf(uint32_t addr, uint16_t value);
    void storeWord(uint32_t addr, uint32_t value);
    uint32_t size() const;
};
```

约束：

- 对象归 `System` 所有，不嵌入 `CpuCore`。
- 不检查对齐；对齐由 Core 或 DMA 在发起事务前检查。
- 越界返回错误，不抛出跨越模块边界的字符串异常。
- 相同初始镜像和事务序列必须得到相同字节结果。

## 9. 明确不做

- DDR 行列、burst、刷新和时序参数
- 多 rank、多通道和交织
- ECC 与中断
- Cache、write buffer 和预取
- 虚拟地址、MPU 和保护属性
- 字节使能之外的非对齐拆分

这些都不得进入第一版接口。
