#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "functional/system_bus.h"

namespace loongrisc {

enum class CoreStatus { Running, Halted, Fault };

enum class FaultCause : std::uint8_t {
  None = 0,
  IllegalInstruction = 1,
  InstructionMisaligned = 2,
  InstructionAccessFault = 3,
  LoadMisaligned = 4,
  LoadAccessFault = 5,
  StoreMisaligned = 6,
  StoreAccessFault = 7,
  EnvCall = 8,
  Breakpoint = 9,
  BusFault = 10,
};

class HostCore {
public:
  explicit HostCore(SystemBus& bus);

  std::uint32_t readReg(std::uint8_t idx) const;
  void writeReg(std::uint8_t idx, std::uint32_t value);
  void fault(FaultCause cause, std::uint32_t pc, std::uint32_t address);
  void halt();

  std::uint32_t pc = 0;
  CoreStatus status = CoreStatus::Running;
  FaultCause faultCause = FaultCause::None;
  std::uint32_t faultPc = 0;
  std::uint32_t faultAddress = 0;
  SystemBus& bus() {
    return bus_;
  }
  const SystemBus& bus() const {
    return bus_;
  }

  static constexpr std::size_t kRegisterCount = 32;

private:
  SystemBus& bus_;
  std::array<std::uint32_t, kRegisterCount> regs_{};
};

} // namespace loongrisc
