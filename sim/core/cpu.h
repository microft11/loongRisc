#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace loongrisc {

enum class AccessStatus { Ok, Misaligned, OutOfBounds };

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

class Memory {
public:
  explicit Memory(std::size_t bytes);

  AccessStatus loadByte(std::uint32_t addr, std::uint8_t* value) const;
  AccessStatus loadHalf(std::uint32_t addr, std::uint16_t* value) const;
  AccessStatus loadWord(std::uint32_t addr, std::uint32_t* value) const;
  AccessStatus storeByte(std::uint32_t addr, std::uint8_t value);
  AccessStatus storeHalf(std::uint32_t addr, std::uint16_t value);
  AccessStatus storeWord(std::uint32_t addr, std::uint32_t value);
  std::size_t size() const {
    return data_.size();
  }

private:
  AccessStatus check(std::uint32_t addr, std::uint32_t width) const;
  std::vector<std::uint8_t> data_;
};

class CpuState {
public:
  explicit CpuState(std::size_t memoryBytes);

  std::uint32_t readReg(std::uint8_t idx) const;
  void writeReg(std::uint8_t idx, std::uint32_t value);
  void fault(FaultCause cause, std::uint32_t pc, std::uint32_t address);
  void halt();

  std::uint32_t pc = 0;
  CoreStatus status = CoreStatus::Running;
  FaultCause faultCause = FaultCause::None;
  std::uint32_t faultPc = 0;
  std::uint32_t faultAddress = 0;
  Memory memory;

  static constexpr std::size_t kRegisterCount = 32;

private:
  std::array<std::uint32_t, kRegisterCount> regs_{};
};

} // namespace loongrisc
