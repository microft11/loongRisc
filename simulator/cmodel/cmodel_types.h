#pragma once

#include <cstdint>

namespace loongrisc {

// Simulator 的 cmodel 微架构参数。按全局时钟逐周期推进，周期数由流水阶段、
// 总线事务和 SRAM 端口争用自然产生；这里只描述各结构的固定延迟。
struct SimulatorConfig {
  // Host EX 阶段每条指令占用的周期数，最小为 1。
  std::uint32_t executeCycles = 1;

  // 总线事务周期。0 表示授权当周期完成。
  std::uint32_t dramReadLatency = 4;
  std::uint32_t dramWriteLatency = 2;
  std::uint32_t mmioLatency = 2;

  // Engine START 后到第一次操作前的周期数；0 表示下一周期即可开始操作。
  std::uint32_t engineStartCycles = 1;

  // Device SRAM 在背靠背切换使用者时的访问延迟（turnaround），0 表示无延迟。
  std::uint32_t sramAccessLatencyCycles = 0;

  // 每个基本操作的周期数，最小为 1。
  std::uint32_t dmaBeatCycles = 1;
  std::uint32_t matrixMacCycles = 1;
  std::uint32_t vectorElementCycles = 1;
  std::uint32_t scalarInstructionCycles = 1;
};

struct SimulatorStats {
  std::uint64_t cycles = 0;
  std::uint64_t instructionsRetired = 0;

  // Host 各阶段占用周期；Fetch/Memory 包含等待总线授权的周期。
  std::uint64_t hostFetchCycles = 0;
  std::uint64_t hostExecuteCycles = 0;
  std::uint64_t hostMemoryCycles = 0;
  std::uint64_t hostMmioCycles = 0;

  // Host 等待总线/DRAM 的周期，其中 busContentionCycles 是被 DMA 阻塞的部分。
  std::uint64_t hostStallCycles = 0;
  std::uint64_t fetchStallCycles = 0;
  std::uint64_t dataStallCycles = 0;
  std::uint64_t busContentionCycles = 0;

  // 单端口 SRAM 的占用周期，按获得端口的使用者分解。
  std::uint64_t sramPortCycles = 0;
  std::uint64_t sramMatrixCycles = 0;
  std::uint64_t sramVectorCycles = 0;
  std::uint64_t sramScalarCycles = 0;
  std::uint64_t sramDmaCycles = 0;

  // 各 Engine BUSY 周期；Scalar 因 M/V 占用 SRAM 暂停的周期单独统计。
  std::uint64_t dmaBusyCycles = 0;
  std::uint64_t matrixBusyCycles = 0;
  std::uint64_t vectorBusyCycles = 0;
  std::uint64_t scalarBusyCycles = 0;
  std::uint64_t scalarStallCycles = 0;
};

} // namespace loongrisc
