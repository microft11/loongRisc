#include "functional/host_core.h"

#include <stdexcept>

namespace loongrisc {

HostCore::HostCore(SystemBus& bus) : bus_(bus) {
  regs_.fill(0);
}

std::uint32_t HostCore::readReg(std::uint8_t idx) const {
  if (idx >= kRegisterCount) {
    throw std::runtime_error("invalid register index");
  }
  return regs_[idx];
}

void HostCore::writeReg(std::uint8_t idx, std::uint32_t value) {
  if (idx >= kRegisterCount) {
    throw std::runtime_error("invalid register index");
  }
  if (idx != 0) {
    regs_[idx] = value;
  }
}

void HostCore::fault(FaultCause cause, std::uint32_t atPc,
                     std::uint32_t address) {
  status = CoreStatus::Fault;
  faultCause = cause;
  faultPc = atPc;
  faultAddress = address;
  pc = atPc;
}

void HostCore::halt() {
  status = CoreStatus::Halted;
}

} // namespace loongrisc
