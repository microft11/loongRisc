# LoongRisc 异构 SoC 硬件架构规范

## 1. 已确定的架构

第一版采用 **Host Core + Device Scalar Core + 固定功能 Engine**：

- Host Core 运行用户程序和 Host Runtime。
- Host DRAM 是 Core 外部的系统主存。
- Host Core 通过 DMA 上传 Device kernel、输入和常量。
- Device Scalar Core 执行 LR32S kernel，在 SRAM 中构造 M/V descriptor。
- Matrix/Vector Engine 从 SRAM 读取 descriptor 和数据。
- Host Core 只启动 DMA 和 Scalar Core；Scalar Core 启动 M/V。
- 所有操作阻塞串行执行，不含 Command Processor 或 Command Buffer。

```mermaid
flowchart LR
    Core[LoongRisc Host Core] --> Bus[System Bus]
    Bus --> Dram[Host DRAM]
    Bus --> Global[Global MMIO]
    Bus --> DmaRegs[DMA MMIO]
    Bus --> ScalarRegs[Scalar Control MMIO]
    Dma[Dma Engine] <--> Dram
    Dma <--> Sram[Device SRAM]
    Scalar[Device Scalar Core] <--> Sram
    Scalar --> MatrixRegs[Matrix Local MMIO]
    Scalar --> VectorRegs[Vector Local MMIO]
    Matrix[Matrix Engine] <--> Sram
    Vector[Vector Engine] <--> Sram
    DmaRegs --> Dma
    ScalarRegs --> Scalar
    MatrixRegs --> Matrix
    VectorRegs --> Vector
```

## 2. LoongRisc Host Core 的角色

Host Core 是系统管理面。

Core 内部包括：

- 32 个通用寄存器、独立 PC、ALU
- 指令译码和执行流水线
- Load/Store Unit
- System Bus Master 接口
- RUNNING/HALTED/FAULT 状态与诊断寄存器
- 可选 cache（第一版不实现）

Core 负责：

1. 运行普通 C 程序与 Runtime。
2. 计算 shape、地址和 SRAM 分配。
3. 通过 DMA 上传 Device kernel 和输入。
4. 配置并启动 Device Scalar Core。
5. 轮询 Scalar Core 状态。
6. Scalar 完成后通过 DMA 下载输出。
7. 读取错误并决定恢复策略。

Core 不负责：

- 逐元素执行 BMM/Vector 运算。
- 通过普通 Load/Store 访问 Device SRAM。
- 在 CPU 循环中复制 H2D/D2H 数据。
- Scalar Core BUSY 时直接配置 Matrix/Vector。

### 2.1 Device Scalar Core

Scalar Core 是 Device 内控制面：

- 实现 `LR32S 1.0`。
- 从 Device SRAM 取指和读写标量数据。
- 构造 M/V descriptor。
- 通过本地 MMIO 启动 Matrix/Vector。
- 不访问 Host DRAM 和 DMA。

完整规范见 `docs/device/scalar-core-spec.md`。

## 3. Host DRAM 与 SystemBus

Host DRAM 是 Core 外部的 HostMemory。规范源文件：

- `docs/memory/host-dram-spec.md`
- `docs/memory/system-bus-spec.md`

第一版固定为：

- 参考容量 `16 MiB`，从地址 0 连续映射，复位清零。
- 只支持 1/2/4 字节访问，不模拟 DDR 时序。
- Core 取指、Core Load/Store 和 DMA 是仅有的访问来源。
- DMA 优先级高于 Core，且 Core 的 MMIO 轮询不能阻塞 DMA 的 DRAM 访问。

## 4. Device SRAM、Descriptor 与 MMIO 状态

独立规范：

- `docs/memory/device-sram-spec.md`
- `docs/device/mmio-status-spec.md`
- `docs/device/descriptor-spec.md`
- `docs/device/scalar-core-spec.md`

第一版固定为：

- Device SRAM 参考容量 64 KiB，单端口，Host Core 不可直接访问。
- Scalar 代码、栈、数据和 descriptor 共用 SRAM。
- MMIO 只接受对齐字访问。
- Scalar/M/V 使用统一的 IDLE、BUSY、DONE、ERROR 状态。
- 完成通知只有轮询，没有中断和命令队列。

## 5. DMA、Vector 与 Matrix

三个 Engine 的能力、寄存器和 Core 调用序列分别见：

- `docs/device/dma-engine-spec.md`
- `docs/device/vector-engine-spec.md`
- `docs/device/matrix-engine-spec.md`

它们都不增加机器指令。Host Core 配置 DMA；Scalar Core 通过 descriptor 配置 M/V。

## 6. MMIO Engine 通用行为

通用状态机、START/CLEAR 和错误码以 `docs/device/mmio-status-spec.md` 为准。

BUSY 时写配置或 CLEAR 被忽略；非法 START 进入 ERROR，不会让 Core 进入 FAULT。

## 7. 一次 `relu(A @ B)` 的硬件流程

1. Host Core 用 DMA 上传 Scalar kernel、A 和 B。
2. Host Core 配置 Scalar ENTRY/STACK/ARG 并 START。
3. Scalar kernel 在 SRAM 构造 Matrix descriptor，启动 BMM。
4. Scalar kernel 构造 Vector descriptor，启动 Requant/ReLU。
5. Scalar kernel 执行 HALT，Host 观察到 DONE。
6. Host Core 用 DMA D2H 下载 C。
7. Host Core 继续执行用户程序。

这里存在真正的 Device scalar kernel，但 Matrix/Vector 仍是固定功能 Engine，不执行通用指令。

## 8. 一致性

第一版约束：

- Host DRAM 无 cache。
- MMIO 强序、不可缓存。
- Host/Scalar Core 按程序顺序完成配置或 descriptor 写后再写 START。
- Engine DONE 表示它对 SRAM/DRAM 的写入已经完成。

未来加入 cache 后：

- H2D 前写回 Host 输入 cache。
- D2H 后使 Host 输出 cache 失效。
- trigger 与状态读取周围加入 `FENCE`。

## 9. 错误与复位

错误来源：

- Host/SRAM 越界
- 地址或长度未对齐
- 非法 shape/type/op
- BUSY 时重复 START
- 算术范围不满足约束

Engine 或 Scalar Core 在错误时停止、置 ERROR。Global RESET 将 Scalar/M/V/DMA 恢复 IDLE，但不清 SRAM。

## 10. 第一版不实现

- Command Processor / Command Buffer
- submission、队列和异步执行
- 中断
- 多 Engine 并行
- cache / IOMMU
- FP16、逐通道量化
- SRAM bank 与 cycle-accurate 性能

这些功能只能在 MMIO 阻塞模型验证稳定后逐步加入。
