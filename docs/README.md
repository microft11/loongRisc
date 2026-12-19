# LoongRisc 规范总览

本仓库聚焦 LoongRisc 仿真器实现。为便于维护，规范按职责拆分：

- `docs/isa/isa-spec.md`：ISA 架构与行为规范
- `docs/isa/encoding-table.md`：指令编码总表
- `docs/compiler/compiler-spec.md`：编译器与后端规范
- `docs/compiler/llvm-plan.md`：LLVM 精简、builtin 前端与后端实现计划
- `docs/simulator/simulator-spec.md`：仿真器设计与实现规范
- `docs/memory/host-dram-spec.md`：Host DRAM 能力与交互规范
- `docs/memory/system-bus-spec.md`：SystemBus 能力与约束
- `docs/memory/device-sram-spec.md`：Device SRAM 能力与约束
- `docs/device/mmio-status-spec.md`：MMIO 状态框架规范
- `docs/device/scalar-core-spec.md`：Device Scalar Core 与 LR32S 规范
- `docs/device/descriptor-spec.md`：Matrix/Vector descriptor 规范
- `docs/device/dma-engine-spec.md`：DMA Engine 规范
- `docs/device/vector-engine-spec.md`：Vector Engine 规范
- `docs/device/matrix-engine-spec.md`：Matrix Engine 规范
- `docs/hardware/hardware-architecture.md`：异构设备硬件架构规范
- `docs/runtime/runtime-spec.md`：异构 Runtime API 与 ABI 规范
- `docs/programming/cuda-style-impl-spec.md`：CUDA 风格 Runtime 与编译器实现能力规范
- `docs/development/development-plan.md`：分阶段开发计划与验收标准

## 版本信息

- Core ISA：`LR32I 1.1`
- Device Scalar ISA：`LR32S 1.0`
- 乘法扩展：`LR32MUL 1.0`（可选）
- 除法扩展：`LR32DIV 1.0`（可选）
- 异构平台版本：`LR-ACC-MMIO 1.0`
- 最后更新：`2026-11-28`
- 作者：`longshuo`

约定：行为变更先更新规范，再更新实现代码。

当前异构平台采用 MMIO 直驱模型：LoongRisc Host Core 通过普通 `LW/SW` 配置 DMA、Matrix 和 Vector Engine，写 trigger 并阻塞轮询状态。Host DRAM 位于 Core 外部，Device SRAM 只供加速器侧访问。

Command Buffer 与 Command Processor 作为未来 `LR-ACC-CMD 2.0` 扩展。
