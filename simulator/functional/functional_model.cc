#include "functional/functional_model.h"

#include <cstdint>

#include "functional/host_ops.h"

namespace loongrisc {

FunctionalModel::FunctionalModel(std::size_t memoryBytes)
    : FunctionalModel(memoryBytes, DeviceSram::kDefaultBytes) {}

FunctionalModel::FunctionalModel(std::size_t memoryBytes, std::size_t sramBytes)
    : dram_(memoryBytes), sram_(sramBytes), device_(sram_, dram_), bus_(dram_),
      state_(bus_) {
  bus_.attach(device_);
}

FaultCause FunctionalModel::faultFor(BusStatus status, bool store,
                                     bool fetch) const {
  if (status == BusStatus::Misaligned) {
    if (fetch) {
      return FaultCause::InstructionMisaligned;
    }
    return store ? FaultCause::StoreMisaligned : FaultCause::LoadMisaligned;
  }
  if (status == BusStatus::SlaveError || status == BusStatus::Prohibited) {
    return FaultCause::BusFault;
  }
  if (fetch) {
    return FaultCause::InstructionAccessFault;
  }
  return store ? FaultCause::StoreAccessFault : FaultCause::LoadAccessFault;
}

void FunctionalModel::loadProgramWords(const std::vector<std::uint32_t>& words,
                                       std::uint32_t baseAddr) {
  std::uint32_t addr = baseAddr;
  for (std::uint32_t word : words) {
    const BusResponse response = bus_.access(
        BusRequest{SystemBus::kCoreData, addr, BusSize::Word, true, word});
    if (response.status != BusStatus::Ok) {
      state_.fault(faultFor(response.status, true, false), baseAddr, addr);
      return;
    }
    addr += 4U;
  }
  state_.pc = baseAddr;
  state_.status = CoreStatus::Running;
}

bool FunctionalModel::loadImage(const ProgramImage& image) {
  for (const MemorySegment& segment : image.segments) {
    std::uint32_t addr = segment.address;
    std::size_t index = 0;
    while (index < segment.bytes.size()) {
      const std::size_t remaining = segment.bytes.size() - index;
      BusSize size = BusSize::Byte;
      std::uint32_t value = segment.bytes[index];
      if ((addr & 3U) == 0U && remaining >= 4U) {
        size = BusSize::Word;
        value = static_cast<std::uint32_t>(segment.bytes[index]) |
                (static_cast<std::uint32_t>(segment.bytes[index + 1U]) << 8U) |
                (static_cast<std::uint32_t>(segment.bytes[index + 2U]) << 16U) |
                (static_cast<std::uint32_t>(segment.bytes[index + 3U]) << 24U);
      } else if ((addr & 1U) == 0U && remaining >= 2U) {
        size = BusSize::Half;
        value = static_cast<std::uint32_t>(segment.bytes[index]) |
                (static_cast<std::uint32_t>(segment.bytes[index + 1U]) << 8U);
      }
      const BusResponse response = bus_.access(
          BusRequest{SystemBus::kCoreData, addr, size, true, value});
      if (response.status != BusStatus::Ok) {
        state_.fault(faultFor(response.status, true, false), image.entry, addr);
        return false;
      }
      const auto width = static_cast<std::uint32_t>(size);
      addr += width;
      index += width;
    }
  }
  if ((image.entry & 3U) != 0U) {
    state_.fault(FaultCause::InstructionMisaligned, image.entry, image.entry);
    return false;
  }
  state_.pc = image.entry;
  state_.status = CoreStatus::Running;
  state_.faultCause = FaultCause::None;
  state_.faultPc = 0;
  state_.faultAddress = 0;
  return true;
}

bool FunctionalModel::step(bool trace) {
  if (state_.status != CoreStatus::Running) {
    return false;
  }
  device_.setTrace(trace);
  if ((state_.pc & 3U) != 0U) {
    state_.fault(FaultCause::InstructionMisaligned, state_.pc, state_.pc);
    device_.setTrace(false);
    return false;
  }
  const BusResponse fetched = bus_.access(BusRequest{
      SystemBus::kCoreInstruction, state_.pc, BusSize::Word, false, 0});
  if (fetched.status != BusStatus::Ok) {
    state_.fault(faultFor(fetched.status, false, true), state_.pc, state_.pc);
    device_.setTrace(false);
    return false;
  }
  const std::uint32_t raw = fetched.data;
  const bool retired = execute(decode(raw), trace);
  device_.tick();
  device_.setTrace(false);
  return retired;
}

void FunctionalModel::run(std::size_t maxSteps, bool trace) {
  for (std::size_t i = 0; i < maxSteps && state_.status == CoreStatus::Running;
       ++i) {
    if (!step(trace)) {
      return;
    }
  }
}

bool FunctionalModel::execute(const DecodedInstruction& insn, bool trace) {
  HostExecResult result = beginHostInstruction(state_, insn, trace);
  switch (result.kind) {
  case HostExecResult::Kind::Retired:
    return true;
  case HostExecResult::Kind::Halted:
  case HostExecResult::Kind::Faulted:
    return false;
  case HostExecResult::Kind::NeedMemory: {
    const HostMemRequest& memory = result.memory;
    const BusResponse response = bus_.access(
        BusRequest{SystemBus::kCoreData, memory.addr, memory.size,
                   memory.kind == HostMemKind::Store, memory.storeValue});
    commitHostMemory(state_, result, response);
    return response.status == BusStatus::Ok;
  }
  }
  return false;
}

} // namespace loongrisc
