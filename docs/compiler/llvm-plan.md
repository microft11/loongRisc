# LoongRisc LLVM 精简与编译器实现计划

- 状态：执行基线（v0.4，保留 Clang 前端；`compiler/` 已移入仓库并接入构建脚本）
- 日期：2026-12-19
- 上游基线：实际拉取 llvm-project main（`24.0.0git`）；早期选型对比中的 17.0.6 方案见 §2.1
- 关联规范：`docs/compiler/compiler-spec.md`、`docs/programming/cuda-style-impl-spec.md`、`docs/isa/isa-spec.md`、`docs/device/scalar-core-spec.md`
- 定位：本文件是编译器方向的总路线；行为约束仍以各规范为准。

## 0. 精简进度记录（2026-12-19，2026-12-25 移入仓库）

- 实际工作树：仓库内 `compiler/`（`compiler/llvm/`、`compiler/clang/`、`compiler/cmake/`、`compiler/third-party/`；来源 `llvm-project-main.zip`，版本 `24.0.0git`，不再使用 §2.1 的 17.0.6 拉取命令）。
- 已完成 M0/M1：保留 Clang 前端，删除全部 LLVM 后端实现、其它子项目、测试/文档/示例、JIT 和无关工具，删除 `.git*`/`.github`/`.ci` 等元数据；源码约 4.3GB -> 155MB。
- 保留工具：`clang`（IR/前端）、`opt`、`llc`、`llvm-as`、`llvm-dis`、`llvm-mc`、`llvm-objdump`、`llvm-config`、`llvm-tblgen`、`clang-tblgen`、`FileCheck`/`not` 等。
- 当前验证：`clang -S -emit-llvm`、`opt -passes='default<O2>'`、`opt -passes=mem2reg`、`llvm-as/llvm-dis` 均通过；因尚未加入 LoongRisc 后端，`clang -c`/`llc` 暂无可注册目标。
- 构建与索引：`scripts/build-compiler.sh` 配置并构建 `build/llvm/`，同时生成 `build/llvm/compile_commands.json`；`compiler/.clangd` 指向该编译数据库，用于 clangd 索引。
- 详细保留/删除清单、适配修改和构建命令见 `compiler/SLIM_NOTES.md` 与 `compiler/README.md`。

## 1. 目标与非目标

### 1.1 目标

采用“先把 LLVM 删到只剩通用骨架（保留精简后的 Clang），再亲手长出一个后端”的方式学习并落地 LoongRisc 编译器：

1. 得到一个结构清晰、可独立构建、可运行测试的精简 LLVM 工作树，保留 IR、分析/优化、通用 CodeGen、MC、Support、TableGen、少量工具，以及**精简后的 Clang 前端**。
2. 在精简树上实现 LoongRisc 双目标：
   - Host 目标 `LR32I 1.1`：32 GPR，生成 Host 程序。
   - Device 目标 `LR32S 1.0`：16 GPR，生成 Scalar kernel 镜像。
3. 基于保留的 Clang 实现前端能力：目标信息与驱动工具链、`__global__/__device__/__host__` 属性、`<<<1,1>>>` launch 语法降级、指针地址空间检查、builtin 语义与 LLVM IR 生成。
4. 实现 builtin 的后端转换：目标 intrinsic -> `FENCE`、volatile MMIO 配置/轮询、错误处理和 `HALT`，并保证外部副作用不被优化破坏。
5. 生成的 Host ELF/二进制和 Device kernel 镜像能够进入现有仿真器，跑通固定端到端负载。

### 1.2 v1 非目标

- Clang 生态工具：clangd、clang-tidy、clang-format、静态分析器、ARC MT、libclang、Clang 插件/文档/示例。
- 异常、RTTI、虚函数、模板特化生成、OpenMP、ObjC、CUDA/HIP 完整编译器支持；v1 只支持整数 C/C++ 代码生成（`-ffreestanding`，不依赖标准库）。
- 浮点、原子、向量 ISA、cache 管理、调试信息生成（前端暂不产生 debug info）。
- JIT/`lli`、LTO/PGO、Sanitizer、LLD、GlobalISel、FastISel。
- LoongRisc 以外的任何后端。
- 异步 launch、Command Buffer/Command Processor、多 Engine 并行。

## 2. 关键决策

| 主题 | 决策 | 理由 |
| --- | --- | --- |
| 上游基线 | LLVM `17.0.6` | 只有 opaque pointer 和 New Pass Manager 一条路径，C++17 与本仓库一致，主机平台支持完整，适合作为最小认知基线 |
| 前端路线 | **保留 Clang**，在精简后的 Clang 上做 LoongRisc 专属扩展 | 复用成熟的 C/C++ 预处理、语法、类型系统、诊断和 IR 生成；把精力集中在 builtin、launch、地址空间检查和后端转换 |
| 精简原则 | 按组件/目录整块删除，不重写通用核心 | 保留 LLVM 与 Clang 的通用骨架，降低学习噪声和维护成本 |
| Clang 扩展方式 | 在树内修改 Clang，修改集中在 TargetInfo/Driver/Attr/Parser/Sema/CodeGen，并由 LoongRisc 目标或 LangOpt 隔离 | `<<<1,1>>>` 需要新 AST 节点和解析器支持，纯 Clang 插件难以覆盖；树内修改可直接复用 CUDA/HIP 的现有实现模式 |
| builtin 分层 | Clang builtin 声明与 CodeGen 只产出目标 intrinsic；后端专用 IR Pass 展开为 MMIO/FENCE/轮询/`HALT` | MMIO 地址、寄存器偏移和指令序列不进入前端；便于 `opt` 测试和保持副作用 |
| 指令选择 | 先做 SelectionDAG，不做 GlobalISel/FastISel | 一条路径足够跑通全链路，后续再按需扩展 |
| 代码组织 | 精简 LLVM+Clang 工作树直接放入主仓库 `compiler/` 统一管理；自研驱动包装、编译器 runtime、最小链接器和测试放 `compiler/loongrisc/` | 单仓库便于连续学习和演进；LLVM/Clang 源码与自研代码边界清晰，构建目录 `build/` 不入库 |
| 链接产物 | `llc`/`llvm-mc`/Clang 产出 ELF32，自研最小链接器产出 ELF/raw bin | v1 不移植 LLD；最小链接器同时便于学习重定位和布局 |
| 源码构建模式 | 单文件双遍编译：`--device`（`lr32s`）只生成 kernel/`__device__` 代码，`--host`（`lr32i`）生成 Host 代码和 launch 降级 | 保持 CUDA 风格单源体验；kernel image 作为独立资产由驱动生成并嵌入 Host 程序 |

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

### 3.1 目录结构

```txt
loongRisc/
├── docs/compiler/llvm-plan.md     # 本计划
├── scripts/build-compiler.sh      # 配置并构建 LLVM/Clang，生成 compile_commands.json
├── compiler/
│   ├── llvm/                      # 精简后的 LLVM 源码根（CMake 入口：compiler/llvm/CMakeLists.txt）
│   ├── clang/                     # 精简后的 Clang 前端（与 llvm/ 同级，LLVM sibling 项目布局）
│   ├── cmake/                     # 精简树构建所需的公共 CMake 模块
│   ├── third-party/               # 仅 siphash 头文件（LLVMSupport 的 header-only 依赖）
│   ├── .clangd                    # 指向 ../build/llvm 的编译数据库
│   └── loongrisc/                 # 后续自研 runtime 头文件/实现、驱动包装、最小链接器、测试
├── build/llvm/                    # LLVM+Clang 构建目录（已被 .gitignore 忽略，含 compile_commands.json）
└── build/                         # 现有仿真器构建目录
```

- `compiler/` 直接纳入主仓库 git 跟踪；仓库的 `scripts/format.sh` 也会格式化 `compiler/` 下的源码。
- `compiler/clang/` 保留并精简，作为前端源码直接参与构建；`clang/include/clang/Basic/Builtins*.def`、`Attr.td`、`clang/lib/Headers` 等都在工作树内演进。
- `compiler/loongrisc/` 放自研部分：`include/loongrisc_runtime.h`、`include/loongrisc_device.h`、编译器 runtime/ABI 实现、驱动包装 `loongrisc-cc`、最小链接器 `loongrisc-ld` 和测试；前端本身是精简后的 Clang。
- `compiler/llvm/lib/Target/LoongRisc/` 直接放在 LLVM 工作树内，按上游 target 的惯例开发。

### 3.2 构建与 clangd 编译数据库

```bash
scripts/build-compiler.sh            # 首次配置 + 构建核心工具，生成 build/llvm/compile_commands.json
JOBS=8 scripts/build-compiler.sh clang opt   # 增量构建指定目标
RECONFIGURE=1 scripts/build-compiler.sh      # 修改 CMake 后重新配置
```

脚本等价于用以下选项配置 `compiler/llvm` 到 `build/llvm` 并构建：

```bash
cmake -S compiler/llvm -B build/llvm \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DLLVM_ENABLE_ASSERTIONS=ON \
  -DLLVM_ENABLE_PROJECTS=clang \
  -DLLVM_TARGETS_TO_BUILD="" \
  -DLLVM_INCLUDE_TESTS=OFF \
  -DLLVM_INCLUDE_EXAMPLES=OFF \
  -DLLVM_INCLUDE_BENCHMARKS=OFF \
  -DLLVM_INCLUDE_DOCS=OFF \
  -DLLVM_INCLUDE_RUNTIMES=OFF \
  -DLLVM_ENABLE_BINDINGS=OFF \
  -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF \
  -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_LIBEDIT=OFF -DLLVM_ENABLE_LIBPFM=OFF \
  -DLLVM_ENABLE_CURL=OFF -DLLVM_ENABLE_HTTPLIB=OFF \
  -DLLVM_BUILD_LLVM_DYLIB=OFF -DCLANG_ENABLE_CIR=OFF
cmake --build build/llvm --target clang opt llc llvm-as llvm-dis llvm-mc llvm-objdump llvm-config -j 8
```

- 空 LLVM 目标列表用于证明通用核心和 Clang 前端可独立于后端工作；`clang -cc1 -emit-llvm` 不依赖 LLVM 后端。待 M2 加入 `LoongRisc` 后端后，在 `compiler/llvm/CMakeLists.txt` 的 `LLVM_ALL_TARGETS` 增加 `LoongRisc` 并设置 `-DLLVM_TARGETS_TO_BUILD=LoongRisc`。
- 构建脚本输出 `build/llvm/compile_commands.json`；`compiler/.clangd` 配置 `CompilationDatabase: ../build/llvm`，clangd 会自动索引 `compiler/` 下源码；仓库根 `.clangd` 继续指向仿真器的 `build/compile_commands.json`。
- 当前构建工具：`clang`、`llvm-as`、`llvm-dis`、`opt`、`llc`、`llvm-mc`、`llvm-objdump`、`llvm-config` 及 TableGen 工具；`llc` 当前无注册目标（尚无 LoongRisc 后端）。

## 4. LLVM 与 Clang 精简清单

### 4.1 删除范围

**LLVM 侧：**

- 顶层子项目：保留 `llvm`、`clang`、构建所需的 `cmake`（及确实需要的 `third-party` 测试支持），删除 `clang-tools-extra`、`lld`、`lldb`、`compiler-rt`、`libcxx`、`libcxxabi`、`libunwind`、`libc`、`openmp`、`polly`、`mlir`、`flang`、`bolt`、`libclc`、`pstl`、`offload`、`cross-project-tests`、`runtimes` 等。
- 后端：`llvm/lib/Target/*` 下所有现有 target 子目录，只保留 `llvm/lib/Target` 根下的通用 `Target/TargetMachine/TargetLowering/SelectionDAG/TargetSubtargetInfo` 等基础设施，后续加入 `LoongRisc`。
- 执行引擎：`llvm/lib/ExecutionEngine`（MCJIT/ORC/Interpreter）及依赖工具 `lli`、`llvm-jitlink`。
- 工具与示例：`llvm/examples`、`llvm/benchmarks`、`llvm/bindings`、Windows 资源/安装器等非必要工具；目标相关测试目录 `llvm/test/CodeGen/*` 及 target 专属测试全部删除。
- 非必要优化组件：优先移除 `Transforms/Vectorize`、`Transforms/Coroutines`、`Transforms/ObjCARC`、`Transforms/Instrumentation`；每删一批都以 CMake 链接关系和 lit 通过为准，不做无依据的碎片化删除。

**Clang 侧：**

- 顶层 `clang-tools-extra` 整体删除（clangd/clang-tidy 等全部去除）。
- `clang/tools/` 只保留 `driver`（`clang` 可执行）以及构建必需的子目录；删除 `clang-format`、`clang-refactor`、`clang-offload-*`、`diagtool`、`c-index-test`、`libclang`、`clang-check` 等非必需工具。
- 通过 CMake 关闭静态分析器与 ARC MT（`CLANG_ENABLE_STATIC_ANALYZER=OFF`、`CLANG_ENABLE_ARCMT=OFF`），删除未使用的分析器代码需以构建通过为准。
- 删除 `clang/docs`、`clang/examples`、`clang/www`；测试保留 lit 基础设施与选定的少量 C 前端冒烟测试，其余上游测试目录整体删除，新功能测试放 `clang/test/LoongRisc/` 与 `compiler/loongrisc/tests/`。
- 保持最小侵入：不修改与 LoongRisc 无关的 Clang 通用逻辑，所有扩展按目标/LangOpt 隔离。

### 4.2 保留范围

**LLVM 侧：**

- IR 与 IR 工具：`llvm/lib/IR`、`AsmParser`、`Bitcode`（读写按需保留）、`IRReader`、`Verifier`。
- 通用分析与标量优化：`llvm/lib/Analysis`；`Transforms/InstCombine`、`Scalar`、`IPO`、`Utils`，保留 `mem2reg/instcombine/simplifycfg/gvn/sccp/dce/licm/loop-*` 等标量优化链路所需组件。
- 通用 CodeGen：`SelectionDAG`、`AsmPrinter`、`Machine*`、寄存器分配、栈帧/调用约定相关通用代码、`MC`、`Object`（ELF32）、`TargetParser`、`Support`、`Demangle`、`TableGen` 与 `llvm/utils/TableGen`。
- 首版工具：`llvm-as`、`llvm-dis`、`opt`、`llc`、`llvm-mc`、`llvm-objdump`、`llvm-tblgen` 和测试工具 `FileCheck`/`not`。
- 测试基础设施：`llvm/utils/lit`，保留 `IR`、`Assembler`、`Verifier`、`Analysis` 及选定的 `Transforms` lit 子集；删除 target 专属测试。
- 可保留但延后裁剪：`CodeGen/GlobalISel`、DWARF/DebugInfo 相关通用代码（删除侵入性大），前端首版不生成调试信息。

**Clang 侧：**

- 前端核心库：`clang/lib/Basic`（含新增 `Targets/LoongRisc`）、`Lex`、`Parse`、`AST`、`Sema`、`CodeGen`、`Frontend`、`Driver`、`Serialization`（PCH/模块基础设施，按构建依赖保留）、`Analysis`（Sema 依赖）等 C/C++ 编译到 IR 所必需组件。
- 驱动与入口：`clang/tools/driver`、`clang/lib/Driver`、`clang/lib/FrontendTool`。
- TableGen：`clang/utils/TableGen`（`clang-tblgen`），`Attr.td`、`Builtins*.def` 等生成规则。
- 头文件：`clang/lib/Headers`（Clang 自带 freestanding 头文件：`stddef.h`、`stdint.h`、`stdbool.h`、`stdarg.h` 等）；LoongRisc ABI/内建声明头文件放主仓库 `compiler/loongrisc/include/`。
- 测试基础设施：`llvm/utils/lit` 与小型 Clang 前端测试；不全量保留 `clang/test`。

### 4.3 精简门禁

每批删除后必须同时满足：

1. 从干净构建目录执行 CMake 配置成功。
2. `opt`、`llvm-as`、`llvm-dis` 可执行，且 `llvm-as | llvm-dis` 样例 IR 往返一致；`clang -cc1 -emit-llvm` 可编译最小 C 文件（先用宿主目标做冒烟，M2 后用 LoongRisc 目标）。
3. `opt -passes='default<O2>'` 可运行在标量整数 IR 上。
4. 保留下来的 LLVM/Clang lit 子集通过，新增 LoongRisc 测试可运行。
5. 在 `compiler/llvm/SLIM_NOTES.md` 记录删除目录、CMake 改动和保留理由，并打标签（如 `slim-v0`）；Clang 相关改动另记在 `compiler/llvm/CLANG_NOTES.md`。

## 5. LoongRisc 目标设计

### 5.1 目标参数

| 项 | v1 取值 |
| --- | --- |
| Triple | `loongrisc-unknown-none-elf`，32 位、小端、ILP32 |
| CPU/子目标 | `lr32i`（Host）、`lr32s`（Device），通过 `-mcpu=` 选择 |
| 特性 | `+mul`：Host 默认开启，可用 `-mul` 退回软件 helper；LR32S 必选 MUL；`+div` 默认关闭，开启后选择 DIV/REM，否则调用软件 helper |
| 指针/对齐 | 指针与 `int`、`long` 4 字节；i8/i16/i32 自然对齐；栈 16 字节对齐 |
| 设备代码 | 位置无关：内部符号使用 `AUIPC`/PC 相对寻址，镜像可复制到任意 16 字节对齐 Code 区 |

### 5.2 Target 目录骨架

```txt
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
- ELF32 使用自定义 machine ID 和 LoongRisc 重定位类型，具体取值在目标文档中冻结并由 MC、Clang、链接器和测试共用。

## 6. Builtin 全链路设计

### 6.1 两段式管线

```txt
C/C++ 源码（builtin/属性/launch/指针种类）
  -> Clang 前端：预处理/解析/类型与语义检查（含 SemaLoongRisc）
  -> Clang CodeGen：LLVM IR（调用 llvm.loongrisc.* intrinsic；__lr_* 构造 descriptor IR）
  -> opt/New PM：验证 + 标量优化（intrinsic 保留外部副作用）
  -> LoongRiscBuiltinLowering（IR Pass）：展开成 volatile MMIO、FENCE、轮询 CFG、错误路径
  -> SelectionDAG + 寄存器分配 + 栈帧/ABI + AsmPrinter
  -> MC/ELF32 .o
  -> loongrisc-ld：布局、解析重定位、生成 ELF/raw bin
```

- builtin 展开放在 ISel 之前的 IR Pass 中：轮询循环、错误分支和 `FENCE` 在 IR 层容易写、容易测试，也能避免在 SelectionDAG 中直接构造控制流。
- 标准优化先运行，再运行 builtin 展开；展开后再做必要的轻量清理或直接进入代码生成。`llc`/Clang 的目标流水线通过 `TargetPassConfig`/`TargetMachine` 挂载该 Pass，同时提供可用 `opt` 单独驱动的测试入口。
- 目标机器相关常量（MMIO 地址、寄存器偏移、status/error 字段、轮询步骤、FENCE 位置）只存在于 LLVM 后端展开逻辑中，Clang 前端不接触。

### 6.2 源码 builtin 与 IR intrinsic 映射

> 下表 IR intrinsic 名为逻辑名称，最终 machine mangling 以 `IntrinsicsLoongRisc.td` 生成为准。前端普通 builtin 由 Clang `BuiltinsLoongRisc.def` + `CGBuiltin.cpp`/`CGLoongRisc.cpp` 负责声明、语义检查和 IR 生成。

| 源码 builtin | 目标 | IR intrinsic | 语义/展开 |
| --- | --- | --- | --- |
| `__builtin_lr_dma_h2d(host_src, sram_dst, bytes)` | Host | `llvm.loongrisc.dma.h2d` | DMA H2D 寄存器配置、START、轮询；返回 0 或错误码 |
| `__builtin_lr_dma_d2h(sram_src, host_dst, bytes)` | Host | `llvm.loongrisc.dma.d2h` | DMA D2H 寄存器配置、START、轮询；返回 0 或错误码 |
| `__builtin_lr_scalar_launch(entry, stack_top, args)` | Host | `llvm.loongrisc.scalar.launch` | Scalar 启动寄存器配置、START、轮询；返回 0 或错误码 |
| `__builtin_lr_matrix_start(desc)` | Device | `llvm.loongrisc.matrix.start` | `FENCE`；写 `DESC_ADDR`/`CONTROL.START`；轮询 `STATUS`；DONE 返回 0，ERROR 返回错误码 |
| `__builtin_lr_vector_start(desc)` | Device | `llvm.loongrisc.vector.start` | 同上，目标为 Vector Engine |
| `__builtin_lr_device_exit(code)` | Device | `llvm.loongrisc.device.exit` | `r1 = code` 后 `HALT`；不返回 |
| `__lr_bmm`/`__lr_vadd`/`__lr_vmul`/`__lr_vmax`/`__lr_relu`/`__lr_requant` | Device | 无独立 intrinsic | Clang 语义检查 + CodeGen 在 kernel 栈构造对应 descriptor，再调用 `matrix.start`/`vector.start` intrinsic；返回错误时调用 `device.exit(code)`；保证一次调用只有一个 descriptor、一次 START、一段轮询 |
| `kernel<<<1,1>>>(args...)` | Host | 无独立 intrinsic | Clang Parser/AST/Sema/CodeGen 生成 `Params` 结构体并调用 `lrLaunch(&kernelImage, &params, sizeof(params))`；除 `<<<1,1>>>` 外编译报错 |

- 低层 builtin（`__builtin_lr_*`）用于 Runtime 内部替换 volatile MMIO 实现；用户层 `<<<1,1>>>` 通过 Runtime 的 `lrLaunch` 走完整上传/启动流程，不直接依赖 MMIO 地址。
- 高层 `__lr_*` 由 Clang 直接降级为“descriptor 构造 + 低层 start builtin + 错误退出”，避免把高层张量语义耦合进指令选择；Host 编译模式明确拒绝这些 Device 内建。
- 源码 builtin 名称/签名/目标约束集中登记在 `clang/include/clang/Basic/BuiltinsLoongRisc.def`；后端 intrinsic 定义在 `IntrinsicsLoongRisc.td`；测试校验两侧一一对应。

### 6.3 副作用与内存序

- 所有 `llvm.loongrisc.*` intrinsic 标记外部副作用：不标记 `IntrNoMem`/`IntrReadMem`，并加 `IntrHasSideEffects`；不能是 speculatable，也不能被 DCE/LICM/GVN/InstCombine 删除、合并或跨相关访存移动。
- 展开后的 MMIO 访问放在专用地址空间（建议 `addrspace(2)`）并使用 `volatile` load/store；descriptor 本身位于普通内存，其写入与 MMIO 之间保留 `FENCE`（IR 层对应 `fence`，后端选择为 `FENCE`）。
- 轮询 `STATUS` 必须是 volatile 读取，避免被合并或提升。
- `device.exit` 必须建模为外部副作用并终止控制流（前端/后端按 noreturn 语义生成到 `HALT`，避免优化器在 `HALT` 后保留不可达路径的错误行为）。
- 验收测试：对 builtin IR 运行 `opt -O2` 及针对性的 DCE/LICM/GVN 检查，确认调用/循环/FENCE 保留，且 volatile MMIO 的顺序不变；汇编中 `FENCE` 必须位于写 `CONTROL.START` 之前。
- 低层 builtin 与 Runtime 的 volatile MMIO 实现必须在同一仿真场景下产生等价结果。

## 7. Clang 前端设计与扩展

### 7.1 语言范围与双模式构建

- 前端使用保留的 Clang：预处理、C/C++ 词法/语法、类型系统、诊断和常用 freestanding 头文件（`clang/lib/Headers`）直接复用。
- v1 支持范围以 `compiler-spec.md` §1 为准：C/C++ 整数程序代码生成、指针、数组、POD 结构体、枚举、函数调用和递归；编译选项固定 `-ffreestanding -fno-exceptions -fno-rtti`，不链接标准 C/C++ 库（由用户提供或链接 Runtime）。
- Clang 仍可解析完整 C/C++，但 LoongRisc 后端 v1 不支持的特性（浮点、异常、可变参数、RTTI 代码生成等）由 Sema 前置检查或后端明确报错；v1 不生成 debug info。
- 单文件双遍编译模型：

```text
source.c
  ├─ --device 模式（-mcpu=lr32s）
  │    Clang 只输出 __global__/__device__ 函数到 kernel.o
  │    loongrisc-ld -> kernel image + entry/param 元数据
  └─ --host 模式（-mcpu=lr32i）
       Clang 只输出 Host 函数、__lr_kernel_image_* 引用和 lrLaunch 调用到 host.o
       loongrisc-ld 链接 host.o + kernel image 数据对象 + runtime -> host ELF/bin
```

- Device 模式不生成 Host 函数体，Host 模式不生成 `__global__`/`__device__` 函数体；两个模式共享同一套 AST/Sema 属性、类型布局和参数块 ABI，保证 Params 布局与 Device prologue 一致。
- 独立文件**分离**编译同样支持：`--device kernel.c -o kernel.img` 与 `--host host.c kernel.img -o host.elf`（具体命令行与符号元数据约定在 M0 冻结）。

### 7.2 Clang 核心改动清单

| 模块 | 文件/位置（Clang 17 布局，实施时按需调整） | 内容 |
| --- | --- | --- |
| 目标信息 | `clang/lib/Basic/Targets/LoongRisc.{h,cpp}`、`Targets.cpp`、`clang/include/clang/Basic/TargetInfo.h` 相关注册 | 注册 triple `loongrisc-unknown-none-elf`；32 位小端 ILP32；指针/`int`/`long` 32 位；对齐规则；无 FPU/向量；目标宏与 ABI 类型宽度 |
| 驱动工具链 | `clang/lib/Driver/ToolChains/LoongRisc.{h,cpp}`、`ToolChains.h`、`clang/lib/Driver/Driver.cpp` | bare-metal toolchain；`-mcpu=lr32i` 或 `-mcpu=lr32s` 选择 CPU/feature；集成汇编器；链接时调用/转交 `loongrisc-ld`；按模式自动包含 LoongRisc 头文件 |
| 关键字/属性 | `clang/include/clang/Basic/TokenKinds.def`、`Attr.td`、`clang/lib/Parse/ParseDecl.cpp`、`clang/lib/Sema/SemaDeclAttr.cpp` | 新增 `LoongRiscGlobalAttr`/`LoongRiscDeviceAttr`/`LoongRiscHostAttr`（以及必要的指针种类属性）；`__global__`/`__device__`/`__host__` 拼写仅在 LoongRisc 目标启用，参照 `KEYCUDA` 机制 |
| Launch 语法 | `clang/include/clang/AST/ExprLoongRisc.h`（新 AST 节点）、`clang/lib/Parse/ParseExprCXX.cpp`、`clang/lib/Sema/SemaLoongRisc.cpp`、`clang/lib/CodeGen/CGLoongRisc.cpp` | 仅在 `LangOpts.LoongRisc` 启用下解析 `<<<1,1>>>` 后缀调用；要求两个参数为整数常量 `1`；仅 Host 模式可用；仅允许调用 `__global__` 函数 |
| 语义检查 | `clang/lib/Sema/SemaLoongRisc.{h,cpp}` | 属性规则、Host/Device 调用限制、kernel 签名与参数类型、指针种类分析（Host/Device/Unknown）及地址空间诊断、float/不支持特性诊断 |
| Builtin 声明/语义 | `clang/include/clang/Basic/BuiltinsLoongRisc.def`、`clang/lib/Sema/SemaChecking.cpp`、`clang/lib/Sema/SemaBuiltins.cpp` | `__builtin_lr_*` 与 `__lr_*` 原型、目标模式限制（Host 拒绝 Device builtin，反之亦然）、常量参数检查 |
| Builtin 与 launch 降级 | `clang/lib/CodeGen/CGBuiltin.cpp`、`clang/lib/CodeGen/CGLoongRisc.{h,cpp}`、`clang/lib/CodeGen/CodeGenFunction.{h,cpp}` | builtin 调用转 `llvm.loongrisc.*` intrinsic；`__lr_*` 构造 descriptor IR 并调用 start intrinsic/错误退出；`<<<1,1>>>` 构造 Params 和 `lrLaunch` 调用；Host 不内联 kernel |
| 前端头文件/宏 | `clang/lib/Frontend/InitPreprocessor.cpp` 或驱动 `-include`；`compiler/loongrisc/include/*.h` | 自动包含 `loongrisc_runtime.h`/`loongrisc_device.h`（或按模式包含），声明 Runtime API、descriptor 类型和 builtin 原型；不污染非 LoongRisc 目标 |

### 7.3 属性、Launch 与指针种类规则

- 属性语义：
  - `__global__`：只能用于返回 `void` 的函数；只能被 Host 以 launch 语法调用，不能被普通 C 调用、不能从 Device 调用。
  - `__device__`：只能被 Device 代码（kernel 或其它 `__device__` 函数）调用；不能从 Host 直接调用。
  - `__host__`：默认属性，只能被 Host 代码调用；kernel 内不能调用 Host 函数。
  - 冲突或非法组合（如 `__global__` 带非 void 返回值、Host/Device 属性冲突、在 kernel 内取 Host 函数地址等）在 Sema 阶段报错。
- `<<<1,1>>>`：
  - 只接受两个整数常量表达式且值都为 `1`，其它值或表达式一律报错。
  - Host 模式的 CodeGen 生成参数块 `Params` 结构：字段顺序与 kernel 参数一致、自然对齐、按 4 字节对齐、总大小不超过 1024 字节；构造 `lrKernelImage`（指向驱动/链接器生成的 kernel image 符号、镜像大小、入口偏移、参数块大小），然后调用 Runtime `lrLaunch(const lrKernelImage*, const void*, uint32_t)`。
  - kernel 参数只允许整数、枚举、Device 指针及由这些组成的 POD 结构；Host 指针、引用、虚函数、异常、可变参数报错。
  - kernel image 符号与元数据约定（镜像数据符号、入口偏移常量、参数布局）在 M0 冻结；Host 程序不内联 kernel，也不直接调用 Device 符号。
- 指针地址空间检查（`SemaLoongRisc` 的指针种类分析，v1 不强求映射为不同 LLVM addrspace）：
  - 指针来源：`hostMalloc`/`hostFree` 返回/接收 Host 指针；`malloc`/`free` 返回/接收 Device 指针；kernel 和 `__device__` 函数的指针参数在 Device 上下文中按 Device 指针处理；普通 Host 局部变量默认为 Host/Unknown。
  - 赋值、初始化、条件表达式和强制转换在分析中传播种类；无法静态归类时，危险操作需要显式转换。
  - 规则：Host 代码解引用 Device 指针报错；把 `hostMalloc` 结果直接传入 kernel 报错；kernel/`__device__` 内调用 Host 函数、DMA、`malloc/free`、`memcpyH2D/D2H` 报错；Device 不能访问 Host 指针，Host 不能访问 Device 指针。
  - 显式转换必须使用 `lrDevicePointer(p)`/`lrHostPointer(p)`：它们作为 Clang builtin/语义节点只改变指针种类，不生成访存或 DMA；接受任何指针类型但缺少运行时检查。
  - 分析器覆盖正例/负例测试；对无法证明安全的跨空间用法采取保守报错并在诊断中提示显式转换。

### 7.4 Builtin 前端到 IR 的语义

- 低层 `__builtin_lr_*`：
  - 在 `BuiltinsLoongRisc.def` 登记名称、原型和目标约束；Sema 检查参数个数/类型及当前编译模式（Host/Device）。
  - CodeGen 生成对 `llvm.loongrisc.*` intrinsic 的调用，调用点带外部副作用语义；不在此阶段展开寄存器配置和轮询。
- 高层 `__lr_*`：
  - Host 模式调用直接报错（这些内建仅 Device 模式可用）。
  - Device 模式 CodeGen 在函数入口/调用点 `alloca` 对应 descriptor（Matrix 20 字、Vector 16 字，16 字节对齐），按 `docs/device/descriptor-spec.md` 将参数位打包写入 descriptor 字段，再调用 `llvm.loongrisc.matrix.start` 或 `llvm.loongrisc.vector.start` intrinsic。
  - 对 start 返回值做错误判断：非 0 时调用 `llvm.loongrisc.device.exit(code)`（noreturn）；正常返回继续；保证一次 `__lr_*` 调用只对应一个 descriptor、一次 START 和一段轮询（轮询由后端 intrinsic 展开产生）。
  - descriptor 字段布局和位打包规则由 `CGLoongRisc` 中的共享 helper 实现，与 Device Runtime 中的 descriptor builder 结构一致性由单元测试对照。
- `__builtin_lr_device_exit(code)`：CodeGen 生成 noreturn intrinsic 调用；后端展开为 `r1 = code` + `HALT`，其后的不可达 IR 块被正确终止。
- `lrDevicePointer`/`lrHostPointer`：作为指针转换 builtin/语义操作处理，不生成运行时操作；其地址空间效果只影响 `SemaLoongRisc` 分析结果。

### 7.5 编译器 runtime 头文件与 ABI 边界

- `compiler/loongrisc/include/loongrisc_runtime.h`：Host API 声明（`hostMalloc/hostFree/malloc/free/memcpyH2D/memcpyD2H/lrLaunch/lrDeviceSynchronize/lrGetLastError`、`lrKernelImage`、错误码枚举、指针转换 builtin 声明）。
- `compiler/loongrisc/include/loongrisc_device.h`：Device 侧 descriptor 类型/常量、`__lr_*` 与 `__builtin_lr_*` 声明及错误退出辅助声明；由驱动在 Device 模式下自动包含。
- Host 驱动包装 `loongrisc-cc`：负责组织 Device/Host 两遍 Clang 调用、生成 kernel image 符号对象、调用 `loongrisc-ld` 链接并输出 ELF/raw bin；`clang` 本身负责单遍 C/C++ 编译到 `.ll/.s/.o`，便于学习时直接观察 `clang -cc1 -emit-llvm -S` 输出。
- `clang/lib/Headers` 继续提供编译器自带 freestanding 头文件；标准库和 RTOS 不在本计划范围。

### 7.6 前端测试策略

- IR 测试：`clang -cc1 -triple loongrisc -emit-llvm -S -o -` + `FileCheck`，覆盖属性/launch 降级/`__lr_*` descriptor IR/低层 builtin intrinsic/指针转换。
- 诊断测试：`clang -cc1 -verify`（或 `-fdiagnostics-verify`）覆盖所有负例：Host 指针传 kernel、kernel 内 DMA/malloc、非 `<<<1,1>>>`、`__global__` 返回值非 void、Device 调用 Host 函数、Host 调用 Device 内建、float 等。
- 优化测试：对 Clang 生成 IR 运行 `opt -O2` + `FileCheck`，确认 intrinsic、`FENCE`、volatile MMIO、轮询和 `device.exit` 控制流保留。
- 回归测试：保留少量非 LoongRisc 目标的 Clang 冒烟编译（如宿主默认目标编译简单 C），确保扩展被正确隔离。

## 8. 分阶段里程碑

### M0 规范冻结与上游基线验证

- 拉取 LLVM/Clang `17.0.6` 到 `compiler/llvm/`，用 §3.2 选项验证当前主机工具链可配置并构建 `clang`/核心工具。
- 对齐规范冲突（见 §9），冻结 triple、CPU/feature、Device 参数块 ABI、ELF machine ID、重定位类型、builtin 名称表，以及 Clang 扩展的最小接口（`-mcpu=lr32i|lr32s`、host/device 模式、kernel image 符号约定）。
- 验收：`clang -cc1 -emit-llvm`、`llvm-as`/`llvm-dis`/`opt` 可用；基线命令、耗时和问题记录到 `compiler/llvm/SLIM_NOTES.md`；ABI/API 与前端扩展决策有明确记录。

### M1 精简 LLVM 与 Clang

- 按 §4 删除非核心 LLVM 子项目、全部现有后端、JIT、目标相关工具和测试；同时保留并精简 Clang（保留前端/驱动/头文件/TableGen，删除 clang-tools-extra、分析器、libclang 和非必需工具），更新 CMake、工具列表和 lit 配置。
- 验收：干净目录配置并构建 `clang`/`opt`/`llvm-as`/`llvm-dis` 等核心工具；保留的 lit 子集通过；`opt -O2` 可优化标量整数 IR；`clang -cc1 -emit-llvm` 冒烟通过；无多余 target/Clang 工具残留；打标签 `slim-v0`。

### M2 目标骨架与 MC 层

- 注册 `LoongRisc` target/triple/subtarget（`lr32i`、`lr32s`、`+mul`、`+div`）；实现寄存器信息、MC 描述、汇编打印、编码发射、ELF32 writer 和重定位。
- 验收：`llvm-mc -triple=loongrisc` 可汇编/反汇编 `LR32I 1.1`、`LR32MUL`、`LR32DIV`、System 全部指令，编码与 `docs/isa/encoding-table.md` 一致；非法保留字段测试通过；`llc` 可识别目标。

### M3 Host LR32I 代码生成

- 完成 SelectionDAG 指令选择、调用约定、栈帧、AsmPrinter、分支放松、最小链接器 `loongrisc-ld`；先用 IR/汇编级测试驱动。
- 验收：整数运算、访存、分支/循环、函数调用、递归的 IR/小 C 函数可编译为 ELF/二进制并在现有仿真器运行；调用者/被调用者保存、16 字节栈对齐、超过 4 个参数、立即数/分支边界测试通过；`opt -O2` 后代码仍可编译运行。

### M4 Device LR32S 子目标

- 实现 `lr32s` CPU：`r0-r15` 可分配、`r16-r31` 保留；Device ABI（`r13=sp`、`r14=lr`、参数块 prologue、`r1` exit code + `HALT`）；内部引用 PC 相对，kernel 镜像可重定位到任意 16 字节对齐 Code 区。
- 验收：kernel 镜像在 Scalar Core 仿真中由 Host 上传并启动成功，能从 `r1` 参数块读取全部参数，退出码正确；静态检查/反汇编确认不生成 `r16-r31`、`ECALL`、`LR32DIV` 或 Host MMIO 访问。

### M5 Clang 目标支持与语言扩展

- 添加 `LoongRiscTargetInfo` 与 Clang 驱动工具链；实现 `__global__/__device__/__host__` 属性、`<<<1,1>>>` 解析/AST/Sema/降级、Host/Device 双模式、`SemaLoongRisc` 指针种类与调用限制检查、编译器头文件自动包含。
- 此阶段可以先以 `clang -cc1 -emit-llvm` 测试 IR，不依赖 M3/M4 完成的机器码生成；M2 完成后可测汇编/目标文件。
- 验收：带属性/launch/指针规则的 C 示例能生成通过验证的 LLVM IR；所有负例诊断测试通过；`<<<1,1>>>` 生成参数块和 `lrLaunch` 调用；Host 模式拒绝 Device 函数调用、Device 模式拒绝 Host 调用；非 LoongRisc 目标编译冒烟不回归。

### M6 Builtin 前端语义与后端 lowering

- 前端：新增 `BuiltinsLoongRisc.def`、低层 `__builtin_lr_*` 的 Sema/CodeGen、`__lr_*` descriptor IR 构造、`device.exit`/指针转换 builtin。
- 后端：新增 `IntrinsicsLoongRisc.td` 与 `LoongRiscBuiltinLowering`，展开 DMA/Scalar/Matrix/Vector/`device.exit` 到 `FENCE`、volatile MMIO、轮询和 `HALT`；处理 `device.exit` 作为终止控制流的 lowering。
- 验收：固定样例的 builtin 汇编与 Runtime volatile MMIO 版本语义等价且寄存器/状态序列符合规范；`opt -O2` 后副作用完整；负例（Host 模式调用 Device builtin、Device 模式调用 Host builtin、参数错误等）全部编译失败；每个 `__lr_*` 只生成一个 descriptor、一次 START、一段轮询；descriptor 位布局与 `docs/device/descriptor-spec.md` 一致。

### M7 端到端集成

- 驱动一次构建生成 Host 程序和独立 Device kernel 镜像；最小链接器完成布局/重定位和 kernel image 数据符号生成；Runtime 用 builtin 替换内部 volatile MMIO 实现，对外 API 不变。
- 验收：在仿真器跑通固定负载 `H2D(kernel/A/B) -> Scalar START -> BMM -> REQUANT -> RELU -> Scalar HALT -> D2H(C)`，结果与 CPU 参考一致；builtin 与 Runtime volatile 实现对照测试通过；移除/隔离的 LLVM/Clang 部分不再影响构建；补齐使用说明和阶段总结文档。

> M5 可在 M0/M1 冻结 IR 与接口契约后与 M2-M4 并行推进（IR 级测试不依赖后端机器码）；M6 依赖 M3/M4/M5 的接口，M7 作为总验收。

## 9. 规范对齐项（M0 必须处理）

| 项 | 当前文档现状 | 本计划采用 |
| --- | --- | --- |
| Device kernel 入口参数 | `cuda-style-impl-spec.md` §5.4：`r1` 为 Param 区地址，prologue 从参数块加载；`compiler-spec.md` §4.3 与旧 `runtime-spec.md` §3 仍写 `r1-r4` 直接传参 | 以 cuda-style 规范为准：`r1`=参数块、`r13`=栈顶、`r14`=返回地址；M0 同步修订另外两份文档 |
| Host launch API | cuda-style 使用 `lrLaunch`；旧 runtime-spec 使用 `lrLaunchKernel` | 对外以 `lrLaunch` 为准，旧 API 视为历史草案 |
| builtin 命名 | `compiler-spec.md` 用 `__builtin_lr_*`；cuda-style 用 `__lr_*` 高阶内建 | 两层并存：`__builtin_lr_*` 是低层 builtin；`__lr_*` 是 Clang 前端语义/CodeGen 展开的高阶内建 |
| kernel 退出语义 | cuda-style：正常返回 exit code 0，HALT；`device_exit(code)` 写 `r1` 再 HALT | 与 cuda-style 一致；Host 运行时收到非 0 exit code 映射为 `LR_ERROR_KERNEL` |
| ELF machine ID / 重定位编号 | 未定义 | 在 M2 目标文档中冻结，MC、链接器、测试共用 |
| LR32S 保留寄存器 | Device ABI：`r12=fp`、`r13=sp`、`r14=lr`、`r15=gp` | `r12-r15` 与 `r0` 不可由通用寄存器分配使用；如后续实现省略帧指针，再单独评估 `r12` |
| Clang 扩展接口 | 规范未限定前端实现 | 保留精简 Clang；双模式 `-mcpu=lr32i|lr32s`、`--host/--device`、kernel image 符号与参数块布局在 M0 冻结并写入本计划/README |
| 指针种类与显式转换 | cuda-style 要求地址空间检查与 `lrDevicePointer`/`lrHostPointer` | 用 Clang `SemaLoongRisc` 静态检查实现；显式转换作为 builtin 只改变分析种类，不生成指令 |

## 10. 测试矩阵

| 层次 | 测试内容 | 通过标准 |
| --- | --- | --- |
| 构建 | 精简树干净配置、构建 `clang`/`opt`/`llvm-as`/`llvm-dis`、运行选定 lit | 无多余 target/Clang 工具残留错误；`clang -cc1 -emit-llvm`、`opt`/`llvm-as`/`llvm-dis` 冒烟通过；lit 子集通过 |
| Clang 扩展 | 属性/关键字隔离、`<<<1,1>>>` 正负例、Host/Device 模式、指针种类与调用限制、参数块与 `lrLaunch` 降级 | 正例生成预期 LLVM IR；负例 `-verify` 诊断通过；非 LoongRisc 目标 C 编译冒烟不回归 |
| Clang Builtin | `__builtin_lr_*` -> intrinsic；`__lr_*` -> descriptor+start+error exit IR；`device.exit` 终止流 | IR 中 intrinsic 名称/属性正确；一次 `__lr_*` 只生成一个 descriptor/START/轮询；descriptor 位布局与规范逐字一致 |
| MC | 全部指令汇编/反汇编、保留位与立即数边界、往返编码 | 与 `encoding-table.md` 和 ISA 规范一致 |
| IR/优化 | builtin intrinsic 在 `opt -O2`、DCE、LICM、GVN 下保留；volatile 顺序 | 调用不被删/并/移，`FENCE` 在 START 之前，轮询循环保留 |
| CodeGen | ALU/访存/分支/调用/递归、调用约定、栈帧、大立即数、超范围分支 | MIR/汇编检查 + 仿真器执行结果一致 |
| LR32S | 禁用寄存器/指令/地址空间检查；参数块 prologue；位置无关镜像 | 反汇编扫描通过；kernel 在不同 Code 基址运行正确 |
| 驱动与链接 | Host/Device 两遍编译、kernel image 生成与符号绑定、重定位、ELF/raw 输出 | 独立构建 kernel 镜像 + Host 程序，符号和入口偏移正确，可加载到仿真器 |
| 端到端 | 固定 BMM/REQUANT/RELU 负载；builtin vs volatile Runtime 对照 | 仿真结果与 CPU 参考一致；两条路径结果/内存一致 |

## 11. 风险与应对

- **17.0.6 在现代工具链上构建不顺**：M0 先做基线验证；优先用兼容 CMake/policy 选项，不改上游；失败再切换 18.1.8。
- **Clang 构建体量大、时间变长**：只保留前端/驱动/代码生成/头文件/TableGen 等必需组件，关闭分析器/ARCMT/libclang，仅构建 `clang` 驱动目标；Release+Assertions；CI/本地分别缓存 `build/llvm`。
- **修改 Clang 解析器/Sema 引入回归**：所有改动由 `LoongRisc` 目标或 `LangOpts.LoongRisc` 隔离；遵循 CUDA/HIP 的现有文件模式（如 `ParseExprCXX.cpp`、`SemaCUDA.cpp`、`CGBuiltin.cpp`）；保留非 LoongRisc 目标的 C 冒烟测试；改动记录在 `CLANG_NOTES.md`。
- **裁剪过度导致通用代码编不过**：按目录分批删除，每批过 CMake + 冒烟 + lit 门禁；GlobalISel、DWARF 等侵入性大的部分可保留到目标跑通后再评估。
- **规范不一致导致 ABI 返工**：M0 必须先冻结 §9 的入口 ABI、命名、kernel image 符号约定和 ELF 常量；更新规范后再进 M3-M6。
- **单文件 Host/Device 双遍编译复杂**：明确每遍只生成对应函数；M0 冻结参数块布局、镜像元数据、链接器输入；先支持单文件，再补分离编译的跨文件引用。
- **指针种类分析误报/漏报**：规则集中在 `SemaLoongRisc`，用正负例矩阵覆盖；无法归类时要求显式 `lrDevicePointer`/`lrHostPointer`；后续再评估是否映射到 LLVM addrspace。
- **builtin 被优化删除/重排**：intrinsic 外部副作用属性 + `addrspace(2)` volatile MMIO + FENCE + 专门的 `opt -O2` 回归测试；任何新 builtin 先补内存副作用测试再实现。
- **设备 `HALT`/轮询控制流 lowering 复杂**：在 IR 层展开轮询 CFG，设备退出用受控的 noreturn intrinsic/终止伪指令处理；如 SelectionDAG 终止符建模遇阻，再评估后端伪指令方案。
- **分支范围与大栈帧**：M3 起用定向 MIR/汇编测试覆盖 `ADDI` imm16 和分支位移边界；必要时引入临时寄存器扩展和 veneer。

## 12. 立即行动清单

- [ ] M0：按 §3.2 拉取 LLVM `17.0.6`，验证当前主机工具链的 LLVM+Clang 基线构建与 `clang -cc1 -emit-llvm`。
- [ ] M0：确认并同步 §9 的规范冲突（优先修订 `compiler-spec.md` 和 `runtime-spec.md` 的 Device ABI/API 表述），冻结 Clang 扩展命令行、kernel image 符号和参数块约定。
- [ ] M0：创建 `compiler/llvm/SLIM_NOTES.md` 与 `CLANG_NOTES.md`，记录上游 commit、构建命令、精简批次、Clang 修改点和标签。
- [ ] M1：按 §4 完成第一批 LLVM 与 Clang 删除/CMake 收敛，构建 `clang`/`opt`/`llvm-as`/`llvm-dis` 并跑选定 lit。
- [ ] M2：建立 `LoongRisc` target 骨架，先让 `llvm-mc -triple=loongrisc` 跑通指令编码往返。
- [ ] M5（可与 M2-M4 并行）：实现 `LoongRiscTargetInfo`、Clang 工具链、属性/launch 语法、`SemaLoongRisc` 指针检查和头文件自动包含，先用 `clang -cc1 -emit-llvm` 验证 IR 与负例诊断。
- [ ] M3-M4：完成 Host/Device 后端代码生成与设备 ABI。
- [ ] M6-M7：实现 Clang builtin 降级和后端 builtin Pass，完成驱动两遍构建、链接、Runtime 替换和端到端仿真验收。
