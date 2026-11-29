# LoongRisc 仿真器规范

本仓库用于实现 LoongRisc 仿真器。本文件定义仿真器行为和模块边界。

## 1. 目标

- 按 ISA 语义正确执行 LoongRisc 程序
- 提供可重复、可调试的确定性运行行为
- 为异构加速器模型预留清晰扩展接口

## 2. 核心模块

- **Decoder（解码器）**：将 32 位指令拆分为 opcode 与字段
- **CPU State（CPU 状态）**：维护 `r0-r15`、`PC`、`SR` 与存储接口
- **Executor（执行器）**：按语义更新寄存器、内存与控制流
- **Memory（内存）**：字节编址、字对齐读写校验
- **Control Flow（控制流）**：分支/跳转目标计算与 PC 更新
- **Device（异构设备）**：Command Processor、DMA、Device SRAM、Matrix/Vector 参考模型
- **Trace/Debug（可选）**：单步日志、寄存器快照、内存观测

## 3. 架构状态规则

- `r0` 恒为 0，写入无效
- 非控制流指令默认 `PC += 4`
- ISA 标注“更新标志位”的指令需更新 `SR.Z`/`SR.N`
- 对齐错误（`LW`/`SW` 非 4 字节对齐）策略需明确：
  - 建议默认行为：抛出异常并输出清晰诊断

## 4. 解码要求

- 支持 R/I/J 三种格式（见 `docs/isa/isa-spec.md`）
- `opcode=0x00`、`opcode=0x08` 与 `opcode=0x10` 必须按 `funct` 二级分发
- 解码表与 `docs/isa/encoding-table.md` 保持一致

## 5. 执行语义要求

- 算术/逻辑运算按 32 位回绕处理
- 分支位移计算：`sext(imm16) << 2`
- J 格式目标地址按高位拼接规则生成
- `JAL` 先写 `r14=PC+4` 再跳转
- `JR`/`JALR` 使用寄存器值作为绝对地址

## 6. 内存与地址空间

- 32 位统一字节编址
- `LW/SW` 必须 4 字节对齐
- `0xFFFF0000-0xFFFFFFFF` MMIO 区域建议通过设备回调实现

## 7. 异构扩展模型

仿真器按 ISA v2.0 区分 Host Memory 与 Device SRAM，并建立一个独立 `Device` 对象：

- `CommandProcessor`：取命令、校验、顺序分发
- `DmaEngine`：H2D、D2H、FILL
- `MatrixEngine`：INT8 BMM、INT32/INT8 输出
- `VectorEngine`：ADD/MUL/MAX/RELU/REQUANT
- `DeviceSram`：独立字节数组，参考容量 64 KiB
- `DeviceStatus`：submission、命令索引、状态与错误

### 7.1 时间模型

- CPU 每执行一条 Host 指令后调用一次 `Device::tick()`。
- 每个 tick 最多完成一条 Device Command；第一版不做 cycle-accurate MAC/DMA 周期建模。
- `ACC_SUBMIT` 仅入队并返回，不能在该指令内完成全部任务。
- `ACC_WAIT` 阻塞 CPU，但继续调用 `Device::tick()`，直到目标 submission 完成或错误。
- `ACC_POLL` 读取当前状态；返回 DONE 时建立 acquire 可见性。
- 相同命令流和初始内存必须得到完全确定的结果。

### 7.2 Host/Device 内存

- Host Memory 继续使用现有 `Memory`。
- Device SRAM 使用独立存储对象，不允许 CPU 普通 `LW/SW` 直接访问。
- DMA 是两个地址空间之间唯一的数据通路。
- 命令包与描述符从 Host Memory 读取；设备计算数据只从 SRAM 读取。

### 7.3 命令执行

Command Processor 必须：

1. 按 ISA §7.3 解析固定 32 字节命令。
2. 校验版本、长度、描述符和保留位。
3. 调用相应 engine。
4. 成功后递增命令索引；失败后立即终止 submission。
5. 保存错误码和 `userTag`。

Matrix/Vector 算术须严格匹配 ISA 定义，包括 INT8 饱和、64 位 requant 中间值与 SRAM 重叠检查。

### 7.4 MMIO

`0xFFFF0000-0xFFFFFFFF` 通过设备回调处理。至少实现硬件架构文档列出的基础寄存器。Host 控制指令与等价 MMIO 序列必须操作同一个 `DeviceStatus`，避免出现两套状态。

### 7.5 前期命令流调试入口

前期仿真器不依赖编译器和 Runtime。测试直接构造 `docs/runtime/runtime-spec.md` §12 中的命令流：

- Host Memory 装入输入张量、描述符和 32 字节命令包。
- 提供 `runCommands(hostAddr, count)`，按顺序执行命令并在每条命令后停下来。
- 同时保留 `ACC_SUBMIT/ACC_WAIT` 路径；两条路径必须得到相同的 SRAM 和 Host 输出。
- trace 至少打印命令索引、opcode、`userTag`、SRAM 写入范围和错误码。

`relu(A @ B)` 的第一份集成测试固定为：

`DMA_H2D(A) -> DMA_H2D(B) -> M_BMM -> V_RELU -> DMA_D2H(C)`

## 8. 测试策略

- 单元测试：
  - 字段提取与解码分发表
  - ALU 运算语义
  - 分支/跳转目标计算
  - 对齐异常处理
- 集成测试：
  - 手写短程序执行
  - 函数调用与返回路径
  - `ACC_SUBMIT -> POLL/WAIT` 状态变化
  - `DMA_H2D -> M_BMM -> V_RELU -> DMA_D2H`
  - SRAM 越界、非法 descriptor、错误后停止
  - Host 控制指令与 MMIO 路径结果一致
- 差分测试（后续）：
  - 与参考解释器比较随机指令流结果

## 9. 里程碑

- **M1**：核心整数 ISA（`ADD` 到 `JALR`、`LW/SW`）
- **M2**：汇编/反汇编与执行跟踪
- **M3**：Host 控制指令、Command Processor、Device SRAM
- **M4**：DMA 与 Vector Engine
- **M5**：Matrix BMM 与 requant
- **M6**：程序加载器、MMIO 与更完整调试能力
