#include "functional/host_ops.h"

#include "functional/trace.h"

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

FaultCause memoryFault(FaultCause misaligned, FaultCause access,
                       BusStatus status) {
  if (status == BusStatus::Misaligned) {
    return misaligned;
  }
  if (status == BusStatus::SlaveError || status == BusStatus::Prohibited) {
    return FaultCause::BusFault;
  }
  return access;
}
} // namespace

HostExecResult beginHostInstruction(HostCore& state,
                                    const DecodedInstruction& insn,
                                    bool trace) {
  const std::uint32_t pc = state.pc;
  HostExecResult result;
  result.nextPc = pc + 4U;
  if (trace) {
    tracef("HOST PC=0x%08x OP=%s RAW=0x%08x\n", pc, opToString(insn.op).c_str(),
           insn.raw);
  }
  if (insn.op == Op::kIllegal) {
    state.fault(FaultCause::IllegalInstruction, pc, 0);
    result.kind = HostExecResult::Kind::Faulted;
    return result;
  }

  const std::uint32_t rs = state.readReg(insn.rs);
  const std::uint32_t rt = state.readReg(insn.rt);
  const std::int32_t simm = signExtend16(insn.imm16);

  switch (insn.op) {
  case Op::kAdd:
    state.writeReg(insn.rd, rs + rt);
    break;
  case Op::kSub:
    state.writeReg(insn.rd, rs - rt);
    break;
  case Op::kAnd:
    state.writeReg(insn.rd, rs & rt);
    break;
  case Op::kOr:
    state.writeReg(insn.rd, rs | rt);
    break;
  case Op::kXor:
    state.writeReg(insn.rd, rs ^ rt);
    break;
  case Op::kSll:
    state.writeReg(insn.rd, rs << (rt & 0x1FU));
    break;
  case Op::kSrl:
    state.writeReg(insn.rd, rs >> (rt & 0x1FU));
    break;
  case Op::kSra:
    state.writeReg(insn.rd, static_cast<std::uint32_t>(
                                static_cast<std::int32_t>(rs) >> (rt & 0x1FU)));
    break;
  case Op::kSlt:
    state.writeReg(insn.rd,
                   static_cast<std::int32_t>(rs) < static_cast<std::int32_t>(rt)
                       ? 1U
                       : 0U);
    break;
  case Op::kSltu:
    state.writeReg(insn.rd, rs < rt ? 1U : 0U);
    break;
  case Op::kAddi:
    state.writeReg(insn.rt, rs + static_cast<std::uint32_t>(simm));
    break;
  case Op::kAndi:
    state.writeReg(insn.rt, rs & insn.imm16);
    break;
  case Op::kOri:
    state.writeReg(insn.rt, rs | insn.imm16);
    break;
  case Op::kXori:
    state.writeReg(insn.rt, rs ^ insn.imm16);
    break;
  case Op::kLui:
    state.writeReg(insn.rt, static_cast<std::uint32_t>(insn.imm16) << 16U);
    break;
  case Op::kSlti:
    state.writeReg(insn.rt, static_cast<std::int32_t>(rs) < simm ? 1U : 0U);
    break;
  case Op::kSltiu:
    state.writeReg(insn.rt, rs < static_cast<std::uint32_t>(simm) ? 1U : 0U);
    break;
  case Op::kSlli:
    state.writeReg(insn.rt, rs << (insn.imm16 & 0x1FU));
    break;
  case Op::kSrli:
    state.writeReg(insn.rt, rs >> (insn.imm16 & 0x1FU));
    break;
  case Op::kSrai:
    state.writeReg(insn.rt,
                   static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) >>
                                              (insn.imm16 & 0x1FU)));
    break;
  case Op::kAuipc:
    state.writeReg(insn.rt,
                   pc + (static_cast<std::uint32_t>(insn.imm16) << 16U));
    break;
  case Op::kFence:
    break;
  case Op::kEcall:
    state.fault(FaultCause::EnvCall, pc, 0);
    result.kind = HostExecResult::Kind::Faulted;
    return result;
  case Op::kEbreak:
    state.fault(FaultCause::Breakpoint, pc, 0);
    result.kind = HostExecResult::Kind::Faulted;
    return result;
  case Op::kHalt:
    state.pc = result.nextPc;
    state.halt();
    result.kind = HostExecResult::Kind::Halted;
    return result;
  case Op::kMul:
    state.writeReg(insn.rd, rs * rt);
    break;
  case Op::kMulh: {
    const std::int64_t product =
        static_cast<std::int64_t>(static_cast<std::int32_t>(rs)) *
        static_cast<std::int64_t>(static_cast<std::int32_t>(rt));
    state.writeReg(insn.rd, static_cast<std::uint32_t>(
                                static_cast<std::uint64_t>(product) >> 32U));
    break;
  }
  case Op::kMulhu: {
    const std::uint64_t product =
        static_cast<std::uint64_t>(rs) * static_cast<std::uint64_t>(rt);
    state.writeReg(insn.rd, static_cast<std::uint32_t>(product >> 32U));
    break;
  }
  case Op::kMulhsu: {
    const std::int64_t product =
        static_cast<std::int64_t>(static_cast<std::int32_t>(rs)) *
        static_cast<std::int64_t>(rt);
    state.writeReg(insn.rd, static_cast<std::uint32_t>(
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
    state.writeReg(insn.rd, result);
    break;
  }
  case Op::kDivu:
    state.writeReg(insn.rd, rt == 0U ? 0xFFFFFFFFU : rs / rt);
    break;
  case Op::kRem: {
    std::uint32_t value = rs;
    if (rt != 0U && !(rs == 0x80000000U && rt == 0xFFFFFFFFU)) {
      value = static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) %
                                         static_cast<std::int32_t>(rt));
    }
    state.writeReg(insn.rd, value);
    break;
  }
  case Op::kRemu:
    state.writeReg(insn.rd, rt == 0U ? rs : rs % rt);
    break;
  case Op::kLb:
  case Op::kLbu:
  case Op::kLh:
  case Op::kLhu:
  case Op::kLw:
  case Op::kSb:
  case Op::kSh:
  case Op::kSw: {
    const bool store =
        insn.op == Op::kSb || insn.op == Op::kSh || insn.op == Op::kSw;
    result.kind = HostExecResult::Kind::NeedMemory;
    result.memory.kind = store ? HostMemKind::Store : HostMemKind::Load;
    result.memory.addr = addressOf(state, insn.rs, insn.imm16);
    result.memory.size =
        insn.op == Op::kLb || insn.op == Op::kLbu || insn.op == Op::kSb
            ? BusSize::Byte
        : insn.op == Op::kLh || insn.op == Op::kLhu || insn.op == Op::kSh
            ? BusSize::Half
            : BusSize::Word;
    result.memory.destReg = insn.rt;
    result.memory.loadOp = insn.op;
    if (store) {
      result.memory.storeValue = state.readReg(insn.rt);
    }
    return result;
  }
  case Op::kBeq:
    if (rs == rt)
      result.nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBne:
    if (rs != rt)
      result.nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBlt:
    if (static_cast<std::int32_t>(rs) < static_cast<std::int32_t>(rt))
      result.nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBle:
    if (static_cast<std::int32_t>(rs) <= static_cast<std::int32_t>(rt))
      result.nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBltu:
    if (rs < rt)
      result.nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kBleu:
    if (rs <= rt)
      result.nextPc = branchTarget(pc, insn.imm16);
    break;
  case Op::kJ:
    result.nextPc = (pc & 0xF0000000U) | (insn.target26 << 2U);
    break;
  case Op::kJal:
    state.writeReg(31, pc + 4U);
    result.nextPc = (pc & 0xF0000000U) | (insn.target26 << 2U);
    break;
  case Op::kJr:
    result.nextPc = rs;
    break;
  case Op::kJalr:
    if ((rs & 3U) != 0U) {
      state.fault(FaultCause::InstructionMisaligned, pc, rs);
      result.kind = HostExecResult::Kind::Faulted;
      result.faultCause = FaultCause::InstructionMisaligned;
      result.faultAddress = rs;
      return result;
    }
    state.writeReg(insn.rd, pc + 4U);
    result.nextPc = rs;
    break;
  case Op::kIllegal:
    break;
  }
  if ((result.nextPc & 3U) != 0U) {
    state.fault(FaultCause::InstructionMisaligned, pc, result.nextPc);
    result.kind = HostExecResult::Kind::Faulted;
    result.faultCause = FaultCause::InstructionMisaligned;
    result.faultAddress = result.nextPc;
    return result;
  }
  state.pc = result.nextPc;
  return result;
}

void commitHostMemory(HostCore& state, const HostExecResult& exec,
                      const BusResponse& response) {
  if (response.status != BusStatus::Ok) {
    const bool store = exec.memory.kind == HostMemKind::Store;
    const FaultCause cause = memoryFault(
        store ? FaultCause::StoreMisaligned : FaultCause::LoadMisaligned,
        store ? FaultCause::StoreAccessFault : FaultCause::LoadAccessFault,
        response.status);
    state.fault(cause, state.pc, exec.memory.addr);
    return;
  }
  if (exec.memory.kind == HostMemKind::Load) {
    std::uint32_t value = response.data;
    if (exec.memory.loadOp == Op::kLb) {
      value = static_cast<std::uint32_t>(static_cast<std::int8_t>(value));
    } else if (exec.memory.loadOp == Op::kLh) {
      value = static_cast<std::uint32_t>(static_cast<std::int16_t>(value));
    }
    state.writeReg(exec.memory.destReg, value);
  }
  state.pc = exec.nextPc;
}

} // namespace loongrisc
