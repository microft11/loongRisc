#include "core/cpu.h"

#include <stdexcept>

namespace loongrisc {

Memory::Memory(std::size_t bytes) : data_(bytes, 0) {}

AccessStatus Memory::check(std::uint32_t addr, std::uint32_t width) const {
  if (width == 2U && (addr & 1U) != 0U) {
    return AccessStatus::Misaligned;
  }
  if (width == 4U && (addr & 3U) != 0U) {
    return AccessStatus::Misaligned;
  }
  if (static_cast<std::uint64_t>(addr) + width > data_.size()) {
    return AccessStatus::OutOfBounds;
  }
  return AccessStatus::Ok;
}

AccessStatus Memory::loadByte(std::uint32_t addr, std::uint8_t* value) const {
  const AccessStatus status = check(addr, 1U);
  if (status == AccessStatus::Ok) {
    *value = data_[addr];
  }
  return status;
}

AccessStatus Memory::loadHalf(std::uint32_t addr, std::uint16_t* value) const {
  const AccessStatus status = check(addr, 2U);
  if (status == AccessStatus::Ok) {
    *value = static_cast<std::uint16_t>(data_[addr]) |
             static_cast<std::uint16_t>(data_[addr + 1U] << 8U);
  }
  return status;
}

AccessStatus Memory::loadWord(std::uint32_t addr, std::uint32_t* value) const {
  const AccessStatus status = check(addr, 4U);
  if (status == AccessStatus::Ok) {
    *value = static_cast<std::uint32_t>(data_[addr]) |
             (static_cast<std::uint32_t>(data_[addr + 1U]) << 8U) |
             (static_cast<std::uint32_t>(data_[addr + 2U]) << 16U) |
             (static_cast<std::uint32_t>(data_[addr + 3U]) << 24U);
  }
  return status;
}

AccessStatus Memory::storeByte(std::uint32_t addr, std::uint8_t value) {
  const AccessStatus status = check(addr, 1U);
  if (status == AccessStatus::Ok) {
    data_[addr] = value;
  }
  return status;
}

AccessStatus Memory::storeHalf(std::uint32_t addr, std::uint16_t value) {
  const AccessStatus status = check(addr, 2U);
  if (status == AccessStatus::Ok) {
    data_[addr] = static_cast<std::uint8_t>(value & 0xFFU);
    data_[addr + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
  }
  return status;
}

AccessStatus Memory::storeWord(std::uint32_t addr, std::uint32_t value) {
  const AccessStatus status = check(addr, 4U);
  if (status == AccessStatus::Ok) {
    data_[addr] = static_cast<std::uint8_t>(value & 0xFFU);
    data_[addr + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    data_[addr + 2U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    data_[addr + 3U] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
  }
  return status;
}

CpuState::CpuState(std::size_t memoryBytes) : memory(memoryBytes) {
  regs_.fill(0);
}

std::uint32_t CpuState::readReg(std::uint8_t idx) const {
  if (idx >= kRegisterCount) {
    throw std::runtime_error("invalid register index");
  }
  return regs_[idx];
}

void CpuState::writeReg(std::uint8_t idx, std::uint32_t value) {
  if (idx >= kRegisterCount) {
    throw std::runtime_error("invalid register index");
  }
  if (idx != 0) {
    regs_[idx] = value;
  }
}

void CpuState::fault(FaultCause cause, std::uint32_t atPc,
                     std::uint32_t address) {
  status = CoreStatus::Fault;
  faultCause = cause;
  faultPc = atPc;
  faultAddress = address;
  pc = atPc;
}

void CpuState::halt() {
  status = CoreStatus::Halted;
}

} // namespace loongrisc
