# LoongRisc 仿真器规范

## 1. 目标

- 正确执行 LoongRisc Core ISA。
- 建模外置 Host DRAM、System Bus 和 MMIO。
- 建模 DMA、Device SRAM、Scalar Core、Matrix/Vector Engine。
- 为后续 RTL 提供确定性的功能黄金模型。

第一版是 functional simulator，不模拟精确周期。

## 2. 系统对象

```cpp
class System {
    HostCore hostCore;
    SystemBus bus;
    HostMemory dram;
    AcceleratorDevice device;
};

class AcceleratorDevice {
    DeviceSram sram;
    DmaEngine dma;
    ScalarCore scalar;
    MatrixEngine matrix;
    VectorEngine vector;
};
```

当前 `CpuState::memory` 只是启动阶段实现，异构建模时应拆为 `HostCore -> SystemBus -> HostMemory/MMIO`，避免把 DRAM 误认为 Host Core 内部状态。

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

## 8. Host/Scalar 程序与仿真器

仿真器看到两条指令流：

- Host Core：上传 kernel/输入、配置 Scalar Control、轮询完成、下载输出。
- Scalar Core：构造 descriptor、启动 M/V、轮询状态并 HALT。

前期不依赖编译器：测试直接把手写 Host 和 LR32S 机器码装入各自内存区域。M/V 只读取 descriptor，不接受逐字段配置。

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

建议至少输出：

- Host/Scalar Core：PC、raw instruction、decode、寄存器写回。
- Bus：地址、读写、目标 Slave。
- MMIO：寄存器名和值。
- Engine：IDLE/BUSY/DONE/ERROR 转换。
- Descriptor：地址、头部与校验结果。
- DMA：Host/SRAM 范围。
- Matrix/Vector：shape、dtype、输入输出 SRAM 范围。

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
