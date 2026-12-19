# LoongRisc 仿真器规范

## 1. 目标

- 正确执行 LoongRisc Core ISA。
- 建模外置 Host DRAM、System Bus 和 MMIO。
- 建模 DMA、Device SRAM、Scalar Core、Matrix/Vector Engine。
- 为后续 RTL 提供确定性的功能黄金模型。

第一版是 functional simulator，不模拟精确周期。

## 2. 系统对象

```cpp
class Simulator {
    HostMemory dram;
    DeviceSram sram;
    AcceleratorDevice device;
    SystemBus bus;
    HostCore state;
};

class AcceleratorDevice {
    DeviceSram& sram;
    HostMemory& dram;
    DmaEngine dma;
    ScalarCore scalar;
    MatrixEngine matrix;
    VectorEngine vector;
};
```

`HostCore` 不持有内存容器，所有取指和数据访存都通过 `SystemBus`；`HostMemory` 归 `Simulator` 所有。`simulator/image/` 提供镜像解码，把原始 bin 或 ELF32 转成带加载地址的段，再由 `Simulator::loadImage` 经总线写入 Host DRAM 并设置入口 PC。

## 3. Core ISA 执行

- 支持 ISA 文档中的 R/I/J 格式。
- `opcode=0x00/0x08/0x0F/0x20` 按 `funct` 二级分发。
- 32 个 GPR，PC 独立；`r0` 恒为 0。
- 不维护 Z/N 标志。
- 实现 RUNNING/HALTED/FAULT 与 faultPc/faultCause/faultAddress。
- 非控制流指令默认 `PC += 4`。
- 所有 Load/Store 通过 System Bus 访问，不直接访问内存容器。

## 4. System Bus 与 Host DRAM

行为以 `docs/memory/system-bus-spec.md` 和 `docs/memory/host-dram-spec.md` 为准。

仿真器约束：

- `HostMemory` 归 `System` 所有，不嵌入 `HostCore`。
- 参考 DRAM 为 16 MiB，按字节数组实现。
- Core 与 DMA 都通过 `SystemBus` 的请求/响应接口访问。
- 未对齐由发起方或总线拒绝，DRAM 不拆分访问。
- 越界返回 `Unmapped`，不产生部分写。
- 每条 Core 指令后至少给 DMA 一次仲裁机会。

## 5. Device SRAM

行为以 `docs/memory/device-sram-spec.md` 为准。MMIO 状态机以 `docs/device/mmio-status-spec.md` 为准。Scalar Core 与 descriptor 分别遵循：

- `docs/device/scalar-core-spec.md`
- `docs/device/descriptor-spec.md`

仿真器中的 Device SRAM：

- 独立字节数组，参考容量 64 KiB。
- DMA/Scalar/Matrix/Vector 可访问。
- Host Core 普通 `LW/SW` 不能直接访问。
- 所有范围、对齐检查失败均返回设备错误。

## 6. MMIO 寄存器

每个 Engine 提供：

```cpp
uint32_t readRegister(uint32_t offset);
void writeRegister(uint32_t offset, uint32_t value);
void tick();
```

写 `CONTROL.START` 时：

1. 校验当前状态和配置。
2. 锁存配置。
3. 进入 BUSY。
4. 开始执行模块操作。

写 CLEAR 时回到 IDLE。

## 7. 功能时间模型

- 每执行一条 Host Core 指令，调用一次 `AcceleratorDevice::tick()`。
- Scalar Core BUSY 时也在 tick 中推进 LR32S 指令。
- Engine BUSY 时逐步推进。
- DMA 每 tick 搬运一个 32 位字。
- Vector 每 tick 处理一个元素。
- Matrix 第一版可选择：
  - 每 tick 完成一个 MAC；或
  - 一次性完成整条 BMM，但至少经历一个 BUSY tick。
- M/V BUSY 时 Scalar Core SRAM 访问暂停，Engine 完成后再恢复。
- Host polling 循环会持续执行 `LW STATUS`，因此 Device 可推进并最终 DONE。

相同初始状态必须得到确定性结果。

### 7.1 性能时序模型

默认 `TimingConfig::enabled=false`，保留上面的功能时间模型。开启后进入确定性的可配置性能模型，不逐周期对齐 RTL，但所有周期值由统一公式计算。

配置项（`simulator/timing/timing.h`）：

| 字段 | 含义 | 默认值 |
| --- | --- | --- |
| `hostIssueCycles` | 每条 Host 指令固定发射周期，最小按 1 计 | 1 |
| `hostFetchCycles` | 每条 Host 指令取指周期 | 1 |
| `hostLoadStoreCycles` | Host Load/Store 固定开销 | 1 |
| `dramLatencyCycles` | Host 访问 DRAM 以及 DMA H2D/D2H 每拍附带的 DRAM 延迟 | 8 |
| `mmioLatencyCycles` | Host 访问 MMIO 的额外延迟 | 4 |
| `busContentionCycles` | DMA BUSY 时 Host 每次 DRAM 事务增加的仲裁等待 | 2 |
| `dmaWordCycles` | DMA 每搬运一个 32 位字之间的周期 | 1 |
| `scalarInstructionCycles` | Scalar 每条指令周期 | 1 |
| `matrixMacCycles` | Matrix 每个 MAC 周期 | 4 |
| `vectorElementCycles` | Vector 每个元素周期 | 1 |
| `engineStartCycles` | Engine START 后到第一次操作的启动周期 | 4 |

计算规则：

- Host 单条指令基础周期 = `max(1, hostIssueCycles) + hostFetchCycles`。
- DMA BUSY 时，Host 取指增加一次 `busContentionCycles`；Host 访问 DRAM 的 Load/Store 再增加一次；MMIO 访问不受 DMA 仲裁影响。
- Host Load/Store 周期：DRAM 访问增加 `hostLoadStoreCycles + dramLatencyCycles`，MMIO 访问增加 `hostLoadStoreCycles + mmioLatencyCycles`。
- 指令执行完功能副作用后，`Simulator` 推进对应数量的全局周期；每个周期调用一次 `AcceleratorDevice::tickTimed`。
- 每个 Engine 在 START 后先等待 `engineStartCycles`。之后按自己的周期调用功能 `tick()`：DMA 周期为 `max(1, dmaWordCycles) + (direction != FILL ? dramLatencyCycles : 0)`，Scalar 为 `max(1, scalarInstructionCycles)`，Matrix 为 `max(1, matrixMacCycles)`，Vector 为 `max(1, vectorElementCycles)`。
- Engine BUSY 期间每个周期都被计为对应 busy；Scalar 被 M/V stall 的周期同样计入 Scalar busy。
- `TimingStats::cycles` 是总周期；`host*` 是 Host 周期分解，`*BusyCycles` 是总周期内的并行占用，不能再叠加到总周期上。

`Simulator` 提供 `setTiming/timing/timingStats/resetTimingStats/cycles/advanceCycles`。C API 对应 `lrSimDefaultTimingConfig/lrSimSetTiming/lrSimGetTiming/lrSimGetTimingStats/lrSimResetTimingStats/lrSimAdvanceCycles`，`lrSimTick` 和阻塞式 DMA 辅助接口在开启 timing 后会按周期推进。命令行 `loongrisc_sim --timing` 使用默认配置并在结束时打印周期统计。

## 8. Host/Scalar 程序与仿真器

仿真器看到两条指令流：

- Host Core：上传 kernel/输入、配置 Scalar Control、轮询完成、下载输出。
- Scalar Core：构造 descriptor、启动 M/V、轮询状态并 HALT。

前期不依赖编译器：测试直接把手写 Host 和 LR32S 机器码装入各自内存区域。M/V 只读取 descriptor，不接受逐字段配置。

命令行入口 `loongrisc_sim` 接受手写镜像：

- 原始小端 bin：默认加载到地址 0 并从 0 开始执行，可用 `--base/--entry` 覆盖。
- ELF32 小端可执行文件或共享对象：按 `PT_LOAD` 加载，`p_memsz` 超出文件部分补 0，入口取 `e_entry`。
- 支持 `--steps`、`--dram`、`--trace`、`--dump`；停在 HALT 时返回 0，并打印 PC 和寄存器。

## 9. Engine 模型

### DMA

- H2D、D2H、FILL。
- 检查 Host/SRAM 地址、范围和 4 字节对齐。

### Matrix

- INT8 BMM、INT32 累加。
- INT32 或逐张量 requant INT8 输出。
- 严格遵循 Matrix 与 descriptor 规范。

### Vector

- ADD/MUL/MAX/RELU/REQUANT。
- 严格遵循 Vector 与 descriptor 规范。

## 10. Trace

当前实现输出以下记录（`run/step` 打开 trace 时）：

- Host/Scalar Core：PC、opcode 名称、raw instruction。
- MMIO：地址、读写、写入值或读回值。
- Engine：DMA、Scalar、Matrix、Vector 的 BUSY/DONE/ERROR 状态转换和错误码。
- Descriptor：地址、头部关键字段、Matrix shape、Vector 类型和操作。

后续可按需补充指令寄存器写回、Bus 路由、MMIO 寄存器名和更完整的 descriptor/量化参数。

## 11. 测试策略

单元测试：

- Bus 地址路由。
- 每个 MMIO 寄存器读写。
- Engine START/CLEAR/重复 START。
- DMA 对齐与越界。
- BMM 和 Vector 算术。

集成测试：

1. Host DMA H2D 上传 kernel、A、B。
2. Host 启动 Scalar Core。
3. Scalar 构造 Matrix descriptor 并执行 BMM。
4. Scalar 构造 Vector descriptor 并执行 REQUANT/RELU。
5. Scalar HALT。
6. Host DMA D2H 下载 C。

测试需要同时验证：

- Host/Scalar 所有权切换正确。
- descriptor 校验和 SRAM stall 正确。
- Host 输出与 CPU 参考结果一致。

## 12. 实现里程碑

- **M1**：Core ISA 与现有测试稳定
- **M2**：SystemBus + 外置 HostMemory + MMIO 路由
- **M3**：DeviceSram + DMA
- **M4**：LR32S Scalar Core
- **M5**：Descriptor + Vector Engine
- **M6**：Descriptor + Matrix Engine
- **M7**：完整 kernel/BMM/Requant/ReLU 集成程序
- **M8**：Host Runtime + Device kernel 工具链

## 13. C API

仿真器通过 `simulator/capi/loongrisc_sim.h` 暴露 C ABI，供 Runtime 用例、测试平台和外部调试工具直接驱动仿真器。

接口分组：

- 生命周期：`lrSimCreate` / `lrSimDestroy`，可配置 Host DRAM 和 Device SRAM 容量。
- 镜像装载：`lrSimLoadImage` / `lrSimLoadImageFile` 识别原始小端 bin 和 ELF32，`lrSimLoadWords` 直接写入小端 32 位字。
- 执行：`lrSimRun` 运行到 HALT/FAULT、步数耗尽或超时；`lrSimStep` 执行一条 Host 指令；`lrSimTick` 推进 Device 内部引擎。
- 状态查询：`lrSimGetState` 返回 PC、寄存器、Core 状态和最近一次 Fault；`lrSimGetRegister` / `lrSimSetRegister` 单独访问 GPR。
- 内存访问：`lrSimReadDram*` / `lrSimWriteDram*` 直接读写 Host DRAM；`lrSimReadSram*` / `lrSimWriteSram*` 直接读写 Device SRAM。
- 总线和 MMIO：`lrSimBusRead` / `lrSimBusWrite` 以 Host Core 数据主身份访问；`lrSimMmioRead32` / `lrSimMmioWrite32` 是 32 位 MMIO 便捷接口。
- Device 辅助：`lrSimDeviceReset` 写 Global RESET；`lrSimDmaCopyToSram` / `lrSimDmaCopyFromSram` / `lrSimDmaFillSram` 配置 DMA MMIO、启动并推进到 DONE/ERROR。

Runtime 用例可以在 Host 上编译运行，用 `lrSimMmio*` 模拟 volatile MMIO 后端；也可以用 `lrSimLoadImageFile` 加载 Host ELF/bin 后直接执行。
