#pragma once

#include <cstdint>

namespace loongrisc {

// 性能时序模型配置。enabled=false 时保持功能仿真行为不变。
// 除布尔开关外，字段单位都是周期。0 表示不增加该阶段延迟。
struct TimingConfig {
  bool enabled = false;

  // Host Core：每条指令固定发射周期、取指周期。
  std::uint32_t hostIssueCycles = 1;
  std::uint32_t hostFetchCycles = 1;

  // Host 访存：Load/Store 固定开销，加上目标存储延迟。
  std::uint32_t hostLoadStoreCycles = 1;
  std::uint32_t dramLatencyCycles = 8;
  std::uint32_t mmioLatencyCycles = 4;

  // DMA 占用 SystemBus 时，Host 访问 DRAM 的额外仲裁等待。
  std::uint32_t busContentionCycles = 2;

  // Device Engine 吞吐：每个操作之间的间隔周期。
  std::uint32_t dmaWordCycles = 1;
  std::uint32_t scalarInstructionCycles = 1;
  std::uint32_t matrixMacCycles = 4;
  std::uint32_t vectorElementCycles = 1;

  // Engine START 后到第一次操作之前的固定启动周期。
  std::uint32_t engineStartCycles = 4;
};

// 全局周期和分解统计。cycles 覆盖一次运行的总 Host 周期；
// 其余 Device busy 周期是 cycles 中的并行占用，不应再相加到 cycles。
struct TimingStats {
  std::uint64_t cycles = 0;
  std::uint64_t hostInstructions = 0;
  std::uint64_t hostInstructionCycles = 0;
  std::uint64_t hostFetchCycles = 0;
  std::uint64_t hostMemoryCycles = 0;
  std::uint64_t hostMmioCycles = 0;
  std::uint64_t hostBusContentionCycles = 0;
  std::uint64_t dmaBusyCycles = 0;
  std::uint64_t matrixBusyCycles = 0;
  std::uint64_t vectorBusyCycles = 0;
  std::uint64_t scalarBusyCycles = 0;
};

} // namespace loongrisc
