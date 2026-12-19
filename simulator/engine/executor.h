#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "bus/system_bus.h"
#include "core/cpu.h"
#include "device/accelerator.h"
#include "image/program_image.h"
#include "isa/decoder.h"
#include "memory/device_sram.h"
#include "memory/host_memory.h"
#include "timing/timing.h"

namespace loongrisc {

class Simulator {
public:
  explicit Simulator(std::size_t memoryBytes);
  Simulator(std::size_t memoryBytes, std::size_t sramBytes);

  void loadProgramWords(const std::vector<std::uint32_t>& words,
                        std::uint32_t baseAddr = 0);
  bool loadImage(const ProgramImage& image);
  bool step(bool trace = false);
  void run(std::size_t maxSteps, bool trace = false);

  // 性能时序模型：enabled=false 时行为与功能仿真一致。
  void setTiming(const TimingConfig& timing) {
    timing_ = timing;
  }
  const TimingConfig& timing() const {
    return timing_;
  }
  const TimingStats& timingStats() const {
    return stats_;
  }
  void resetTimingStats() {
    stats_ = TimingStats{};
  }
  std::uint64_t cycles() const {
    return stats_.cycles;
  }
  // 推进 Device 的周期计数。timing 关闭时等价于 count 次功能 tick。
  void advanceCycles(std::uint64_t count);

  HostCore& state() {
    return state_;
  }
  const HostCore& state() const {
    return state_;
  }
  SystemBus& bus() {
    return bus_;
  }
  DeviceSram& sram() {
    return sram_;
  }
  HostMemory& dram() {
    return dram_;
  }
  const HostMemory& dram() const {
    return dram_;
  }
  AcceleratorDevice& device() {
    return device_;
  }

private:
  bool execute(const DecodedInstruction& insn, bool trace);
  bool stepTimed(bool trace);
  FaultCause faultFor(BusStatus status, bool store, bool fetch) const;
  HostMemory dram_;
  DeviceSram sram_;
  AcceleratorDevice device_;
  SystemBus bus_;
  HostCore state_;
  TimingConfig timing_;
  TimingStats stats_;
};

} // namespace loongrisc
