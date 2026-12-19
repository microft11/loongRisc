# LoongRisc LLVM 精简与编译器实现计划

- 状态：执行基线（v0.1）
- 日期：2026-12-19
- 上游基线：`llvmorg-17.0.6`
- 关联规范：`docs/compiler/compiler-spec.md`、`docs/programming/cuda-style-impl-spec.md`、`docs/isa/isa-spec.md`、`docs/device/scalar-core-spec.md`
- 定位：本文件是编译器方向的总路线；行为约束仍以各规范为准。

## 1. 目标与非目标

### 1.1 目标

采用“先把 LLVM 删到只剩通用骨架，再亲手长出一个后端”的方式学习并落地 LoongRisc 编译器：

1. 得到一个结构清晰、可独立构建、可运行测试的精简 LLVM 工作树，只保留 IR、分析/优化、通用 CodeGen、MC、Support、TableGen 和少量工具。
2. 在精简树上实现 LoongRisc 双目标：
   - Host 目标 `LR32I 1.1`：32 GPR，生成 Host 程序。
   - Device 目标 `LR32S 1.0`：16 GPR，生成 Scalar kernel 镜像。
3. 实现小型 C 子集前端，负责 builtin 声明与语义检查、`__global__/__device__/__host__`、`<<<1,1>>>` 降级、指针地址空间检查和 LLVM IR 生成。
4. 实现 builtin 的后端转换：目标 intrinsic -> `FENCE`、volatile MMIO 配置/轮询、错误处理和 `HALT`，并保证外部副作用不被优化破坏。
5. 生成的 Host ELF/二进制和 Device kernel 镜像能够进入现有仿真器，跑通固定端到端负载。

### 1.2 v1 非目标

- 完整 C/C++ 前端、Clang 集成、异常、RTTI、虚函数、模板。
- 浮点、原子、向量 ISA、cache 管理、调试信息生成（前端暂不产生 debug info）。
- JIT/`lli`、LTO/PGO、Sanitizer、LLD、GlobalISel、FastISel。
- LoongRisc 以外的任何后端。
- 异步 launch、Command Buffer/Command Processor、多 Engine 并行。

## 2. 关键决策

| 主题 | 决策 | 理由 |
| --- | --- | --- |
| 上游基线 | LLVM `17.0.6` | 只有 opaque pointer 和 New Pass Manager 一条路径，C++17 与本仓库一致，主机平台支持完整，适合作为最小认知基线 |
| 精简原则 | 按组件/目录整块删除，不重写通用核心 | 保留 LLVM 的 IR、Pass、CodeGen 框架，降低学习噪声和维护成本 |
| 前端路线 | 自研小型 C 子集前端，不把 Clang 放进精简树 | Clang 体量远大于 LLVM 核心；builtin、launch 和地址空间检查正是本项目的学习重点 |
| builtin 分层 | 前端只产出目标 intrinsic；后端专用 IR Pass 展开为 MMIO/FENCE/轮询/`HALT` | MMIO 地址、寄存器偏移和指令序列不进入前端；便于 `opt` 测试和保持副作用 |
| 指令选择 | 先做 SelectionDAG，不做 GlobalISel/FastISel | 一条路径足够跑通全链路，后续再按需扩展 |
| 代码组织 | 精简 LLVM 工作树与主仓库分离 | 避免巨型上游源码进入 `loongRisc` 主仓库；自研前端、驱动和链接器放主仓库 |
| 链接产物 | `llc`/`llvm-mc` 产出 ELF32，自研最小链接器产出 ELF/raw bin | v1 不移植 LLD；最小链接器同时便于学习重定位和布局 |

### 2.1 为什么选 LLVM 17.0.6

截至 2026-12，LLVM 当前最新版本为 23.x。学习目标不需要追新，比较后选择 17.0.6：

| 版本 | 特点 | 结论 |
| --- | --- | --- |
| 14.0.6 | typed pointer 与 legacy PM 仍在；年代较早，在新 macOS/Clang 上构建风险更高 | 不选 |
| 15.x / 16.x | opaque pointer 已默认，但 typed pointer 和 legacy PM 仍有兼容路径 | 不选，双轨代码增加阅读负担 |
| 17.0.6 | 仅 opaque pointer、仅 New PM、C++17；17.x 最后补丁版；官方提供 arm64 macOS 构建，主机支持明确 | 选为基线 |
| 18.1.8 | 与 17 接近且更新 | 备选；仅当 17.0.6 在当前工具链上无法通过基线构建时切换 |
| 23.1.7 | 当前最新，代码和新特性最多 | 学习阶段不选 |

> 需要先验证：当前机器是 Apple Silicon + Apple Clang 17 + CMake 4.3。若 17.0.6 的 CMake 配置与 CMake 4.x 不兼容，优先使用兼容的 CMake 3.x 或 policy 选项，不先改上游代码；仍失败再评估 18.1.8。

## 3. 工作区与构建

### 3.1 建议目录

```text
loongRisc/
├── docs/compiler/llvm-plan.md     # 本计划
├── compiler/
│   ├── llvm/                      # 精简后的 LLVM 17.0.6 工作树（独立 git 仓库，建议由主仓库 .gitignore 排除）
│   └── loongrisc/                 # 自研前端、驱动、最小链接器、编译器 runtime、测试
├── build/llvm/                    # LLVM 独立构建目录（已被主仓库忽略）
└── build/                         # 现有仿真器构建目录
```

- `compiler/llvm/` 保留自己的 git 提交历史，便于区分“上游原样”“精简提交”“LoongRisc 目标提交”。
- 自研前端 `loongrisc-fe`、驱动 `loongrisc-cc`、最小链接器 `loongrisc-ld` 和编译器 runtime 放在 `compiler/loongrisc/`，通过 LLVM C++ 库链接精简核心。
- `llvm/lib/Target/LoongRisc/` 直接放在 LLVM 工作树内，按上游 target 的惯例开发。

### 3.2 拉取上游与基线构建

```bash
mkdir -p compiler
git clone --depth 1 --branch llvmorg-17.0.6 \
  https://github.com/llvm/llvm-project.git compiler/llvm
git -C compiler/llvm switch -c loongrisc/main

cmake -S compiler/llvm/llvm -B build/llvm \
  -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_ENABLE_ASSERTIONS=ON \
  -DLLVM_TARGETS_TO_BUILD="" \
  -DLLVM_ENABLE_PROJECTS="" \
  -DLLVM_INCLUDE_TESTS=ON \
  -DLLVM_INCLUDE_EXAMPLES=OFF \
  -DLLVM_INCLUDE_BENCHMARKS=OFF \
  -DLLVM_BUILD_LLVM_DYLIB=OFF \
  -DLLVM_ENABLE_ZLIB=OFF \
  -DLLVM_ENABLE_ZSTD=OFF \
  -DLLVM_ENABLE_TERMINFO=OFF
```

- 空目标列表用于证明通用核心可独立工作；如果 17.0.6 的 CMake 不接受空列表，则先加入最小 `LoongRisc` 目标骨架，再删除其他后端。
- 基线阶段只构建 `llvm-as`、`llvm-dis`、`opt`（以及 `llvm-tblgen`、`FileCheck`）；`llc` 在 M2 目标骨架就绪后加入构建。

## 4. LLVM 精简清单

### 4.1 删除范围

- 顶层子项目：`clang`、`clang-tools-extra`、`lld`、`lldb`、`compiler-rt`、`libcxx`、`libcxxabi`、`libunwind`、`libc`、`openmp`、`polly`、`mlir`、`flang`、`bolt`、`libclc`、`pstl`、`offload`、`cross-project-tests`、`third-party`、`runtimes` 等。
- 后端：`llvm/lib/Target/*` 下所有现有 target 子目录，只保留 `llvm/lib/Target` 根下的通用 `Target/TargetMachine/TargetLowering/SelectionDAG/TargetSubtargetInfo` 等基础设施，后续加入 `LoongRisc`。
- 执行引擎：`llvm/lib/ExecutionEngine`（MCJIT/ORC/Interpreter）及依赖工具 `lli`、`llvm-jitlink`。
- 工具与示例：`llvm/examples`、`llvm/benchmarks`、`llvm/bindings`、Windows 资源/安装器等非必要工具；目标相关测试目录 `llvm/test/CodeGen/*` 及 target 专属测试全部删除。
- 非必要优化组件：优先移除 `Transforms/Vectorize`、`Transforms/Coroutines`、`Transforms/ObjCARC`、`Transforms/Instrumentation`；每删一批都以 CMake 链接关系和 lit 通过为准，不做无依据的碎片化删除。

### 4.2 保留范围

- IR 与 IR 工具：`llvm/lib/IR`、`AsmParser`、`Bitcode`（读写与 bitcode reader/writer 按需保留）、`IRReader`、`Verifier`。
- 通用分析与标量优化：`llvm/lib/Analysis`；`Transforms/InstCombine`、`Scalar`、`IPO`、`Utils`，保留 `mem2reg/instcombine/simplifycfg/gvn/sccp/dce/licm/loop-*` 等标量优化链路所需组件。
- 通用 CodeGen：`SelectionDAG`、`AsmPrinter`、`Machine*`、寄存器分配、栈帧/调用约定相关通用代码、`MC`、`Object`（ELF32）、`TargetParser`、`Support`、`Demangle`、`TableGen` 与 `llvm/utils/TableGen`。
- 首版工具：`llvm-as`、`llvm-dis`、`opt`、`llc`、`llvm-mc`、`llvm-objdump`、`llvm-tblgen` 和测试工具 `FileCheck`/`not`。
- 测试基础设施：`llvm/utils/lit`，保留 `IR`、`Assembler`、`Verifier`、`Analysis` 及选定的 `Transforms` lit 子集；删除 target 专属测试。
- 可保留但延后裁剪：`CodeGen/GlobalISel`、DWARF/DebugInfo 相关通用代码（删除侵入性大），前端首版不生成调试信息。

### 4.3 精简门禁

每批删除后必须同时满足：

1. 从干净构建目录执行 CMake 配置成功。
2. `llvm-as`、`llvm-dis`、`opt` 可执行，且 `llvm-as | llvm-dis` 样例 IR 往返一致。
3. `opt -passes='default<O2>'` 可运行在标量整数 IR 上。
4. 保留下来的 lit 子集通过。
5. 在 `compiler/llvm/SLIM_NOTES.md` 记录删除目录、CMake 改动和保留理由，并打标签（如 `slim-v0`）。

## 5. LoongRisc 目标设计

### 5.1 目标参数

| 项 | v1 取值 |
| --- | --- |
| Triple | `loongrisc-unknown-none-elf`，32 位、小端、ILP32 |
| CPU/子目标 | `lr32i`（Host）、`lr32s`（Device） |
| 特性 | `+mul`：Host 默认开启，可用 `-mul` 退回软件 helper；LR32S 必选 MUL；`+div` 默认关闭，开启后选择 DIV/REM，否则调用软件 helper |
| 指针/对齐 | 指针与 `int` 4 字节；i8/i16/i32 自然对齐；栈 16 字节对齐 |
| 设备代码 | 位置无关：内部符号使用 `AUIPC`/PC 相对寻址，镜像可复制到任意 16 字节对齐 Code 区 |

### 5.2 Target 目录骨架

```text
llvm/lib/Target/LoongRisc/
├── LoongRisc.td                     # Target/Subtarget、Processor、Feature
├── LoongRiscTargetMachine.{h,cpp}
├── LoongRiscSubtarget.{h,cpp}
├── LoongRiscRegisterInfo.{h,cpp}
├── LoongRiscRegisterInfo.td
├── LoongRiscInstrFormats.td
├── LoongRiscInstrInfo.td
├── LoongRiscInstrInfo.{h,cpp}
├── LoongRiscCallingConv.td
├── LoongRiscISelLowering.{h,cpp}
├── LoongRiscISelDAGToDAG.cpp
├── LoongRiscFrameLowering.{h,cpp}
├── LoongRiscAsmPrinter.cpp
├── LoongRiscBuiltinLowering.cpp     # builtin 专用 IR Pass
├── MCTargetDesc/                    # MCAsmInfo/InstPrinter/CodeEmitter/ELF writer 等
└── TargetInfo/                      # TargetInfo 注册
llvm/include/llvm/IR/IntrinsicsLoongRisc.td
```

### 5.3 寄存器与 ABI 要点

- Host（LR32I）：按 `docs/compiler/compiler-spec.md`：`r0=zero`，`r1-r4` 参数/返回值，`r5-r7`/`r16-r23` 临时，`r8-r15`/`r24-r27` 被调用者保存，`r28=fp`，`r29=gp`，`r30=sp`，`r31=lr`；调用边界 16 字节对齐。
- Device（LR32S）：按 `docs/device/scalar-core-spec.md`：只用 `r0-r15`；`r1-r4` 参数/返回值，`r5-r7` 临时，`r8-r11` 被调用者保存，`r12=fp`，`r13=sp`，`r14=lr`，`r15=gp`。`r16-r31` 由 `getReservedRegs` 等方式禁止分配。
- Device 入口与参数块以 `docs/programming/cuda-style-impl-spec.md` §5.4 为准：`r1` 是 Param 区地址，`r13` 是栈顶，`r14` 是返回地址；prologue 从 `r1` 指向的参数块加载全部参数，返回前把 exit code 写入 `r1` 并 `HALT`。该点与 `compiler-spec.md` §4.3、旧 `runtime-spec.md` §3 的“r1-r4 直接传参”存在冲突，见 §9 的 M0 对齐项。
- 调用约定、寄存器分配器保留寄存器、栈帧大小超过 `imm16` 范围、超出 4 个参数、叶子/非叶子函数的 `lr` 保存恢复，统一在 M3/M4 用 MIR/汇编测试覆盖。

### 5.4 指令选择与 MC

- SelectionDAG 覆盖：基础 R 型 ALU、立即数 ALU、`LUI`/`AUIPC`、`LB/LBU/LH/LHU/LW/SB/SH/SW`、条件分支、`J/JAL/JR/JALR`、`FENCE/ECALL/EBREAK/HALT`、`LR32MUL`、`LR32DIV`。
- 伪指令统一处理：`NOP/MOV/LI/RET/CALL`、交换操作数的 `BGT/BGE/BGTU/BGEU`。
- 32 位常量：`LUI` + `ORI`；地址：`AUIPC` + `ADDI`/`JAL` PC 相对重定位。
- 分支范围：条件分支为 ±128 KiB 量级；使用 LLVM 通用分支放松能力或补充 veneer，超范围时不能静默生成错误编码。
- MC 层实现汇编语法、指令打印、编码发射、ELF32 writer 和重定位；用 `llvm-mc -show-encoding` 与 `docs/isa/encoding-table.md` 逐条对照，覆盖保留位非零、移位立即数高位非零等非法编码测试。
- ELF32 使用自定义 machine ID 和 LoongRisc 重定位类型，具体取值在目标文档中冻结并由 MC、链接器和测试共用。

## 6. Builtin 全链路设计

### 6.1 两段式管线

```text
C 子集源码（builtin/属性/launch/指针种类）
  -> loongrisc-fe：语义检查 + 规范化 + LLVM IR（调用 llvm.loongrisc.* intrinsic）
  -> opt：验证 + 标量优化（intrinsic 保留外部副作用）
  -> LoongRiscBuiltinLowering（IR Pass）：展开成 volatile MMIO、FENCE、轮询 CFG、错误路径
  -> SelectionDAG + 寄存器分配 + 栈帧/ABI + AsmPrinter
  -> MC/ELF32 .o
  -> loongrisc-ld：布局、解析重定位、生成 ELF/raw bin
```

- builtin 展开放在 ISel 之前的 IR Pass 中：轮询循环、错误分支和 `FENCE` 在 IR 层容易写、容易测试，也能避免在 SelectionDAG 中直接构造控制流。
- 标准优化先运行，再运行 builtin 展开；展开后再做必要的轻量清理或直接进入代码生成。`llc` 的目标流水线通过 `TargetPassConfig`/`TargetMachine` 挂载该 Pass，同时提供可用 `opt` 单独驱动的测试入口。
- 目标机器相关常量（MMIO 地址、寄存器偏移、status/error 字段、轮询步骤、FENCE 位置）只存在于后端展开逻辑中，前端不接触。

### 6.2 源码 builtin 与 IR intrinsic 映射

> 下表 IR intrinsic 名为逻辑名称，最终 machine mangling 以 `IntrinsicsLoongRisc.td` 生成为准。

| 源码 builtin | 目标 | IR intrinsic | 语义/展开 |
| --- | --- | --- | --- |
| `__builtin_lr_dma_h2d(host_src, sram_dst, bytes)` | Host | `llvm.loongrisc.dma.h2d` | DMA H2D 寄存器配置、START、轮询；返回 0 或错误码 |
| `__builtin_lr_dma_d2h(sram_src, host_dst, bytes)` | Host | `llvm.loongrisc.dma.d2h` | DMA D2H 寄存器配置、START、轮询；返回 0 或错误码 |
| `__builtin_lr_scalar_launch(entry, stack_top, args)` | Host | `llvm.loongrisc.scalar.launch` | Scalar 启动寄存器配置、START、轮询；返回 0 或错误码 |
| `__builtin_lr_matrix_start(desc)` | Device | `llvm.loongrisc.matrix.start` | `FENCE`；写 `DESC_ADDR`/`CONTROL.START`；轮询 `STATUS`；DONE 返回 0，ERROR 返回错误码 |
| `__builtin_lr_vector_start(desc)` | Device | `llvm.loongrisc.vector.start` | 同上，目标为 Vector Engine |
| `__builtin_lr_device_exit(code)` | Device | `llvm.loongrisc.device.exit` | `r1 = code` 后 `HALT`；不返回 |
| `__lr_bmm`/`__lr_vadd`/`__lr_vmul`/`__lr_vmax`/`__lr_relu`/`__lr_requant` | Device | 无独立 intrinsic | 前端规范化为“构造 descriptor + `matrix.start`/`vector.start` + 错误时 `device.exit(code)`”；保证一次调用只有一个 descriptor、一次 START、一段轮询 |
| `kernel<<<1,1>>>(args...)` | Host | 无独立 intrinsic | 前端生成 `Params` 结构体并调用 `lrLaunch(&kernelImage, &params, sizeof(params))`；除 `<<<1,1>>>` 外编译报错 |

- 低层 builtin（`__builtin_lr_*`）用于 Runtime 内部替换 volatile MMIO 实现；用户层 `<<<1,1>>>` 通过 Runtime 的 `lrLaunch` 走完整上传/启动流程，不直接依赖 MMIO 地址。
- `__lr_*` 由前端或前端生成的规范化 IR 完成 descriptor 构造与错误退出；后端只看到 `matrix.start`/`vector.start`，避免把高层张量语义耦合进指令选择。

### 6.3 副作用与内存序

- 所有 `llvm.loongrisc.*` intrinsic 标记外部副作用：不标记 `IntrNoMem`/`IntrReadMem`，并加 `IntrHasSideEffects`；不能是 speculatable，也不能被 DCE/LICM/GVN/InstCombine 删除、合并或跨相关访存移动。
- 展开后的 MMIO 访问放在专用地址空间（建议 `addrspace(2)`）并使用 `volatile` load/store；descriptor 本身位于普通内存，其写入与 MMIO 之间保留 `FENCE`（IR 层对应 `fence`，后端选择为 `FENCE`）。
- 轮询 `STATUS` 必须是 volatile 读取，避免被合并或提升。
- 验收测试：对 builtin IR 运行 `opt -O2` 及针对性的 DCE/LICM/GVN 检查，确认调用/循环/FENCE 保留，且 volatile MMIO 的顺序不变；汇编中 `FENCE` 必须位于写 `CONTROL.START` 之前。
- 低层 builtin 与 Runtime 的 volatile MMIO 实现必须在同一仿真场景下产生等价结果。

## 7. 前端设计（`loongrisc-fe`）

### 7.1 语言范围

- v1 支持：自包含 C 子集（32 位整型 `char/short/int/long` 及无符号、指针、数组、POD 结构体、枚举、函数、`if/while/for`、算术/位运算/比较、类型转换）；不强制实现完整预处理器，驱动可在需要时调用系统 `clang -E` 处理 `.c` 宏和 `#include`，核心前端消费预处理后源码。
- 明确拒绝/延后：浮点、变长数组、可变参数、位域、Volatile 之外的原子、异常、C++ 名称修饰、整个标准库。
- 目标语义：指针与 `int` 均 4 字节，小端 ILP32；结构体布局由统一规则计算，Host 参数块和 Device prologue 使用同一布局；前端首版不主动添加 `nsw/nuw` 等带溢出假设的标志。

### 7.2 Builtin 与属性语义

- 属性：`__global__`（仅 Host 可 launch 的 kernel，返回 `void`）、`__device__`（只能被 Device 代码调用）、`__host__`（默认）。kernel 参数只允许整数、枚举、Device 指针及其 POD 结构；Host 指针、引用、虚函数、异常、可变参数报错。
- 地址空间检查（前端语义层，v1 不强行映射成 LLVM 不同 addrspace）：
  - Host 代码解引用 Device 指针报错；
  - 把 `hostMalloc` 结果直接传入 kernel 报错；
  - kernel/`__device__` 内调用 DMA、`malloc/free`、`memcpyH2D/D2H` 报错；
  - 只在显式 `lrDevicePointer`/`lrHostPointer` 转换处改变指针种类，转换不生成访问或 DMA；
  - 不满足静态判断时允许显式转换，但测试必须覆盖上述负例。
- `<<<1,1>>>`：只接受两个常量 `1`；生成参数块（4 字节对齐、总大小不超过 1024 字节）并降级成 `lrLaunch` 调用；Host 程序持有 kernel image 指针/大小/入口偏移，不内联 kernel。
- 源码 builtin 声明表放在 `compiler/loongrisc/include/Builtins.def`（名称、签名、允许目标、对应 IR intrinsic），测试校验它与后端 intrinsic 一一对应。
- IR 生成：使用 LLVM C++ API（`LLVMContext`/`Module`/`IRBuilder`/opaque pointers）直接构建模块，`verifyModule` 通过后可输出 `.ll` 便于学习观察；前端只负责语言和 builtin 语义，不生成 MMIO 地址或机器指令。

### 7.3 前端替代方案对照

| 方案 | 优点 | 代价 | 结论 |
| --- | --- | --- | --- |
| 自研 C 子集前端 | 体量可控，聚焦 builtin/launch/地址空间，符合精简学习目标 | 不支持完整 C/C++ | v1 采用 |
| 引入完整 Clang | 语言支持完整，builtin 可由 Clang 表驱动 | 体量远超 LLVM 核心；`__global__`/launch/地址空间仍要改造；违背精简目标 | 不放进精简树；确有完整 C/C++ 需求时外接上游 Clang |
| 只输入 LLVM IR | 最直接验证后端 | 缺少前端与 builtin 设计 | 仅作为 M2-M4 的测试旁路 |

## 8. 分阶段里程碑

### M0 规范冻结与上游基线验证

- 拉取 LLVM `17.0.6` 到 `compiler/llvm/`，用 §3.2 选项验证当前主机工具链可配置并构建基础工具。
- 对齐规范冲突（见 §9），冻结 triple、CPU/feature、Device 参数块 ABI、ELF machine ID、重定位类型和 builtin 名称表。
- 验收：`llvm-as`/`llvm-dis`/`opt` 可用；基线命令、耗时和问题记录到 `compiler/llvm/SLIM_NOTES.md`；ABI/API 决策有明确记录。

### M1 精简 LLVM 核心

- 按 §4 删除非核心子项目、全部现有后端、JIT、目标相关工具和测试；更新 CMake、工具列表和 lit 配置。
- 验收：干净目录配置并构建核心工具；保留的 lit 子集通过；`opt -O2` 可优化标量整数 IR；无残留 target 引用；打标签 `slim-v0`。

### M2 目标骨架与 MC 层

- 注册 `LoongRisc` target/triple/subtarget（`lr32i`、`lr32s`、`+mul`、`+div`）；实现寄存器信息、MC 描述、汇编打印、编码发射、ELF32 writer 和重定位。
- 验收：`llvm-mc -triple=loongrisc` 可汇编/反汇编 `LR32I 1.1`、`LR32MUL`、`LR32DIV`、System 全部指令，编码与 `docs/isa/encoding-table.md` 一致；非法保留字段测试通过；`llc` 可识别目标。

### M3 Host LR32I 代码生成

- 完成 SelectionDAG 指令选择、调用约定、栈帧、AsmPrinter、分支放松、最小链接器 `loongrisc-ld`；先用 IR/汇编级测试驱动。
- 验收：整数运算、访存、分支/循环、函数调用、递归的 IR/小 C 函数可编译为 ELF/二进制并在现有仿真器运行；调用者/被调用者保存、16 字节栈对齐、超过 4 个参数、立即数/分支边界测试通过；`opt -O2` 后代码仍可编译运行。

### M4 Device LR32S 子目标

- 实现 `lr32s` CPU：`r0-r15` 可分配、`r16-r31` 保留；Device ABI（`r13=sp`、`r14=lr`、参数块 prologue、`r1` exit code + `HALT`）；内部引用 PC 相对，kernel 镜像可重定位到任意 16 字节对齐 Code 区。
- 验收：kernel 镜像在 Scalar Core 仿真中由 Host 上传并启动成功，能从 `r1` 参数块读取全部参数，退出码正确；静态检查/反汇编确认不生成 `r16-r31`、`ECALL`、`LR32DIV` 或 Host MMIO 访问。

### M5 C 子集前端

- 实现词法/语法/AST/语义/IR 生成与驱动 `loongrisc-fe`；支持 §7.1 类型和语句、结构体/枚举/对齐、函数调用与递归；预留 builtin 声明表和指针种类。
- 验收：示例程序（循环、递归、数组/结构体、函数调用链）生成通过验证的 LLVM IR，并能经 M3/M4 编译后在仿真器运行；生成 IR 的 `.ll` 可读可测；非法类型/布局测试给出明确诊断。

### M6 Builtin 前端语义与后端 lowering

- 前端：实现 `__global__/__device__/__host__`、`<<<1,1>>>`、`__lr_*` 规范化、地址空间检查、Host/Device builtin 声明和双目标编译流程。
- 后端：新增 `IntrinsicsLoongRisc.td` 与 `LoongRiscBuiltinLowering`，展开 DMA/Scalar/Matrix/Vector/`device.exit` 到 `FENCE`、volatile MMIO、轮询和 `HALT`；处理 `device.exit` 作为终止控制流的 lowering。
- 验收：固定样例的 builtin 汇编与 Runtime volatile MMIO 版本语义等价且寄存器/状态序列符合规范；`opt -O2` 后副作用完整；负例（Host 指针传 kernel、kernel 内 DMA、非 `<<<1,1>>>`、`__global__` 返回值等）全部编译失败；每个 `__lr_*` 只生成一个 descriptor、一次 START、一段轮询。

### M7 端到端集成

- 驱动一次构建生成 Host 程序和独立 Device kernel 镜像；最小链接器完成布局/重定位；Runtime 用 builtin 替换内部 volatile MMIO 实现，对外 API 不变。
- 验收：在仿真器跑通固定负载 `H2D(kernel/A/B) -> Scalar START -> BMM -> REQUANT -> RELU -> Scalar HALT -> D2H(C)`，结果与 CPU 参考一致；builtin 与 Runtime volatile 实现对照测试通过；移除/隔离的 LLVM 部分不再影响构建；补齐使用说明和阶段总结文档。

> M5 前端可在 M0 冻结 IR 契约后与 M2-M4 并行推进；M6 依赖 M3/M4/M5 的接口，M7 作为总验收。

## 9. 规范对齐项（M0 必须处理）

| 项 | 当前文档现状 | 本计划采用 |
| --- | --- | --- |
| Device kernel 入口参数 | `cuda-style-impl-spec.md` §5.4：`r1` 为 Param 区地址，prologue 从参数块加载；`compiler-spec.md` §4.3 与旧 `runtime-spec.md` §3 仍写 `r1-r4` 直接传参 | 以 cuda-style 规范为准：`r1`=参数块、`r13`=栈顶、`r14`=返回地址；M0 同步修订另外两份文档 |
| Host launch API | cuda-style 使用 `lrLaunch`；旧 runtime-spec 使用 `lrLaunchKernel` | 对外以 `lrLaunch` 为准，旧 API 视为历史草案 |
| builtin 命名 | `compiler-spec.md` 用 `__builtin_lr_*`；cuda-style 用 `__lr_*` 高阶内建 | 两层并存：`__builtin_lr_*` 是低层 builtin；`__lr_*` 是前端规范化的高阶内建 |
| kernel 退出语义 | cuda-style：正常返回 exit code 0，HALT；`device_exit(code)` 写 `r1` 再 HALT | 与 cuda-style 一致；Host 运行时收到非 0 exit code 映射为 `LR_ERROR_KERNEL` |
| ELF machine ID / 重定位编号 | 未定义 | 在 M2 目标文档中冻结，MC、链接器、测试共用 |
| LR32S 保留寄存器 | Device ABI：`r12=fp`、`r13=sp`、`r14=lr`、`r15=gp` | `r12-r15` 与 `r0` 不可由通用寄存器分配使用；如后续实现省略帧指针，再单独评估 `r12` |

## 10. 测试矩阵

| 层次 | 测试内容 | 通过标准 |
| --- | --- | --- |
| 构建 | 精简树干净配置、构建核心工具、运行选定 lit | 无 target 残留错误；`opt`/`llvm-as`/`llvm-dis` 冒烟通过；lit 子集通过 |
| MC | 全部指令汇编/反汇编、保留位与立即数边界、往返编码 | 与 `encoding-table.md` 和 ISA 规范一致 |
| IR/优化 | builtin intrinsic 在 `opt -O2`、DCE、LICM、GVN 下保留；volatile 顺序 | 调用不被删/并/移，`FENCE` 在 START 之前 |
| CodeGen | ALU/访存/分支/调用/递归、调用约定、栈帧、大立即数、超范围分支 | MIR/汇编检查 + 仿真器执行结果一致 |
| LR32S | 禁用寄存器/指令/地址空间检查；参数块 prologue；位置无关镜像 | 反汇编扫描通过；kernel 在不同 Code 基址运行正确 |
| 前端 | 语法/类型/布局测试；地址空间负例；launch 维度与 kernel 属性负例 | 正例产出可验证 IR；负例编译失败且诊断清晰 |
| 端到端 | 固定 BMM/REQUANT/RELU 负载；builtin vs volatile Runtime 对照 | 仿真结果与 CPU 参考一致；两条路径结果/内存一致 |

## 11. 风险与应对

- **17.0.6 在现代工具链上构建不顺**：M0 先做基线验证；优先用兼容 CMake/policy 选项，不改上游；失败再切换 18.1.8。
- **裁剪过度导致通用代码编不过**：按目录分批删除，每批过 CMake + 冒烟 + lit 门禁；GlobalISel、DWARF 等侵入性大的部分可保留到目标跑通后再评估。
- **规范不一致导致 ABI 返工**：M0 必须先冻结 §9 的入口 ABI、命名和 ELF 常量；更新规范后再进 M3/M4。
- **前端范围失控**：v1 严格限定 C 子集；完整 C/C++ 需求走外部上游 Clang，不合并进精简树；预处理器可借助系统 clang。
- **builtin 被优化删除/重排**：intrinsic 外部副作用属性 + `addrspace(2)` volatile MMIO + FENCE + 专门的 `opt -O2` 回归测试；任何新 builtin 先补内存副作用测试再实现。
- **设备 `HALT`/轮询控制流 lowering 复杂**：在 IR 层展开轮询 CFG，设备退出用受控的 noreturn intrinsic/终止伪指令处理；如 SelectionDAG 终止符建模遇阻，再评估后端伪指令方案。
- **分支范围与大栈帧**：M3 起用定向 MIR/汇编测试覆盖 `ADDI` imm16 和分支位移边界；必要时引入临时寄存器扩展和 veneer。

## 12. 立即行动清单

- [ ] M0：按 §3.2 拉取 LLVM `17.0.6`，验证当前主机工具链的基线构建。
- [ ] M0：确认并同步 §9 的规范冲突（优先修订 `compiler-spec.md` 和 `runtime-spec.md` 的 Device ABI/API 表述）。
- [ ] M0：创建 `compiler/llvm/SLIM_NOTES.md`，记录上游 commit、构建命令、精简批次和标签。
- [ ] M1：按 §4 完成第一批删除与 CMake 收敛，构建 `llvm-as`/`llvm-dis`/`opt` 并跑选定 lit。
- [ ] M2：建立 `LoongRisc` target 骨架，先让 `llvm-mc -triple=loongrisc` 跑通指令编码往返。
- [ ] M3-M7：按里程碑逐步推进，每阶段结束更新本计划状态与测试结果。
