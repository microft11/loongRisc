# LoongRisc 异构 SoC 硬件架构规范

## 1. 已确定的架构

第一版采用 **LoongRisc Host Core + MMIO 直驱固定功能加速器**：

- Host Core 运行用户程序、Runtime 和 builtin 降级结果。
- Host DRAM 是 Core 外部的系统主存。
- DMA 在 Host DRAM 与 Device SRAM 间搬运。
- Matrix/Vector Engine 只访问 Device SRAM。
- Core 通过 MMIO 配置 Engine、写 trigger、轮询状态。
- 所有操作阻塞执行，不含 Command Processor 或 Command Buffer。

```mermaid
flowchart LR
    Core[LoongRisc Host Core] --> Bus[System Bus]
    Bus --> Dram[Host DRAM]
    Bus --> Global[Global MMIO]
    Bus --> DmaRegs[DMA MMIO]
    Bus --> MatrixRegs[Matrix MMIO]
    Bus --> VectorRegs[Vector MMIO]
    Dma[Dma Engine] <--> Dram
    Dma <--> Sram[Device SRAM]
    Matrix[Matrix Engine] <--> Sram
    Vector[Vector Engine] <--> Sram
    DmaRegs --> Dma
    MatrixRegs --> Matrix
    VectorRegs --> Vector
```

## 2. LoongRisc Host Core 的角色

Core 是控制面，不是 Matrix/Vector 数据面。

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
3. 通过 `SW` 配置 DMA/Matrix/Vector 寄存器。
4. 写 `CONTROL.START`。
5. 通过 `LW STATUS` 阻塞轮询。
6. 按软件顺序启动下一个模块。
7. 读取 ERROR 并决定恢复策略。

Core 不负责：

- 逐元素执行 BMM/Vector 运算。
- 通过普通 Load/Store 访问 Device SRAM。
- 在 CPU 循环中复制 H2D/D2H 数据。

删除 Command Processor 后，Core 本身就是系统调度器。

## 3. Host DRAM 与 SystemBus

Host DRAM 是 Core 外部的 HostMemory。规范源文件：

- `docs/memory/host-dram-spec.md`
- `docs/memory/system-bus-spec.md`

第一版固定为：

- 参考容量 `16 MiB`，从地址 0 连续映射，复位清零。
- 只支持 1/2/4 字节访问，不模拟 DDR 时序。
- Core 取指、Core Load/Store 和 DMA 是仅有的访问来源。
- DMA 优先级高于 Core，且 Core 的 MMIO 轮询不能阻塞 DMA 的 DRAM 访问。

## 5. Device SRAM 与 MMIO 状态

独立规范：

- `docs/memory/device-sram-spec.md`
- `docs/device/mmio-status-spec.md`

第一版固定为：

- Device SRAM 参考容量 64 KiB，单端口，Core 不可直接访问。
- MMIO 只接受对齐字访问。
- Engine 使用统一的 IDLE、BUSY、DONE、ERROR 状态。
- 完成通知只有轮询，没有中断和命令队列。

## 6. DMA、Vector 与 Matrix

三个 Engine 的能力、寄存器和 Core 调用序列分别见：

- `docs/device/dma-engine-spec.md`
- `docs/device/vector-engine-spec.md`
- `docs/device/matrix-engine-spec.md`

它们都不增加 Core 指令。Core 用普通 `SW` 写配置和 `START`，用 `LW/BEQ` 等待 `DONE`。

## 9. MMIO Engine 通用行为

通用状态机、START/CLEAR 和错误码以 `docs/device/mmio-status-spec.md` 为准。

BUSY 时写配置或 CLEAR 被忽略；非法 START 进入 ERROR，不会让 Core 进入 FAULT。

## 10. 一次 `relu(A @ B)` 的硬件流程

1. Core 调用 `lrDmaH2D(A)`，配置 DMA，轮询到 DONE。
2. Core 调用 `lrDmaH2D(B)`，再次阻塞。
3. Core 调用 `lrBmm`，配置 Matrix Engine，轮询到 DONE。
4. 若 BMM 输出 INT32，Core 调用 Vector Requant。
5. Core 调用 Vector ReLU。
6. Core 调用 `lrDmaD2H(C)`，把结果搬回 Host DRAM。
7. Core 继续执行用户代码。

这里没有设备端 kernel，也没有设备命令流。所谓 BMM “kernel”是 Matrix Engine 的固定硬件能力。

## 11. 一致性

第一版约束：

- Host DRAM 无 cache。
- MMIO 强序、不可缓存。
- Core 按程序顺序完成配置写后再写 START。
- Engine DONE 表示它对 SRAM/DRAM 的写入已经完成。

未来加入 cache 后：

- H2D 前写回 Host 输入 cache。
- D2H 后使 Host 输出 cache 失效。
- trigger 与状态读取周围加入 `FENCE`。

## 12. 错误与复位

错误来源：

- Host/SRAM 越界
- 地址或长度未对齐
- 非法 shape/type/op
- BUSY 时重复 START
- 算术范围不满足约束

Engine 在错误时停止、置 ERROR，不自动修改其它 Engine。Global RESET 将全部 Engine 和寄存器恢复 IDLE。

## 13. 第一版不实现

- Command Processor / Command Buffer
- submission、队列和异步执行
- 中断
- 多 Engine 并行
- cache / IOMMU
- Device Core 与 Device ISA
- FP16、逐通道量化
- SRAM bank 与 cycle-accurate 性能

这些功能只能在 MMIO 阻塞模型验证稳定后逐步加入。
