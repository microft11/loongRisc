#include "engine/executor.h"

#include <cstdint>

#include "device/trace.h"

namespace loongrisc {
namespace {
std::uint32_t addressOf(const HostCore& state, std::uint8_t rs,
                        std::uint16_t imm16) {
  return state.readReg(rs) + static_cast<std::uint32_t>(signExtend16(imm16));
}

std::uint32_t branchTarget(std::uint32_t pc, std::uint16_t imm16) {
  const std::int64_t target =
      static_cast<std::int64_t>(pc) + 4 +
      (static_cast<std::int64_t>(signExtend16(imm16)) << 2);
  return static_cast<std::uint32_t>(target);
}

bool isLoad(Op op) {
  return op == Op::kLb || op == Op::kLbu || op == Op::kLh || op == Op::kLhu ||
         op == Op::kLw;
}

bool isStore(Op op) {
  return op == Op::kSb || op == Op::kSh || op == Op::kSw;
}

} // namespace

Simulator::Simulator(std::size_t memoryBytes)
    : Simulator(memoryBytes, DeviceSram::kDefaultBytes) {}

Simulator::Simulator(std::size_t memoryBytes, std::size_t sramBytes)
    : dram_(memoryBytes), sram_(sramBytes), device_(sram_, dram_), bus_(dram_),
      state_(bus_) {
  bus_.attach(device_);
}

FaultCause Simulator::faultFor(BusStatus status, bool store, bool fetch) const {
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

void Simulator::loadProgramWords(const std::vector<std::uint32_t>& words,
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

bool Simulator::loadImage(const ProgramImage& image) {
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

bool Simulator::step(bool trace) {
  if (state_.status != CoreStatus::Running) {
    return false;
  }
  if (timing_.enabled) {
    return stepTimed(trace);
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

bool Simulator::stepTimed(bool trace) {
  device_.setTrace(trace);
  const std::uint64_t issue =
      timing_.hostIssueCycles == 0U ? 1U : timing_.hostIssueCycles;
  const std::uint64_t base = issue + timing_.hostFetchCycles;
  if ((state_.pc & 3U) != 0U) {
    state_.fault(FaultCause::InstructionMisaligned, state_.pc, state_.pc);
    advanceCycles(base);
    device_.setTrace(false);
    return false;
  }
  const BusResponse fetched = bus_.access(BusRequest{
      SystemBus::kCoreInstruction, state_.pc, BusSize::Word, false, 0});
  if (fetched.status != BusStatus::Ok) {
    state_.fault(faultFor(fetched.status, false, true), state_.pc, state_.pc);
    advanceCycles(base);
    device_.setTrace(false);
    return false;
  }
  const DecodedInstruction insn = decode(fetched.data);
  const bool dmaBusy = device_.dmaBusy();
  stats_.hostInstructions++;
  stats_.hostInstructionCycles += issue;
  stats_.hostFetchCycles += timing_.hostFetchCycles;
  std::uint64_t cycles = base;
  if (dmaBusy && timing_.busContentionCycles > 0U) {
    cycles += timing_.busContentionCycles;
    stats_.hostBusContentionCycles += timing_.busContentionCycles;
  }
  if (isLoad(insn.op) || isStore(insn.op)) {
    const std::uint32_t addr = addressOf(state_, insn.rs, insn.imm16);
    if (addr >= SystemBus::kMmioBase) {
      const std::uint64_t mmio =
          timing_.hostLoadStoreCycles + timing_.mmioLatencyCycles;
      cycles += mmio;
      stats_.hostMmioCycles += mmio;
    } else {
      const std::uint64_t memory =
          timing_.hostLoadStoreCycles + timing_.dramLatencyCycles;
      cycles += memory;
      stats_.hostMemoryCycles += memory;
      if (dmaBusy && timing_.busContentionCycles > 0U) {
        cycles += timing_.busContentionCycles;
        stats_.hostBusContentionCycles += timing_.busContentionCycles;
      }
    }
  }
  const bool retired = execute(insn, trace);
  advanceCycles(cycles);
  device_.setTrace(false);
  return retired;
}

void Simulator::advanceCycles(std::uint64_t count) {
  for (std::uint64_t index = 0; index < count; ++index) {
    if (!timing_.enabled) {
      device_.tick();
      continue;
    }
    if (device_.dmaBusy()) {
      stats_.dmaBusyCycles++;
    }
    if (device_.matrixBusy()) {
      stats_.matrixBusyCycles++;
    }
    if (device_.vectorBusy()) {
      stats_.vectorBusyCycles++;
    }
    if (device_.scalarBusy()) {
      stats_.scalarBusyCycles++;
    }
    device_.tickTimed(timing_);
    stats_.cycles++;
  }
}

void Simulator::run(std::size_t maxSteps, bool trace) {
  for (std::size_t i = 0; i < maxSteps && state_.status == CoreStatus::Running;
       ++i) {
    if (!step(trace)) {
      return;
    }
  }
}

bool Simulator::execute(const DecodedInstruction& insn, bool trace) {
  const std::uint32_t pc = state_.pc;
  std::uint32_t nextPc = pc + 4U;
  if (trace) {
    tracef("HOST PC=0x%08x OP=%s RAW=0x%08x\n", pc, opToString(insn.op).c_str(),
           insn.raw);
  }
  if (insn.op == Op::kIllegal) {
    state_.fault(FaultCause::IllegalInstruction, pc, 0);
    return false;
  }

  const std::uint32_t rs = state_.readReg(insn.rs);
  const std::uint32_t rt = state_.readReg(insn.rt);
  const std::int32_t simm = signExtend16(insn.imm16);

  switch (insn.op) {
  case Op::kAdd:
    state_.writeReg(insn.rd, rs + rt);
    break;
  case Op::kSub:
    state_.writeReg(insn.rd, rs - rt);
    break;
  case Op::kAnd:
    state_.writeReg(insn.rd, rs & rt);
    break;
  case Op::kOr:
    state_.writeReg(insn.rd, rs | rt);
    break;
  case Op::kXor:
    state_.writeReg(insn.rd, rs ^ rt);
    break;
  case Op::kSll:
    state_.writeReg(insn.rd, rs << (rt & 0x1FU));
    break;
  case Op::kSrl:
    state_.writeReg(insn.rd, rs >> (rt & 0x1FU));
    break;
  case Op::kSra:
    state_.writeReg(insn.rd,
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) >>
                                               (rt & 0x1FU)));
    break;
  case Op::kSlt:
    state_.writeReg(insn.rd, static_cast<std::int32_t>(rs) <
                                     static_cast<std::int32_t>(rt)
                                 ? 1U
                                 : 0U);
    break;
  case Op::kSltu:
    state_.writeReg(insn.rd, rs < rt ? 1U : 0U);
    break;
  case Op::kAddi:
    state_.writeReg(insn.rt, rs + static_cast<std::uint32_t>(simm));
    break;
  case Op::kAndi:
    state_.writeReg(insn.rt, rs & insn.imm16);
    break;
  case Op::kOri:
    state_.writeReg(insn.rt, rs | insn.imm16);
    break;
  case Op::kXori:
    state_.writeReg(insn.rt, rs ^ insn.imm16);
    break;
  case Op::kLui:
    state_.writeReg(insn.rt, static_cast<std::uint32_t>(insn.imm16) << 16U);
    break;
  case Op::kSlti:
    state_.writeReg(insn.rt, static_cast<std::int32_t>(rs) < simm ? 1U : 0U);
    break;
  case Op::kSltiu:
    state_.writeReg(insn.rt, rs < static_cast<std::uint32_t>(simm) ? 1U : 0U);
    break;
  case Op::kSlli:
    state_.writeReg(insn.rt, rs << (insn.imm16 & 0x1FU));
    break;
  case Op::kSrli:
    state_.writeReg(insn.rt, rs >> (insn.imm16 & 0x1FU));
    break;
  case Op::kSrai:
    state_.writeReg(insn.rt,
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) >>
                                               (insn.imm16 & 0x1FU)));
    break;
  case Op::kAuipc:
    state_.writeReg(insn.rt,
                    pc + (static_cast<std::uint32_t>(insn.imm16) << 16U));
    break;
  case Op::kFence:
    break;
  case Op::kEcall:
    state_.fault(FaultCause::EnvCall, pc, 0);
    return false;
  case Op::kEbreak:
    state_.fault(FaultCause::Breakpoint, pc, 0);
    return false;
  case Op::kHalt:
    state_.pc = nextPc;
    state_.halt();
    return false;
  case Op::kMul:
    state_.writeReg(insn.rd, rs * rt);
    break;
  case Op::kMulh: {
    const std::int64_t product =
        static_cast<std::int64_t>(static_cast<std::int32_t>(rs)) *
        static_cast<std::int64_t>(static_cast<std::int32_t>(rt));
    state_.writeReg(insn.rd, static_cast<std::uint32_t>(
                                 static_cast<std::uint64_t>(product) >> 32U));
    break;
  }
  case Op::kMulhu: {
    const std::uint64_t product =
        static_cast<std::uint64_t>(rs) * static_cast<std::uint64_t>(rt);
    state_.writeReg(insn.rd, static_cast<std::uint32_t>(product >> 32U));
    break;
  }
  case Op::kMulhsu: {
    const std::int64_t product =
        static_cast<std::int64_t>(static_cast<std::int32_t>(rs)) *
        static_cast<std::int64_t>(rt);
    state_.writeReg(insn.rd, static_cast<std::uint32_t>(
                                 static_cast<std::uint64_t>(product) >> 32U));
    break;
  }
  case Op::kDiv: {
    std::uint32_t result = 0xFFFFFFFFU;
    if (rt != 0U) {
      result = rs == 0x80000000U && rt == 0xFFFFFFFFU
                   ? 0x80000000U
                   : static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) /
                                                static_cast<std::int32_t>(rt));
    }
    state_.writeReg(insn.rd, result);
    break;
  }
  case Op::kDivu:
    state_.writeReg(insn.rd, rt == 0U ? 0xFFFFFFFFU : rs / rt);
    break;
  case Op::kRem: {
    std::uint32_t result = rs;
    if (rt != 0U && !(rs == 0x80000000U && rt == 0xFFFFFFFFU)) {
      result = static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) %
                                          static_cast<std::int32_t>(rt));
    }
    state_.writeReg(insn.rd, result);
    break;
  }
  case Op::kRemu:
    state_.writeReg(insn.rd, rt == 0U ? rs : rs % rt);
    break;
  case Op::kLb:
  case Op::kLbu:
  case Op::kLh:
  case Op::kLhu:
  case Op::kLw: {
    const std::uint32_t addr = addressOf(state_, insn.rs, insn.imm16);
    const BusSize size = insn.op == Op::kLw ? BusSize::Word
                         : insn.op == Op::kLh || insn.op == Op::kLhu
                             ? BusSize::Half
                             : BusSize::Byte;
    const BusResponse response = state_.bus().access(
        BusRequest{SystemBus::kCoreData, addr, size, false, 0});
    if (response.status != BusStatus::Ok) {
      state_.fault(faultFor(response.status, false, false), pc, addr);
      return false;
    }
    std::uint32_t value = response.data;
    if (insn.op == Op::kLb) {
      value = static_cast<std::uint32_t>(static_cast<std::int8_t>(value));
    } else if (insn.op == Op::kLh) {
      value = static_cast<std::uint32_t>(static_cast<std::int16_t>(value));
    }
    state_.writeReg(insn.rt, value);
    break;
  }
  case Op::kSb:
  case Op::kSh:
  case Op::kSw: {
    const std::uint32_t addr = addressOf(state_, insn.rs, insn.imm16);
    const std::uint32_t value = state_.readReg(insn.rt);
    const BusSize size = insn.op == Op::kSw   ? BusSize::Word
                         : insn.op == Op::kSh ? BusSize::Half
                                              : BusSize::Byte;
    const BusResponse response = state_.bus().access(
        BusRequest{SystemBus::kCoreData, addr, size, true, value});
    if (response.status != BusStatus::Ok) {
      state_.fault(faultFor(response.status, true, false), pc, addr);
      return false;
    }
    break;
  }
  case Op::kBeq:
    if (rs == rt)
      nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBne:
    if (rs != rt)
      nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBlt:
    if (static_cast<std::int32_t>(rs) < static_cast<std::int32_t>(rt))
      nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBle:
    if (static_cast<std::int32_t>(rs) <= static_cast<std::int32_t>(rt))
      nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBltu:
    if (rs < rt)
      nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBleu:
    if (rs <= rt)
      nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kJ:
    nextPc = (pc & 0xF0000000U) | (insn.target26 << 2U);
    break;
  case Op::kJal:
    state_.writeReg(31, pc + 4U);
    nextPc = (pc & 0xF0000000U) | (insn.target26 << 2U);
    break;
  case Op::kJr:
    nextPc = rs;
    break;
  case Op::kJalr:
    if ((rs & 3U) != 0U) {
      state_.fault(FaultCause::InstructionMisaligned, pc, rs);
      return false;
    }
    state_.writeReg(insn.rd, pc + 4U);
    nextPc = rs;
    break;
  case Op::kIllegal:
    break;
  }
  if ((nextPc & 3U) != 0U) {
    state_.fault(FaultCause::InstructionMisaligned, pc, nextPc);
    return false;
  }
  state_.pc = nextPc;
  return true;
}

} // namespace loongrisc
