#pragma once

#include <cstddef>
#include <cstdint>

#include "cmodel/cmodel_types.h"
#include "cmodel/device_module.h"
#include "functional/device_sram.h"
#include "functional/host_core.h"
#include "functional/host_memory.h"
#include "functional/system_bus.h"
#include "image/program_image.h"

namespace loongrisc {

// 基于 SystemC/TLM-2.0 的 Simulator 实现：
// Host 通过 TLM-2.0 socket 经 SystemBus 访问 DRAM/MMIO；
// Device 是 SystemC 模块 DeviceModule（含各 Engine 独立时序）。
// 功能语义与功能黄金模型 FunctionalModel 共用 functional/ 下的 Engine。
//
// 注意：SystemC 内核每个进程只允许一次 elaboration，所有 Simulator 实例共享
// 同一个 SystemC 运行时；请按顺序使用 Simulator 实例。
class Simulator {
public:
  explicit Simulator(std::size_t memoryBytes);
  Simulator(std::size_t memoryBytes, std::size_t sramBytes);
  ~Simulator();
  Simulator(const Simulator&) = delete;
  Simulator& operator=(const Simulator&) = delete;

  void setConfig(const SimulatorConfig& config);
  const SimulatorConfig& config() const;

  bool loadProgramWords(const std::vector<std::uint32_t>& words,
                        std::uint32_t baseAddr = 0);
  bool loadImage(const ProgramImage& image);

  // 推进一个全局时钟周期。
  void tick(bool trace = false);
  void runCycles(std::uint64_t maxCycles, bool trace = false);
  // 运行到 Host HALT/FAULT 或达到周期上限。
  bool runUntilHalt(std::uint64_t maxCycles, bool trace = false);
  bool hostStopped() const;

  const SimulatorStats& stats() const;
  void resetStats();
  std::uint64_t cycle() const;

  HostCore& state();
  const HostCore& state() const;
  SystemBus& bus();
  HostMemory& dram();
  const HostMemory& dram() const;
  DeviceSram& sram();
  DeviceModule& device();
};

} // namespace loongrisc
