#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "bus/system_bus.h"
#include "core/cpu.h"
#include "device/accelerator.h"
#include "isa/decoder.h"
#include "memory/device_sram.h"
#include "memory/host_memory.h"

namespace loongrisc {

class Simulator {
public:
  explicit Simulator(std::size_t memoryBytes);

  void loadProgramWords(const std::vector<std::uint32_t>& words,
                        std::uint32_t baseAddr = 0);
  bool step(bool trace = false);
  void run(std::size_t maxSteps, bool trace = false);

  CpuState& state() {
    return state_;
  }
  const CpuState& state() const {
    return state_;
  }
  SystemBus& bus() {
    return bus_;
  }
  DeviceSram& sram() {
    return sram_;
  }
  AcceleratorDevice& device() {
    return device_;
  }

private:
  bool execute(const DecodedInstruction& insn, bool trace);
  FaultCause faultFor(BusStatus status, bool store, bool fetch) const;
  HostMemory dram_;
  DeviceSram sram_;
  AcceleratorDevice device_;
  SystemBus bus_;
  CpuState state_;
};

} // namespace loongrisc
