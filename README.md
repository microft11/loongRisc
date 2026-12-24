# loongRisc

LoongRisc 仿真器开发仓库。

## 文档导航

- `docs/README.md`：规范总览
- `docs/isa/isa-spec.md`：ISA 规范
- `docs/isa/encoding-table.md`：指令编码总表
- `docs/compiler/compiler-spec.md`：编译器规范
- `docs/compiler/llvm-plan.md`：LLVM 精简与编译器实现计划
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

- `compiler/`：精简后的 LLVM + Clang 开发树（保留通用 LLVM 核心和 Clang 前端，删除全部现有后端；说明与适配记录见 `compiler/README.md`、`compiler/SLIM_NOTES.md`）
- `scripts/build-compiler.sh`：配置并构建 `compiler/` 到 `build/llvm/`，同时生成 `build/llvm/compile_commands.json` 供 clangd 使用
- `simulator/`：仿真器代码（按模块拆分，`.h/.cc` 同目录，分层 CMake）
- `simulator/test/`：仿真器测试。`sim_ut.cc` 覆盖指令、总线、存储和各 Engine，`e2e_ut.cc` 覆盖端到端闭环
- `simulator/functional/`：功能黄金模型（无 SystemC、无时序）。每个硬件单元一个纯功能类：`host_core`/`host_memory`/`device_sram`/`system_bus`/`dma_engine`/`scalar_core`/`vector_engine`/`matrix_engine`/`accelerator`，顶层 `FunctionalModel`
- `simulator/cmodel/`：SystemC 周期模型。每个 `sc_module` 一个文件：`host_core_module`/`dram_module`/`sram_module`/`system_bus_module`/`mmio_module`/`dma_module`/`matrix_module`/`vector_module`/`scalar_module`/`device_module`，顶层 `Simulator`（`cmodel.cc` 只做装配）
- `simulator/isa/`：纯 ISA 解码（共享）
- `simulator/image/`：镜像加载（共享）

## clangd

- 仓库根 `.clangd`：使用相对路径 `CompilationDatabase: build`，首次配置仿真器后执行 `cmake -S . -B build` 会生成 `build/compile_commands.json`。
- `compiler/.clangd`：使用相对路径 `CompilationDatabase: ../build/llvm`，执行 `scripts/build-compiler.sh` 会生成 `build/llvm/compile_commands.json`，clangd 会自动索引 `compiler/` 下的 LLVM/Clang 源码。
- 无需在 `.clangd` 里写绝对路径或 `${CMAKE_SOURCE_DIR}`。

## 运行镜像

`loongrisc_sim` 使用 cmodel `Simulator` 运行镜像，接受小端原始 bin，或 ELF32 可执行文件。bin 默认从地址 0 开始执行；ELF 按程序头加载，并从 `e_entry` 进入。

```bash
./build/simulator/app/loongrisc_sim program.bin --trace
./build/simulator/app/loongrisc_sim program.elf --steps 100000 --dump 0x0:64
```

`--base` 只用于原始 bin；`--steps` 是最多推进的全局时钟周期数。停在 `HALT` 时进程返回 0，并打印 PC 和寄存器。

## C API

公开头文件为 `simulator/capi/loongrisc_sim.h`，提供 C ABI，封装 cmodel `Simulator`，便于 Runtime 用例或 Host 端测试直接驱动仿真器。

```c
#include <stdint.h>
#include <stddef.h>
#include "capi/loongrisc_sim.h"

int main(void) {
    lrSim *sim = lrSimCreate(NULL);
    if (sim == NULL) {
        return 1;
    }

    /* 直接把 Host 机器码装到 DRAM 0x0 并从那里执行。 */
    uint32_t program[] = {(0x01U << 26U) | (1U << 16U) | 7U,
                          (0x0FU << 26U) | 0x03U};
    lrSimLoadWords(sim, program, 2U, 0U);
    lrSimRun(sim, 1000U, 0);

    uint32_t r1 = 0;
    lrSimGetRegister(sim, 1U, &r1);

    /* 也可以直接走总线/MMIO 驱动 Device。 */
    uint32_t id = 0;
    lrSimMmioRead32(sim, 0xFFFF0000U, &id);
    lrSimWriteSram(sim, 0U, program, sizeof(program));
    lrSimDmaCopyToSram(sim, 0x200U, 0x40U, 16U);

    lrSimDestroy(sim);
    return r1 == 7U ? 0 : 1;
}
```

主要接口：

- 生命周期：`lrSimCreate/lrSimDestroy`
- 镜像：`lrSimLoadImage/lrSimLoadImageFile/lrSimLoadWords`
- 执行：`lrSimRun`（最多推进的周期数）、`lrSimStep`（推进一个全局时钟周期）、`lrSimTick`（推进指定周期数）
- 状态：`lrSimGetState/lrSimGetRegister/lrSimSetRegister`
- 内存：`lrSimReadDram*/lrSimWriteDram*`、`lrSimReadSram*/lrSimWriteSram*`
- 总线：`lrSimBusRead/lrSimBusWrite/lrSimMmioRead32/lrSimMmioWrite32`
- Device 辅助：`lrSimDeviceReset`、`lrSimDmaCopyToSram/lrSimDmaCopyFromSram/lrSimDmaFillSram`

CMake 目标为 `loongrisc_capi` 和 `loongrisc_cmodel`。C 代码调用时用 C++ 链接器链接静态库即可。同一进程内请顺序创建和使用 `lrSim` 实例，因为它们共享 SystemC 运行时。

### Simulator 周期模型（SystemC/TLM-2.0）

`Simulator` 是 cmodel 实现，位于 `simulator/cmodel/`，构建目标为 `loongrisc_cmodel`。Host 通过 TLM-2.0 socket 经 SystemBus 访问 DRAM/MMIO，`DeviceModule`（`simulator/device/`，目标 `loongrisc_device`）由 `sc_clock` 驱动单端口 SRAM 仲裁和 Engine FSM，各 Engine（`DmaModule/MatrixModule/VectorModule/ScalarModule`）都是 `sc_module` 并持有自己的时序。功能语义与功能黄金模型 `FunctionalModel`（`simulator/functional/functional_model.h`，目标 `loongrisc_functional`）共用 `decoder`、`host_ops` 和功能 Engine 实现。

构建需要 SystemC 3.0 和 TLM-2.0，macOS 可用 `brew install systemc` 安装。

```cpp
#include "cmodel/cmodel.h"

loongrisc::Simulator model(16 * 1024 * 1024);
loongrisc::SimulatorConfig config;
config.dramReadLatency = 4;
config.matrixMacCycles = 2;
model.setConfig(config);
model.loadImage(image);
model.runUntilHalt(1000000U);
const loongrisc::SimulatorStats& stats = model.stats();
// stats.cycles / hostFetchCycles / hostStallCycles / busContentionCycles /
// sramPortCycles / matrixBusyCycles / scalarStallCycles ...
```

配置字段、仲裁规则和周期统计见 `docs/simulator/simulator-spec.md` 第 7.1 节。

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

