#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "functional/device.h"
#include "functional/device_sram.h"
#include "functional/host_core.h"
#include "functional/host_memory.h"
#include "functional/system_bus.h"
#include "image/program_image.h"
#include "isa/decoder.h"

namespace loongrisc {

// 功能黄金模型：逐条执行 Host 指令并推进功能 tick，不建模流水线和周期。
class FunctionalModel {
public:
  explicit FunctionalModel(std::size_t memoryBytes);
  FunctionalModel(std::size_t memoryBytes, std::size_t sramBytes);

  void loadProgramWords(const std::vector<std::uint32_t>& words,
                        std::uint32_t baseAddr = 0);
  bool loadImage(const ProgramImage& image);
  bool step(bool trace = false);
  void run(std::size_t maxSteps, bool trace = false);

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
  Device& device() {
    return device_;
  }

private:
  bool execute(const DecodedInstruction& insn, bool trace);
  FaultCause faultFor(BusStatus status, bool store, bool fetch) const;
  HostMemory dram_;
  DeviceSram sram_;
  Device device_;
  SystemBus bus_;
  HostCore state_;
};

} // namespace loongrisc
