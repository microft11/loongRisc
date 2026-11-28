# LoongRisc 异构系统开发计划

## 1. 总体策略

按照“先软件黄金模型，再 Runtime/编译器，最后 RTL”的顺序推进：

1. 仿真器验证 Core、总线、MMIO 和算子语义。
2. 手写 LoongRisc 程序验证完整硬件控制流程。
3. Runtime 先用 volatile MMIO 实现。
4. 编译器 builtin 替换 Runtime 内部实现。
5. RTL 对照仿真器逐模块实现。

第一版固定采用阻塞执行，不提前引入异步队列、Command Buffer 或中断。

## 2. Phase 0：规范冻结

交付：

- `LR-ACC-MMIO 1.0` 地址和寄存器表。
- DMA/Matrix/Vector 数值语义。
- Runtime API。
- 仿真器模块边界。

验收：

- ISA、硬件、Runtime、编译器、仿真器文档使用相同地址和字段。
- 文档中不存在 v1 Command Processor/Command Buffer 路径。

## 3. Phase 1：Core ISA 基线

任务：

- 将寄存器文件升级为 32 GPR，PC 独立，移除 Z/N 标志。
- 实现 `LR32I 1.1` 全部指令：
  - 基础 ALU、SLT/SLTU。
  - 立即数比较和移位、AUIPC。
  - Byte/Halfword/Word 访存。
  - 有符号/无符号分支。
  - FENCE/ECALL/EBREAK/HALT。
- 实现 RUNNING/HALTED/FAULT 状态和诊断原因。
- 首版建议实现完整 `LR32MUL`；`LR32DIV` 可后续补齐。

验收：

- 每条核心指令至少一个正常测试和一个边界测试。
- 未对齐、越界、非法指令进入正确 FAULT，且不提交副作用。
- ABI 使用 `r30=sp`、`r31=lr`，JAL/RET 路径测试通过。
- `ctest` 全部通过。

## 4. Phase 2：系统总线与外置 Host DRAM

任务：

- 按 `docs/memory/host-dram-spec.md` 实现 16 MiB 外置 Host DRAM。
- 按 `docs/memory/system-bus-spec.md` 实现 Core/DMA 双主设备和 MMIO 路由。
- 把 `CpuState::memory` 移出 Core，保持原有程序加载和核心指令测试不退化。

建议目录：

```text
sim/
  core/
  bus/
  memory/
  device/
```

验收：

- Core 可通过 Bus 正常取指和 `LW/SW`。
- 非法地址产生确定性 BusError。
- 单元测试证明 HostMemory 不属于 CpuCore 内部。

## 5. Phase 3：Device 框架与 SRAM

任务：

- 按 `docs/memory/device-sram-spec.md` 实现 64 KiB 单端口 SRAM。
- 按 `docs/device/mmio-status-spec.md` 实现 Global MMIO 和 Engine 状态机。
- 保证 Core 普通访存不能直达 SRAM。

验收：

- Core 可通过 `LW` 读取版本和 SRAM 容量。
- START/CLEAR 与错误状态转换测试通过。
- Core 普通访存不能直达 SRAM。

## 6. Phase 4：DMA Engine

实现顺序以 `docs/device/dma-engine-spec.md` 为准：

1. `DMA_FILL`
2. `DMA_H2D`
3. `DMA_D2H`

任务：

- DMA 作为第二个 HostMemory 访问者。
- 每 tick 搬一个 32 位字。
- 实现地址、长度、越界和重复 START 检查。

验收：

- 直接 MMIO 测试可完成 H2D/D2H 往返。
- 手写 LoongRisc `SW/LW/BEQ` 程序可配置并等待 DMA。
- 错误不会破坏 MMIO 之外的状态。

## 7. Phase 5：Vector Engine

实现顺序以 `docs/device/vector-engine-spec.md` 为准：

1. RELU
2. ADD/MAX
3. MUL
4. REQUANT

任务：

- 单 lane、逐元素推进。
- INT8 饱和。
- INT32→INT8 requant 使用 64 位中间值。

验收：

- 每个 op 覆盖 INT8/INT32 合法组合。
- 覆盖饱和、原地 RELU、越界和重叠错误。

## 8. Phase 6：Matrix Engine

实现顺序以 `docs/device/matrix-engine-spec.md` 为准：

1. `batch=1`、INT32 输出 BMM。
2. 多 batch 与 stride。
3. INT8 requant 输出。

任务：

- 四重循环参考实现。
- 每 tick 一个 MAC 或确定性的简化功能执行。
- 检查 shape、SRAM 范围和输入输出重叠。

验收：

- 与 CPU 参考矩阵乘结果逐元素一致。
- 覆盖 zero point、requant、饱和和错误路径。

## 9. Phase 7：端到端仿真程序

固定工作负载：

`H2D(A) -> H2D(B) -> BMM(INT32) -> REQUANT -> RELU -> D2H(C)`

实现两种测试入口：

1. 测试代码直接调用 MMIO 接口。
2. 手写 LoongRisc 机器码执行 MMIO `SW/LW/BEQ`。

验收：

- 两条路径得到完全相同的 SRAM 中间值和 Host 输出。
- trace 能显示 Core 指令、Bus 路由、MMIO 写入和 Engine 状态。

## 10. Phase 8：Runtime

阶段 A：

- 使用 volatile MMIO 实现 `lrDmaH2D/lrBmm/lrVector*/lrDmaD2H`。
- 在 Host 环境或交叉编译环境中验证 API 和寄存器写入序列。

阶段 B：

- 增加 SRAM bump allocator。
- 增加统一错误映射。
- 使用同一端到端工作负载。

验收：

- 用户代码不直接写 MMIO。
- Runtime 产生的行为与手写 MMIO 黄金测试一致。

## 11. Phase 9：编译器 builtin

任务：

- Clang 注册 DMA/Matrix/Vector builtin。
- Lower 到目标 intrinsic。
- LoongRisc 后端展开成 MMIO 配置、trigger、polling。
- 保证 volatile 和内存副作用。

验收：

- builtin 汇编与 Runtime volatile MMIO 版本等价。
- 用户 API 不变，只切换 Runtime 内部实现。
- 编译输出可在仿真器运行端到端案例。

## 12. Phase 10：RTL

按仿真器模块顺序实现：

1. MMIO/Global 状态
2. SRAM
3. DMA
4. Vector
5. Matrix
6. 总线集成

每个 RTL 模块必须对照同一组仿真器测试向量，不先做性能优化。

## 13. 暂缓功能

以下功能放到 v1 全链路跑通之后：

- cache 与 `FENCE`
- 中断和非阻塞 API
- 多 Engine 并行
- Command Buffer / Command Processor
- FP16、逐通道量化
- 多 bank SRAM、systolic array、性能计数器

Command Buffer 模型作为未来 `LR-ACC-CMD 2.0`，不得反向增加 v1 实现复杂度。
