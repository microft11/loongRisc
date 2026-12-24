# LoongRisc LLVM/Clang 精简工作树

本目录是从 llvm-project 主分支（`24.0.0git`）精简得到的 LLVM + Clang 开发树，用于 LoongRisc 编译器教学与实现。

- 仅保留通用 LLVM 核心（IR、分析/标量优化、通用 CodeGen、MC、Support、TableGen）和精简后的 Clang 前端。
- 已删除全部 LLVM 后端实现、无关子项目、测试/文档/示例、JIT、无关工具等；已纳入主仓库 `loongRisc` 的 git 管理。
- 精简记录、保留范围和适配修改见 [SLIM_NOTES.md](SLIM_NOTES.md)。

## 构建

在仓库根目录执行：

```bash
scripts/build-compiler.sh
```

脚本会在 `build/llvm/` 配置并构建 `clang`、`opt`、`llc`、`llvm-as`、`llvm-dis`、`llvm-mc`、`llvm-objdump`、`llvm-config`，并生成 `build/llvm/compile_commands.json`（`compiler/.clangd` 已自动指向它，供 clangd 索引）。

手动配置的核心选项：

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
  -DCLANG_ENABLE_CIR=OFF
cmake --build build/llvm --target clang opt llc llvm-as llvm-dis llvm-mc llvm-objdump -j 8
```

当前没有启用 LLVM 后端。Clang 可以生成/优化 LLVM IR（`-S -emit-llvm`），但机器码后端（`-S` 汇编、`-c` 目标文件）要等 LoongRisc 后端加入 `LLVM_TARGETS_TO_BUILD` 后才可用。

## 验证示例

```bash
B=build/llvm/bin
$B/clang -target x86_64-apple-darwin -ffreestanding -S -emit-llvm hello.c -o hello.ll
$B/opt -passes='default<O2>' -S hello.ll -o hello.opt.ll
$B/llvm-as hello.opt.ll -o hello.bc
$B/llvm-dis hello.bc -o hello.dis.ll
```
