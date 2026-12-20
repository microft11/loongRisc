# LoongRisc 仿真器规范

## 1. 目标

- 正确执行 LoongRisc Core ISA。
- 建模外置 Host DRAM、System Bus 和 MMIO。
- 建模 DMA、Device SRAM、Scalar Core、Matrix/Vector Engine。
- 为后续 RTL 提供确定性的功能黄金模型。

仿真器分为两层：`FunctionalModel` 是逐指令的功能黄金模型，不建模周期；`Simulator` 是基于 SystemC/TLM-2.0 的周期级 cmodel 实现，作为默认仿真器。

## 2. 系统对象与分层

代码按「两层 + 共享工具」组织，规则单一：

- `simulator/functional/`：功能黄金模型（无 SystemC、无时序）。每个硬件单元一个纯功能类，外加 `FunctionalModel` 逐指令推进。
  - 存储：`host_memory.h`（Host DRAM）、`device_sram.h`（Device SRAM）。
  - 互连：`system_bus.h`（路由 + `MmioTarget` 接口）。
  - 核：`host_core.h`（`HostCore`）、`host_ops.h`（指令语义，供功能与 cmodel 共用）。
  - Engine：`dma_engine.h`、`scalar_core.h`、`vector_engine.h`、`matrix_engine.h`、`device.h`（聚合）。
  - 顶层：`functional_model.h`（`FunctionalModel`）。
- `simulator/cmodel/`：SystemC 周期模型（每个 `sc_module` 一个文件，`cmodel.cc` 只做 `Simulator` 装配）。
  - 存储：`dram_module`、`sram_module`。
  - 互连：`system_bus_module`、`mmio_module`。
  - 核：`host_core_module`。
  - Engine：`dma_module`、`matrix_module`、`vector_module`、`scalar_module`、`device_module`（聚合）。
  - 顶层：`cmodel.h`（`Simulator`）。
- `simulator/isa/`：纯 ISA 解码（`decoder.h`），共享。
- `simulator/image/`：镜像加载（`program_image.h`），共享。

命名规则：功能类是裸名（`HostCore`/`HostMemory`/`DmaEngine`/`SystemBus`/`FunctionalModel`），SystemC 模块是 `*Module` 后缀（`HostCoreModule`/`DramModule`/`DmaModule`/`SystemBusModule`）或顶层 `Simulator`。功能语义单写一份：cmodel 的 `*Module` 组合 `functional/` 下的功能类复用计算，只额外加时序 FSM。

```cpp
// 功能黄金模型（functional/）
class FunctionalModel {
    HostMemory dram;
    DeviceSram sram;
    Device device;   // 组合 DmaEngine/ScalarCore/MatrixEngine/VectorEngine
    SystemBus bus;
    HostCore state;
};

// cmodel（cmodel/）：Simulator 装配 HostCoreModule、SystemBusModule、DramModule、
// MmioModule、SramModule、DmaModule、MatrixModule、VectorModule、ScalarModule、DeviceModule
class Simulator {
    // 每个 *Module 都是 sc_module，内部持有对应的功能类 + 时序 FSM。
};
```

`SystemBus` 通过 `MmioTarget` 抽象接口路由 MMIO：`Device`（功能）和 `DeviceModule`（cmodel）都实现该接口，因此两套模型复用同一条总线。`HostCore` 不持有内存容器，所有取指和数据访存都通过 `SystemBus`；`HostMemory` 归模型所有。`simulator/image/` 提供镜像解码，把原始 bin 或 ELF32 转成带加载地址的段，再由 `FunctionalModel::loadImage` 或 `Simulator::loadImage` 经总线写入 Host DRAM 并设置入口 PC。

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

- `HostMemory` 归模型所有，不嵌入 `HostCore`。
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

## 7. 功能时间模型（FunctionalModel）

本节描述功能黄金模型 `FunctionalModel` 的推进方式；`Simulator` 使用 7.1 的周期模型。


- 每执行一条 Host Core 指令，调用一次功能 `Device::tick()`。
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

### 7.1 cmodel 周期模型

功能黄金模型 `FunctionalModel` 保持逐指令校验能力。`Simulator` 是 `simulator/cmodel/` 下基于 SystemC 3.0 和 TLM-2.0 的周期级 cmodel 实现，与 `FunctionalModel` 共用 `functional/` 下的 `decoder` 语义、`host_ops` 指令语义和各 Engine 功能实现。

SystemC/TLM-2.0 结构（每个模块一个文件，`cmodel.cc` 只做装配）：

- `sc_clock` 提供 1 ns 周期、相位偏移 0.5 ns 的全局时钟。
- `cmodel/host_core_module.h/.cc`：`HostCoreModule`（`SC_THREAD`）通过 `tlm_utils::simple_initiator_socket` 发出取指和 Load/Store 的 TLM-2.0 blocking transport，按 Fetch → Execute → Memory 阶段等待对应周期。
- `cmodel/system_bus_module.h/.cc`：`SystemBusModule`（TLM target + initiator）把 DRAM 访问路由到 `dramSocket`、MMIO 路由到 `mmioSocket`；DRAM 目标被 DMA 占用时 Host 事务等待并累计 stall/contention，MMIO 独立目标不受影响。
- `cmodel/dram_module.h/.cc`：`DramModule`（TLM target）访问 `HostMemory`，按读写延迟累加 `sc_time`。
- `cmodel/mmio_module.h/.cc`：`MmioModule`（TLM target）转发到 `DeviceModule`，按 MMIO 延迟累加 `sc_time`。
- `cmodel/device_module.h/.cc`：`DeviceModule` 是敏感于 `clk.pos()` 的 `SC_METHOD`，每个时钟沿采样各 Engine 的 BUSY 状态并把单端口 SRAM 仲裁交给 `SramModule`。
- `cmodel/sram_module.h/.cc`：`SramModule` 建模单端口 SRAM 的固定优先级仲裁（Matrix > Vector > Scalar > DMA）与访问延迟（`sramAccessLatencyCycles` 的背靠背切换 turnaround）。
- 每个 Engine 都是独立的 `sc_module`，时序 FSM 在各自模块内：
  - `DmaModule`（`cmodel/dma_module.h/.cc`）：START → DRAM 事务 → SRAM 节拍相位机，FILL 跳过 DRAM 阶段，并报告 DRAM 占用以驱动 Host 仲裁等待。
  - `MatrixModule`（`cmodel/matrix_module.h/.cc`）：启动延迟 + 每个 MAC 的 `matrixMacCycles` 周期。
  - `VectorModule`（`cmodel/vector_module.h/.cc`）：启动延迟 + 每个元素的 `vectorElementCycles` 周期。
  - `ScalarModule`（`cmodel/scalar_module.h/.cc`）：仅获得 SRAM 端口时推进，每条指令 `scalarInstructionCycles` 周期。
  - 每个模块通过组合 `functional/` 下的功能类（`DmaEngine/MatrixEngine/VectorEngine/ScalarCore`）复用计算；时序复位只清 FSM 状态，不清功能 Engine 的 DONE/ERROR。
- 共享基础设施：`cmodel/tlm_util.h`（时钟周期、`BusExtension`、TLM 载荷辅助），`cmodel/runtime_state.h`（`CmodelContext` 装配上下文）。
- `Simulator` 用 `sc_pause()` 在 HALT/FAULT 时精确停在当前周期，并通过 `sc_start` 推进 `tick/runCycles/runUntilHalt`。
- 构建依赖 SystemC（`find_package(SystemCLanguage CONFIG REQUIRED)`，例如 `brew install systemc`）。所有 `Simulator` 实例共享同一个 SystemC 运行时，按顺序使用。

每个周期依次执行：

1. 采样 Host、DMA、Matrix、Vector、Scalar 的 BUSY 状态。
2. 单端口 SRAM 仲裁：BUSY 的 Matrix/Vector > Scalar > DMA；被 M/V 抢占总线的周期计入 `scalarStallCycles`。
3. Engine 时序推进：各 Engine 的 `DmaModule/MatrixModule/VectorModule/ScalarModule` 按各自 FSM 推进。START 后等待 `engineStartCycles`，之后 DMA 每拍占用 `dmaBeatCycles` 个 SRAM 周期并需要 `dramReadLatency`/`dramWriteLatency` 个 DRAM 事务周期，Matrix 每个 MAC 占用 `matrixMacCycles`，Vector 每个元素占用 `vectorElementCycles`，Scalar 每条指令占用 `scalarInstructionCycles`。
4. Host FSM 推进：取指（Fetch）→ 执行（Execute，`executeCycles`）→ 访存（Memory），Load/Store 返回 `NeedMemory` 后进入 Memory 阶段；HALT/FAULT 进入 Stopped。
5. SystemBus 仲裁：DRAM 目标固定优先级 DMA > Core Data > Core Instruction，同一事务完成前阻塞后续请求；MMIO 作为独立目标，与 DMA 的 DRAM 访问可以并行；写操作使用 `dramWriteLatency`，读操作使用 `dramReadLatency`/`mmioLatency`。

配置项（`simulator/cmodel/cmodel_types.h`）：

| 字段 | 含义 | 默认值 |
| --- | --- | --- |
| `executeCycles` | Host EX 阶段周期数，最小 1 | 1 |
| `dramReadLatency` | DRAM 读事务周期 | 4 |
| `dramWriteLatency` | DRAM 写事务周期 | 2 |
| `mmioLatency` | MMIO 读写事务周期 | 2 |
| `engineStartCycles` | Engine START 后到首次操作的周期 | 1 |
| `sramAccessLatencyCycles` | SRAM 背靠背切换使用者时的空闲延迟（turnaround） | 0 |
| `dmaBeatCycles` | DMA 每个 32 位字占用 SRAM 的周期，最小 1 | 1 |
| `matrixMacCycles` | Matrix 每个 MAC 周期，最小 1 | 1 |
| `vectorElementCycles` | Vector 每个元素周期，最小 1 | 1 |
| `scalarInstructionCycles` | Scalar 每条指令周期，最小 1 | 1 |

`SimulatorStats` 输出总周期、退休指令数、Host Fetch/Execute/Memory/MMIO 周期、Host stall 和 `busContentionCycles`、单端口 SRAM 占用周期及按使用者分解、各 Engine BUSY 周期和 Scalar stall 周期。相同初始状态和配置下结果与周期完全确定。

`Simulator` 提供 `setConfig/config`（配置类型 `SimulatorConfig`）、`loadProgramWords/loadImage`、`tick/runCycles/runUntilHalt`、`stats/resetStats`（统计类型 `SimulatorStats`）、`state/dram/sram/device`。功能校验使用 `FunctionalModel` 的逐指令接口 `step/run`。

## 8. Host/Scalar 程序与仿真器

仿真器看到两条指令流：

- Host Core：上传 kernel/输入、配置 Scalar Control、轮询完成、下载输出。
- Scalar Core：构造 descriptor、启动 M/V、轮询状态并 HALT。

前期不依赖编译器：测试直接把手写 Host 和 LR32S 机器码装入各自内存区域。M/V 只读取 descriptor，不接受逐字段配置。

命令行入口 `loongrisc_sim` 使用 `Simulator` 运行手写镜像：

- 原始小端 bin：默认加载到地址 0 并从 0 开始执行，可用 `--base/--entry` 覆盖。
- ELF32 小端可执行文件或共享对象：按 `PT_LOAD` 加载，`p_memsz` 超出文件部分补 0，入口取 `e_entry`。
- 支持 `--steps`（最多推进的全局周期数）、`--dram`、`--trace`、`--dump`；停在 HALT 时返回 0，并打印 PC 和寄存器。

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

当前实现输出以下记录（`FunctionalModel::run/step` 或 `Simulator::runUntilHalt/runCycles/tick` 打开 trace 时）：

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

C API 封装基于 SystemC/TLM-2.0 的 `Simulator`，通过 `simulator/capi/loongrisc_sim.h` 暴露 C ABI，供 Runtime 用例、测试平台和外部调试工具直接驱动仿真器。

接口分组：

- 生命周期：`lrSimCreate` / `lrSimDestroy`，可配置 Host DRAM 和 Device SRAM 容量。
- 镜像装载：`lrSimLoadImage` / `lrSimLoadImageFile` 识别原始小端 bin 和 ELF32，`lrSimLoadWords` 直接写入小端 32 位字。
- 执行：`lrSimRun` 运行到 HALT/FAULT、周期耗尽或超时；`lrSimStep` 推进一个全局时钟周期；`lrSimTick` 推进全局时钟指定周期。
- 状态查询：`lrSimGetState` 返回 PC、寄存器、Core 状态和最近一次 Fault；`lrSimGetRegister` / `lrSimSetRegister` 单独访问 GPR。
- 内存访问：`lrSimReadDram*` / `lrSimWriteDram*` 直接读写 Host DRAM；`lrSimReadSram*` / `lrSimWriteSram*` 直接读写 Device SRAM。
- 总线和 MMIO：`lrSimBusRead` / `lrSimBusWrite` 以 Host Core 数据主身份访问；`lrSimMmioRead32` / `lrSimMmioWrite32` 是 32 位 MMIO 便捷接口。
- Device 辅助：`lrSimDeviceReset` 写 Global RESET；`lrSimDmaCopyToSram` / `lrSimDmaCopyFromSram` / `lrSimDmaFillSram` 配置 DMA MMIO、启动并按 cmodel 周期推进到 DONE/ERROR。

Runtime 用例可以在 Host 上编译运行，用 `lrSimMmio*` 模拟 volatile MMIO 后端；也可以用 `lrSimLoadImageFile` 加载 Host ELF/bin 后直接执行。所有 `Simulator` 实例共享同一个 SystemC 运行时，同一进程内请顺序创建和使用 `lrSim` 实例。
