#include "engine/executor.h"

#include <cstdint>
#include <iostream>

namespace loongrisc {
namespace {
std::uint32_t addressOf(const CpuState& state, std::uint8_t rs,
                        std::uint16_t imm16) {
  return state.readReg(rs) + static_cast<std::uint32_t>(signExtend16(imm16));
}

std::uint32_t branchTarget(std::uint32_t pc, std::uint16_t imm16) {
  const std::int64_t target =
      static_cast<std::int64_t>(pc) + 4 +
      (static_cast<std::int64_t>(signExtend16(imm16)) << 2);
  return static_cast<std::uint32_t>(target);
}

FaultCause loadCause(AccessStatus status) {
  return status == AccessStatus::Misaligned ? FaultCause::LoadMisaligned
                                            : FaultCause::LoadAccessFault;
}

FaultCause storeCause(AccessStatus status) {
  return status == AccessStatus::Misaligned ? FaultCause::StoreMisaligned
                                            : FaultCause::StoreAccessFault;
}
} // namespace

Simulator::Simulator(std::size_t memoryBytes) : state_(memoryBytes) {}

void Simulator::loadProgramWords(const std::vector<std::uint32_t>& words,
                                 std::uint32_t baseAddr) {
  std::uint32_t addr = baseAddr;
  for (std::uint32_t word : words) {
    if (state_.memory.storeWord(addr, word) != AccessStatus::Ok) {
      state_.fault(FaultCause::StoreAccessFault, baseAddr, addr);
      return;
    }
    addr += 4U;
  }
  state_.pc = baseAddr;
  state_.status = CoreStatus::Running;
}

bool Simulator::step(bool trace) {
  if (state_.status != CoreStatus::Running) {
    return false;
  }
  if ((state_.pc & 3U) != 0U) {
    state_.fault(FaultCause::InstructionMisaligned, state_.pc, state_.pc);
    return false;
  }
  std::uint32_t raw = 0;
  const AccessStatus fetched = state_.memory.loadWord(state_.pc, &raw);
  if (fetched != AccessStatus::Ok) {
    state_.fault(FaultCause::InstructionAccessFault, state_.pc, state_.pc);
    return false;
  }
  return execute(decode(raw), trace);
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
    std::cout << "PC=0x" << std::hex << pc << " OP=" << opToString(insn.op)
              << " RAW=0x" << insn.raw << std::dec << "\n";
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
    AccessStatus status = AccessStatus::Ok;
    std::uint32_t value = 0;
    if (insn.op == Op::kLw) {
      status = state_.memory.loadWord(addr, &value);
    } else if (insn.op == Op::kLh || insn.op == Op::kLhu) {
      std::uint16_t half = 0;
      status = state_.memory.loadHalf(addr, &half);
      value = insn.op == Op::kLh
                  ? static_cast<std::uint32_t>(static_cast<std::int16_t>(half))
                  : half;
    } else {
      std::uint8_t byte = 0;
      status = state_.memory.loadByte(addr, &byte);
      value = insn.op == Op::kLb
                  ? static_cast<std::uint32_t>(static_cast<std::int8_t>(byte))
                  : byte;
    }
    if (status != AccessStatus::Ok) {
      state_.fault(loadCause(status), pc, addr);
      return false;
    }
    state_.writeReg(insn.rt, value);
    break;
  }
  case Op::kSb:
  case Op::kSh:
  case Op::kSw: {
    const std::uint32_t addr = addressOf(state_, insn.rs, insn.imm16);
    const std::uint32_t value = state_.readReg(insn.rt);
    const AccessStatus status =
        insn.op == Op::kSw ? state_.memory.storeWord(addr, value)
        : insn.op == Op::kSh
            ? state_.memory.storeHalf(addr, static_cast<std::uint16_t>(value))
            : state_.memory.storeByte(addr, static_cast<std::uint8_t>(value));
    if (status != AccessStatus::Ok) {
      state_.fault(storeCause(status), pc, addr);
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
