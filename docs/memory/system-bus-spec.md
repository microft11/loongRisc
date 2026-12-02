# SystemBus 规范

## 1. 定位

SystemBus 是 LoongRisc Core、DMA 和系统从设备之间的唯一访问通路。它负责路由、仲裁和返回结果，不解释指令，也不保存业务数据。

## 2. 主设备与从设备

主设备：

| ID | 主设备 | 允许事务 |
| --- | --- | --- |
| 0 | Core Instruction | 4 字节读 |
| 1 | Core Data | 1/2/4 字节读和写 |
| 2 | DMA | 4 字节读和写 |

从设备：

| 从设备 | 地址 |
| --- | --- |
| Host DRAM | `0x00000000` ~ `DRAM_SIZE-1` |
| Global MMIO | `0xFFFF0000` ~ `0xFFFF00FF` |
| DMA MMIO | `0xFFFF1000` ~ `0xFFFF10FF` |
| Matrix MMIO | `0xFFFF2000` ~ `0xFFFF20FF` |
| Vector MMIO | `0xFFFF3000` ~ `0xFFFF30FF` |
| Scalar Core Control | `0xFFFF4000` ~ `0xFFFF40FF` |

其余地址，包括 `DRAM_SIZE ~ 0xFFFEFFFF` 和 MMIO 窗口中的空洞，统一返回 `UNMAPPED`。

DMA 只能路由到 Host DRAM。DMA 访问 MMIO 属于非法事务，返回 `PROHIBITED`。

Device Scalar Core 不属于 SystemBus Master。它使用 Device 本地总线访问 SRAM 和 M/V MMIO，不能访问 Host DRAM。

## 3. 事务

```cpp
enum class BusSize : uint8_t { Byte = 1, Half = 2, Word = 4 };

struct BusRequest {
    uint8_t masterId;
    uint32_t addr;
    BusSize size;
    bool write;
    uint32_t data;
};

enum class BusStatus : uint8_t { Ok, Misaligned, Unmapped, Prohibited, SlaveError };

struct BusResponse {
    BusStatus status;
    uint32_t data;
};
```

规则：

- 每个主设备最多一个未完成事务。
- 不支持 burst、拆分事务、重试和乱序返回。
- half 地址最低位必须为 0；word 地址最低两位必须为 0。
- 总线不把未对齐访问拆成多次字节访问。
- 写失败时目标从设备不得部分更新。
- 成功写对后续事务立即可见。

## 4. 仲裁

第一版使用固定顺序的单事务仲裁：

1. DMA
2. Core Data
3. Core Instruction

选择 DMA 优先是为了保证 Core 的 MMIO 轮询循环不会饿死 DMA。Core 的取指和数据访问仍会在 DMA 空闲时继续执行。

同一时刻不同从设备可以并行，最低要求是：

- Core 访问 MMIO 时，不阻塞 DMA 访问 DRAM。
- DMA 访问 DRAM 时，不阻塞 Core 读取 MMIO 状态。

仿真器可以用一次仲裁处理一个事务，但必须在每条 Core 指令之后给 DMA 一次推进机会。

## 5. 错误映射

| BusStatus | Core 取指 | Core Load | Core Store | DMA |
| --- | --- | --- | --- | --- |
| `Misaligned` | `INSTRUCTION_MISALIGNED` | `LOAD_MISALIGNED` | `STORE_MISALIGNED` | `MISALIGNED` |
| `Unmapped` | `INSTRUCTION_ACCESS_FAULT` | `LOAD_ACCESS_FAULT` | `STORE_ACCESS_FAULT` | `HOST_OOB` |
| `SlaveError` | `BUS_FAULT` | `BUS_FAULT` | `BUS_FAULT` | `HOST_OOB` |
| `Prohibited` | `BUS_FAULT` | `BUS_FAULT` | `BUS_FAULT` | `BAD_CONFIG` |

Core 错误进入 FAULT，且该指令不提交。DMA 错误只让 DMA Engine 进入 ERROR，不影响 Core，除非 Core 随后读取 DMA 状态。

## 6. 明确不做

- AXI/TileLink 协议兼容
- 多 outstanding 和乱序完成
- Cache snoop 与一致性消息
- 原子读改写事务
- 动态地址重映射
- 服务质量、带宽统计和超时
