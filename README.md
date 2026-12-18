# loongRisc

LoongRisc 仿真器开发仓库。

## 文档导航

- `docs/README.md`：规范总览
- `docs/isa/isa-spec.md`：ISA 规范
- `docs/isa/encoding-table.md`：指令编码总表
- `docs/compiler/compiler-spec.md`：编译器规范
- `docs/simulator/simulator-spec.md`：仿真器规范
- `docs/memory/host-dram-spec.md`：Host DRAM 规范
- `docs/memory/system-bus-spec.md`：SystemBus 规范
- `docs/memory/device-sram-spec.md`：Device SRAM 规范
- `docs/device/mmio-status-spec.md`：MMIO 状态框架规范
- `docs/device/scalar-core-spec.md`：Device Scalar Core 规范
- `docs/device/descriptor-spec.md`：M/V Descriptor 规范
- `docs/device/dma-engine-spec.md`：DMA Engine 规范
- `docs/device/vector-engine-spec.md`：Vector Engine 规范
- `docs/device/matrix-engine-spec.md`：Matrix Engine 规范
- `docs/hardware/hardware-architecture.md`：异构设备硬件架构规范
- `docs/runtime/runtime-spec.md`：异构 Runtime 规范
- `docs/programming/cuda-style-impl-spec.md`：CUDA 风格编程实现规范
- `docs/development/development-plan.md`：开发计划

## 代码结构

- `sim/`：仿真器代码（按模块拆分，`.h/.cc` 同目录，分层 CMake）
- `sim/test/`：仿真器测试。`sim_ut.cc` 覆盖指令、总线、存储和各 Engine，`e2e_ut.cc` 覆盖端到端闭环

## clangd

配置在 `.clangd`：使用相对路径 `CompilationDatabase: build`。首次配置工程后执行 `cmake -S . -B build` 会生成 `build/compile_commands.json`，无需在 `.clangd` 里写绝对路径或 `${CMAKE_SOURCE_DIR}`。

## 运行测试

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## 代码格式化（clang-format）

- 风格配置文件：`.clang-format`
- 手动格式化：`./scripts/format.sh`
- 仅检查格式：`./scripts/format-check.sh`
- 脚本会扫描已追踪和未追踪源码（自动排除 `.gitignore`）
- CMake 目标：
  - `cmake --build build --target format`
  - `cmake --build build --target format-check`

### Push 前自动格式化与检查

执行一次安装 hook：

```bash
./scripts/install-git-hooks.sh
```

之后每次 `git push` 前会自动执行：

1. `clang-format` 自动格式化
2. 若产生改动则阻止 push（提醒你先提交格式化结果）
3. 无改动则允许 push

## 编译方式

```bash
cmake -S . -B build
cmake --build build
```

