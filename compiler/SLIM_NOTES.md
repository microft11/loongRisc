# LLVM/Clang 精简记录

- 来源：`/Users/ls/Downloads/llvm-project-main.zip`（llvm-project main 分支，`LLVM_VERSION_MAJOR=24`，`LLVM_VERSION_MINOR=0`，`LLVM_VERSION_PATCH=0`，版本串 `24.0.0git`）
- 精简前：约 4.3 GB（包含全部子项目与后端）
- 精简后：约 155 MB（仅源码，不含构建目录）
- 构建目录：仓库内 `build/llvm/`（由 `scripts/build-compiler.sh` 配置构建，已被 `.gitignore` 的 `build/` 忽略）
- 结论：保留 Clang 前端，删除所有现有 LLVM 后端；当前可构建并运行 `clang`（生成/优化 LLVM IR）、`opt`、`llc`、`llvm-as`、`llvm-dis`、`llvm-mc`、`llvm-objdump`、`llvm-config`、`llvm-tblgen`、`clang-tblgen` 等。

## 已删除内容

### 顶层

- 整个子项目：`bolt`、`clang-tools-extra`、`compiler-rt`、`cross-project-tests`、`flang`、`flang-rt`、`libc`、`libclc`、`libcxx`、`libcxxabi`、`libsycl`、`libunwind`、`lld`、`lldb`、`llvm-libgcc`、`mlir`、`offload`、`openmp`、`orc-rt`、`polly`、`runtimes`、`third-party`（后仅恢复 `third-party/siphash/include/siphash/SipHash.h` 作为 LLVMSupport 的 header-only 依赖）、`utils`。
- CI / VCS / 社区元数据：`.ci`、`.github`、`.gitignore`、`.gitattributes`、`.git-blame-ignore-revs`、`.mailmap`、`.clang-format`、`.clang-format-ignore`、`.clang-tidy`、`CODE_OF_CONDUCT.md`、`CONTRIBUTING.md`、`SECURITY.md`、`pyproject.toml`、所有 `.DS_Store`。

### LLVM

- 全部后端实现：`llvm/lib/Target/{AArch64,AMDGPU,ARC,ARM,AVR,BPF,CSKY,DirectX,Hexagon,Lanai,LoongArch,M68k,MSP430,Mips,NVPTX,PISA,PowerPC,RISCV,SPIRV,Sparc,SystemZ,VE,WebAssembly,X86,XCore,Xtensa}`。
  - 保留 `llvm/lib/Target/` 下的通用 `Target`/`TargetMachine`/`TargetLoweringObjectFile` 等基础文件，供后续实现 LoongRisc 后端。
  - 为维持 Clang `TargetInfo`/`TargetParser` 对部分架构信息表的查询，只保留了 `llvm/lib/Target/{AArch64,AMDGPU,AVR,PISA,PowerPC,RISCV,Sparc}` 下与 TargetParser 相关的最小 `.td` 文件集合（共 36 个 `.td`，不编译后端）。
- 测试/文档/示例/基准/绑定：`llvm/test`（7.6 万项）、`llvm/unittests`、`llvm/docs`、`llvm/examples`、`llvm/benchmarks`、`llvm/bindings`、`llvm/projects`、`llvm/runtimes`。
- 库：`ExecutionEngine`（含 JIT/Orc/Interpreter）、`FuzzMutate`、`Fuzzer`、`MCA`、`ObjCopy`、`ObjectYAML`（仅保留 `llvm/include/llvm/ObjectYAML/YAML.h` 供 CGData 使用）、`Debuginfod` 保留（llvm-objdump 需要）、`HTTP` 保留（同上）、`CAS`、`SandboxIR`、`SandboxVectorizer`（并移除 `PassRegistry.def`/`PassBuilder.cpp`/`VectorizeOptions` 中的引用）、`Telemetry`、`TextAPI` 保留（Object/TAPI 使用）、`LineEditor`、`ToolDrivers`、`UBAwareInterpreter`、`DWP`、`DWARFLinker`、`DTLTO`、`WindowsManifest`、`Testing`。
- 工具（`llvm/tools`）：仅保留 `llvm-as`、`llvm-dis`、`opt`、`llc`、`llvm-mc`、`llvm-objdump`、`llvm-config`。
- 工具脚本（`llvm/utils`）：仅保留 `TableGen`、`lit`、`FileCheck`、`count`、`not`、`split-file`、`llvm-lit`。
- 其他：删除 `llvm/resources`（Windows 版本资源脚本，macOS/非 Windows 构建不需要）、`llvm/configure`、`CMakePresets.json`、`CREDITS.TXT`、`Maintainers.md`、`RELEASE_TESTERS.TXT` 等开发元数据。

### Clang

- 工具（`clang/tools`）：仅保留 `driver`；删除 `clang-format`、`clang-refactor`、`clang-repl`、`clang-scan-deps`、`clang-offload-*`、`clang-linker-wrapper`、`clang-fuzzer`、`diagtool`、`libclang`、`c-index-test`、`scan-build*`、`cir-*`、`clang-ssaf-*` 等。
- 库（`clang/lib`）：
  - 删除 `StaticAnalyzer`（含 Checkers/Core/Frontend；仅保留 `clang/include/clang/StaticAnalyzer/{Core/AnalyzerOptions.h,Core/AnalyzerOptions.def,Core/Analyses.def,Checkers/{CMakeLists.txt,CheckerBase.td,Checkers.td}}` 供前端选项解析与 `Options.td` 生成使用）、`Format`、`Tooling`、`Index`、`IndexSerialization`、`InstallAPI`、`ExtractAPI`、`DependencyScanning`、`DirectoryWatcher`、`UnifiedSymbolResolution`、`Interpreter`、`CIR`、`ScalableStaticAnalysis`、`CrossTU`、`Rewrite`（含 `Frontend/Rewrite`）、`Testing`、`Analysis/FlowSensitive`（仅保留 `clang/include/clang/Analysis/FlowSensitive/DataflowWorklist.h`）、`Analysis/plugins`、`ASTMatchers/Dynamic`。
  - 保留：`Headers`（仅 40 个 freestanding core headers）、`Basic`、`Lex`、`Parse`、`AST`、`ASTMatchers`、`Analysis`（含 `LifetimeSafety`）、`Sema`、`CodeGen`、`CodeGenUtils`、`Frontend`、`FrontendTool`、`Driver`、`Options`、`Serialization`、`Edit`、`APINotes`、`Support`。
- 测试/文档/示例/绑定/`www`/`runtime` 全部删除；`clang/utils` 仅保留 `TableGen`。
- `clang/include/clang-c` 保留（Clang `ASTUnit.h` 依赖 `clang-c/Index.h`）。

## 为适配裁剪而做的源码/CMake 修改

为了方便以后移入主项目后复查：

1. `llvm/CMakeLists.txt`
   - `LLVM_ALL_PROJECTS` 只保留 `clang`；删除 flang/libc/runtimes 相关默认逻辑。
   - `LLVM_ALL_TARGETS` 与 `LLVM_ALL_EXPERIMENTAL_TARGETS` 置空，`LLVM_TARGETS_TO_BUILD` 默认空。
   - 默认关闭 tests/examples/benchmarks/docs/runtimes/bindings/telemetry、zlib/zstd/libxml2/libedit/libpfm 等；移除 libc common utils 的强制检查与 `projects`/`PerfectShuffle`/`UnicodeData`/`yaml-bench`/`mlgo-utils`/`llvm-test-mustache-spec`/`llvm-locstats` 构建项。
   - `CLANG_ENABLE_CIR` 默认关闭。
   - 只保留 `FileCheck`/`count`/`not`/`split-file` 作为核心 utils。
2. `llvm/lib/CMakeLists.txt`：移除已删除库的 `add_subdirectory`。
3. `llvm/tools/CMakeLists.txt`：改为只添加保留的 7 个工具和 `clang` 外部项目。
4. `llvm/tools/llvm-config/CMakeLists.txt`：移除对已删除 `LLVMWindowsManifest` 的属性读取。
5. `llvm/lib/Support/APFloat.cpp`：因 `libc` 子项目被删，将原来依赖 libc `shared/math.h` 的 `exp/expf` 改为标准库 `<cmath>`/`<cfenv>`（仅用于常量折叠的浮点 exp，v1 编译器主体是整数）。
6. `llvm/lib/Support/CMakeLists.txt`：仅保留 `third-party/siphash/include` 头文件路径（`SipHash.cpp`/`SipHash.h` 已从原始 zip 恢复原样）。
7. `llvm/include/llvm/TargetParser/CMakeLists.txt`：保持原样；从原始 zip 恢复其依赖的 36 个 TargetParser `.td` 文件，使 `target_parser_gen` 可生成。
8. `llvm/lib/Transforms/Vectorize/{CMakeLists.txt,VectorizeOptions.h,VectorizeOptions.cpp}`、`llvm/lib/Passes/{PassBuilder.cpp,PassRegistry.def}`：移除 SandboxVectorizer/SandboxIR 相关引用。
9. `clang/CMakeLists.txt`：默认关闭静态分析器（`CLANG_ENABLE_STATIC_ANALYZER=OFF`），移除 `runtime`、`utils/perf-training`、`utils/hmaptool` 子目录。
10. `clang/lib/CMakeLists.txt`、`clang/tools/CMakeLists.txt`、`clang/lib/{Analysis,ASTMatchers,Frontend}/CMakeLists.txt`、`clang/include/clang/CMakeLists.txt`：移除已删除库/工具的子目录项，仅保留 `driver` 工具。
11. `clang/lib/FrontendTool/CMakeLists.txt`：`clangFrontendTool` 只链接 `clangBasic/clangCodeGen/clangDriver/clangOptions/clangFrontend`。
12. `clang/lib/Driver/CMakeLists.txt`：移除 `ModulesDriver.cpp` 与 `clangDependencyScanning`/`clangScalableStaticAnalysis*` 链接库；`clang/lib/Driver/ModulesDriver.cpp` 与 `clang/include/clang/Driver/ModulesDriver.h` 删除。
13. `clang/lib/Driver/Driver.cpp`：移除 modules driver（`-fmodules-driver` 实现）和 `--ssaf-list-*` 相关代码/头文件引用。
14. `clang/lib/FrontendTool/ExecuteCompilerInvocation.cpp`：移除 StaticAnalyzer/ExtractAPI/SSAF/Rewrite 相关的 action 头文件和包装逻辑；这些 frontend action 在裁剪后统一返回“action not available”诊断。
15. `clang/lib/Headers/CMakeLists.txt`：重写为只复制/安装 `core_files`（40 个 freestanding 头文件），删除其余架构/GPU/OpenCL/CUDA/HIP/C++ wrapper 头文件。
16. 保留 `clang/include/clang/StaticAnalyzer/Core` 的 3 个头/def 文件与 `Checkers` 的 TableGen 输入，使 `CompilerInvocation.cpp` 的 analyzer options 解析和 `Options.td` 生成仍可编译链接（不链接静态分析库）。

## 验证结果

在仓库根目录使用 `scripts/build-compiler.sh` 配置并构建到 `build/llvm/`（等价命令见 `compiler/README.md`）：

```bash
JOBS=8 scripts/build-compiler.sh
# 或手动：
cmake -S compiler/llvm -B build/llvm \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DLLVM_ENABLE_ASSERTIONS=ON \
  -DLLVM_ENABLE_PROJECTS=clang -DLLVM_TARGETS_TO_BUILD="" \
  -DLLVM_INCLUDE_TESTS=OFF -DLLVM_INCLUDE_EXAMPLES=OFF \
  -DLLVM_INCLUDE_BENCHMARKS=OFF -DLLVM_INCLUDE_DOCS=OFF \
  -DLLVM_INCLUDE_RUNTIMES=OFF -DLLVM_ENABLE_BINDINGS=OFF \
  -DLLVM_ENABLE_ZLIB=OFF -DLLVM_ENABLE_ZSTD=OFF \
  -DLLVM_ENABLE_LIBXML2=OFF -DLLVM_ENABLE_LIBEDIT=OFF \
  -DLLVM_ENABLE_LIBPFM=OFF -DLLVM_ENABLE_CURL=OFF -DLLVM_ENABLE_HTTPLIB=OFF
cmake --build build/llvm \
  --target clang opt llc llvm-as llvm-dis llvm-mc llvm-objdump llvm-config -j 8
```

- `compiler/.clangd` 指向 `../build/llvm`，`build/llvm/compile_commands.json` 生成后 clangd 即可索引 `compiler/` 下的 LLVM/Clang 源码。
- `compiler/` 目录已纳入主仓库 git 跟踪；主仓库 `scripts/format.sh` 同样会格式化其下源码。

冒烟测试：

- `clang -target x86_64-apple-darwin -ffreestanding -S -emit-llvm` 成功生成 LLVM IR，并能找到精简后的 resource headers（`stdint.h`/`stddef.h`）。
- `opt -passes='default<O2>'` 和 `opt -passes=mem2reg` 成功；由于没有后端，`opt` 打印无法创建 TargetMachine 的 warning，但不影响 IR 优化。
- `llvm-as` -> `llvm-dis` 编解码成功（仅 `ModuleID` 与 pred 打印顺序等非语义差异）。
- `llvm-objdump`/`llvm-mc`/`llc` 可运行；`llc` 当前无注册目标（`Default target:` 为空），与 `-DLLVM_TARGETS_TO_BUILD=""` 一致。
- `clang -c` 当前预期报 `no targets are registered`，属于后端尚未加入 LoongRisc 时的预期状态。

## 后续添加 LoongRisc 后端时

- 在 `llvm/lib/Target/LoongRisc/` 添加目标实现；
- 在 `llvm/CMakeLists.txt` 的 `LLVM_ALL_TARGETS` 加入 `LoongRisc`，然后配置 `-DLLVM_TARGETS_TO_BUILD=LoongRisc`（或在实现完成后设默认值）；
- 在 `llvm/lib/Target/CMakeLists.txt` 的循环会自动 `add_subdirectory(LoongRisc)`；
- Clang 侧新增 `clang/lib/Basic/Targets/LoongRisc.{h,cpp}`、Driver toolchain、属性/launch/builtin 扩展即可；`clang/include/clang/StaticAnalyzer` 目前只保留 options 生成所需的最小文件，后续如需自定义 Sema 可放在 `clang/lib/Sema/SemaLoongRisc.*` 等新文件。
- 本次未将这些新增功能加入；等主项目迁移后再按 `docs/compiler/llvm-plan.md` 的 M2+ 里程碑推进。
