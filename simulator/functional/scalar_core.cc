#include "functional/scalar_core.h"

#include "functional/host_core.h"
#include "functional/trace.h"

#include "functional/device_types.h"
#include "isa/decoder.h"

namespace loongrisc {
namespace {
std::uint32_t addressOf(std::uint32_t base, std::uint16_t imm) {
  return base + static_cast<std::uint32_t>(
                    static_cast<std::int32_t>(static_cast<std::int16_t>(imm)));
}
} // namespace

void ScalarCore::reset() {
  regs_.fill(0);
  pc_ = 0;
  entry_ = 0;
  stackTop_ = 0;
  args_.fill(0);
  codeBase_ = 0;
  codeBytes_ = 0;
  exitCode_ = 0;
  faultPc_ = 0;
  faultCause_ = 0;
  faultAddress_ = 0;
  state_ = EngineState::Idle;
  error_ = 0;
}

void ScalarCore::fail(std::uint32_t faultCause, std::uint32_t error,
                      std::uint32_t pc, std::uint32_t address) {
  state_ = EngineState::Error;
  error_ =
      error == 0U ? static_cast<std::uint32_t>(EngineError::Internal) : error;
  faultCause_ = faultCause;
  faultPc_ = pc;
  faultAddress_ = address;
  pc_ = pc;
}

std::uint32_t ScalarCore::read(std::uint32_t offset) const {
  switch (offset) {
  case 0x00:
    return entry_;
  case 0x04:
    return stackTop_;
  case 0x08:
  case 0x0C:
  case 0x10:
  case 0x14:
    return args_[(offset - 0x08U) / 4U];
  case 0x18:
    return codeBase_;
  case 0x1C:
    return codeBytes_;
  case 0x20:
    return exitCode_;
  case 0x24:
    return faultPc_;
  case 0x28:
    return faultCause_;
  case 0x2C:
    return faultAddress_;
  case 0xF4:
    return static_cast<std::uint32_t>(state_);
  case 0xF8:
    return error_;
  default:
    return 0;
  }
}

void ScalarCore::write(std::uint32_t offset, std::uint32_t data, const Io& io) {
  if (state_ == EngineState::Busy) {
    return;
  }
  switch (offset) {
  case 0x00:
    entry_ = data;
    return;
  case 0x04:
    stackTop_ = data;
    return;
  case 0x08:
  case 0x0C:
  case 0x10:
  case 0x14:
    args_[(offset - 0x08U) / 4U] = data;
    return;
  case 0x18:
    codeBase_ = data;
    return;
  case 0x1C:
    codeBytes_ = data;
    return;
  case 0xF0: {
    if ((data & ~0x3U) != 0U || (data & 0x3U) == 0x3U) {
      state_ = EngineState::Error;
      error_ = static_cast<std::uint32_t>(EngineError::BadConfig);
      faultCause_ = 0;
      faultPc_ = 0;
      faultAddress_ = 0;
      return;
    }
    if ((data & 2U) != 0U &&
        (state_ == EngineState::Done || state_ == EngineState::Error)) {
      state_ = EngineState::Idle;
      error_ = 0;
      faultCause_ = 0;
      faultPc_ = 0;
      faultAddress_ = 0;
    }
    if ((data & 1U) == 0U || state_ == EngineState::Error) {
      return;
    }
    const bool aligned = (entry_ & 3U) == 0U && (stackTop_ & 3U) == 0U &&
                         (codeBase_ & 3U) == 0U && (codeBytes_ & 3U) == 0U;
    const bool inside =
        entry_ >= codeBase_ &&
        static_cast<std::uint64_t>(codeBase_) + codeBytes_ <= io.sram->size() &&
        entry_ < codeBase_ + codeBytes_ && stackTop_ <= io.sram->size();
    if (!aligned || !inside || codeBytes_ == 0U) {
      state_ = EngineState::Error;
      error_ = static_cast<std::uint32_t>(aligned ? EngineError::BadConfig
                                                  : EngineError::Misaligned);
      faultCause_ = 0;
      faultPc_ = 0;
      faultAddress_ = 0;
      return;
    }
    regs_.fill(0);
    regs_[1] = args_[0];
    regs_[2] = args_[1];
    regs_[3] = args_[2];
    regs_[4] = args_[3];
    regs_[13] = stackTop_;
    pc_ = entry_;
    exitCode_ = 0;
    faultPc_ = 0;
    faultCause_ = 0;
    faultAddress_ = 0;
    error_ = 0;
    state_ = EngineState::Busy;
    if (io.trace) {
      tracef("ENGINE scalar BUSY entry=0x%08x\n", entry_);
    }
    return;
  }
  default:
    return;
  }
}

bool ScalarCore::load(const Io& io, std::uint32_t addr, std::uint32_t width,
                      std::uint32_t* value) {
  if (addr < io.sram->size()) {
    if (width == 1U) {
      std::uint8_t byte = 0;
      if (io.sram->readByte(addr, &byte) != SramStatus::Ok) {
        return false;
      }
      *value = byte;
      return true;
    }
    if (width == 4U) {
      return io.sram->readWord(addr, value) == SramStatus::Ok;
    }
    if ((addr & 1U) != 0U) {
      return false;
    }
    std::uint8_t lo = 0;
    std::uint8_t hi = 0;
    if (io.sram->readByte(addr, &lo) != SramStatus::Ok ||
        io.sram->readByte(addr + 1U, &hi) != SramStatus::Ok) {
      return false;
    }
    *value = lo | (static_cast<std::uint32_t>(hi) << 8U);
    return true;
  }
  const MmioResponse response = io.mmio(io.ctx, addr, width, false, 0);
  if (response.status != MmioStatus::Ok) {
    return false;
  }
  *value = response.data;
  return true;
}

bool ScalarCore::store(const Io& io, std::uint32_t addr, std::uint32_t width,
                       std::uint32_t value) {
  if (addr < io.sram->size()) {
    if (width == 1U) {
      return io.sram->writeByte(addr, static_cast<std::uint8_t>(value)) ==
             SramStatus::Ok;
    }
    if (width == 4U) {
      return io.sram->writeWord(addr, value) == SramStatus::Ok;
    }
    return io.sram->writeByte(addr, static_cast<std::uint8_t>(value)) ==
               SramStatus::Ok &&
           io.sram->writeByte(addr + 1U, static_cast<std::uint8_t>(
                                             value >> 8U)) == SramStatus::Ok;
  }
  return io.mmio(io.ctx, addr, width, true, value).status == MmioStatus::Ok;
}

void ScalarCore::step(const Io& io) {
  if (state_ != EngineState::Busy || io.matrixOrVectorBusy(io.ctx)) {
    return;
  }
  if ((pc_ & 3U) != 0U) {
    fail(static_cast<std::uint32_t>(FaultCause::InstructionMisaligned),
         static_cast<std::uint32_t>(EngineError::Misaligned), pc_, pc_);
    return;
  }
  if (pc_ >= io.sram->size()) {
    fail(static_cast<std::uint32_t>(FaultCause::InstructionAccessFault),
         static_cast<std::uint32_t>(EngineError::AccessFault), pc_, pc_);
    return;
  }
  std::uint32_t raw = 0;
  if (!load(io, pc_, 4U, &raw)) {
    fail(static_cast<std::uint32_t>(FaultCause::InstructionAccessFault),
         static_cast<std::uint32_t>(EngineError::AccessFault), pc_, pc_);
    return;
  }
  const DecodedInstruction insn = decode(raw);
  if (io.trace) {
    tracef("SCALAR PC=0x%08x OP=%s RAW=0x%08x\n", pc_,
           opToString(insn.op).c_str(), raw);
  }
  const bool usesRd =
      insn.op == Op::kAdd || insn.op == Op::kSub || insn.op == Op::kAnd ||
      insn.op == Op::kOr || insn.op == Op::kXor || insn.op == Op::kSll ||
      insn.op == Op::kSrl || insn.op == Op::kSra || insn.op == Op::kSlt ||
      insn.op == Op::kSltu || insn.op == Op::kMul || insn.op == Op::kJalr;
  const bool highReg =
      insn.rs > 15U || insn.rt > 15U || (usesRd && insn.rd > 15U);
  if (insn.op == Op::kEcall) {
    fail(static_cast<std::uint32_t>(FaultCause::EnvCall),
         static_cast<std::uint32_t>(EngineError::Unsupported), pc_, 0);
    return;
  }
  if (insn.op == Op::kIllegal || insn.op == Op::kDiv || insn.op == Op::kDivu ||
      insn.op == Op::kRem || insn.op == Op::kRemu || highReg) {
    fail(static_cast<std::uint32_t>(FaultCause::IllegalInstruction),
         static_cast<std::uint32_t>(EngineError::Unsupported), pc_, 0);
    return;
  }
  const std::uint32_t pc = pc_;
  std::uint32_t nextPc = pc + 4U;
  const std::uint32_t rs = regs_[insn.rs];
  const std::uint32_t rt = regs_[insn.rt];
  const auto write = [&](std::uint8_t index, std::uint32_t value) {
    if (index != 0U && index < 16U) {
      regs_[index] = value;
    }
  };
  switch (insn.op) {
  case Op::kAdd:
    write(insn.rd, rs + rt);
    break;
  case Op::kSub:
    write(insn.rd, rs - rt);
    break;
  case Op::kAnd:
    write(insn.rd, rs & rt);
    break;
  case Op::kOr:
    write(insn.rd, rs | rt);
    break;
  case Op::kXor:
    write(insn.rd, rs ^ rt);
    break;
  case Op::kSll:
    write(insn.rd, rs << (rt & 31U));
    break;
  case Op::kSrl:
    write(insn.rd, rs >> (rt & 31U));
    break;
  case Op::kSra:
    write(insn.rd, static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) >>
                                              (rt & 31U)));
    break;
  case Op::kSlt:
    write(insn.rd,
          static_cast<std::int32_t>(rs) < static_cast<std::int32_t>(rt));
    break;
  case Op::kSltu:
    write(insn.rd, rs < rt);
    break;
  case Op::kMul:
    write(insn.rd, rs * rt);
    break;
  case Op::kAddi:
    write(insn.rt, rs + static_cast<std::uint32_t>(signExtend16(insn.imm16)));
    break;
  case Op::kAndi:
    write(insn.rt, rs & insn.imm16);
    break;
  case Op::kOri:
    write(insn.rt, rs | insn.imm16);
    break;
  case Op::kXori:
    write(insn.rt, rs ^ insn.imm16);
    break;
  case Op::kLui:
    write(insn.rt, static_cast<std::uint32_t>(insn.imm16) << 16U);
    break;
  case Op::kSlti:
    write(insn.rt, static_cast<std::int32_t>(rs) < signExtend16(insn.imm16));
    break;
  case Op::kSltiu:
    write(insn.rt, rs < static_cast<std::uint32_t>(signExtend16(insn.imm16)));
    break;
  case Op::kAuipc:
    write(insn.rt, pc + (static_cast<std::uint32_t>(insn.imm16) << 16U));
    break;
  case Op::kSlli:
    write(insn.rt, rs << (insn.imm16 & 31U));
    break;
  case Op::kSrli:
    write(insn.rt, rs >> (insn.imm16 & 31U));
    break;
  case Op::kSrai:
    write(insn.rt, static_cast<std::uint32_t>(static_cast<std::int32_t>(rs) >>
                                              (insn.imm16 & 31U)));
    break;
  case Op::kLw:
  case Op::kLh:
  case Op::kLhu:
  case Op::kLb:
  case Op::kLbu: {
    const std::uint32_t addr = addressOf(rs, insn.imm16);
    const std::uint32_t width = insn.op == Op::kLw ? 4U
                                : insn.op == Op::kLh || insn.op == Op::kLhu
                                    ? 2U
                                    : 1U;
    if ((width == 4U && (addr & 3U) != 0U) ||
        (width == 2U && (addr & 1U) != 0U)) {
      fail(static_cast<std::uint32_t>(FaultCause::LoadMisaligned),
           static_cast<std::uint32_t>(EngineError::Misaligned), pc, addr);
      return;
    }
    std::uint32_t value = 0;
    if (!load(io, addr, width, &value)) {
      fail(static_cast<std::uint32_t>(FaultCause::LoadAccessFault),
           static_cast<std::uint32_t>(EngineError::AccessFault), pc, addr);
      return;
    }
    if (insn.op == Op::kLb) {
      value = static_cast<std::uint32_t>(static_cast<std::int8_t>(value));
    } else if (insn.op == Op::kLh) {
      value = static_cast<std::uint32_t>(static_cast<std::int16_t>(value));
    }
    write(insn.rt, value);
    break;
  }
  case Op::kSw:
  case Op::kSh:
  case Op::kSb: {
    const std::uint32_t addr = addressOf(rs, insn.imm16);
    const std::uint32_t width = insn.op == Op::kSw   ? 4U
                                : insn.op == Op::kSh ? 2U
                                                     : 1U;
    if ((width == 4U && (addr & 3U) != 0U) ||
        (width == 2U && (addr & 1U) != 0U)) {
      fail(static_cast<std::uint32_t>(FaultCause::StoreMisaligned),
           static_cast<std::uint32_t>(EngineError::Misaligned), pc, addr);
      return;
    }
    if (!store(io, addr, width, regs_[insn.rt])) {
      fail(static_cast<std::uint32_t>(FaultCause::StoreAccessFault),
           static_cast<std::uint32_t>(EngineError::AccessFault), pc, addr);
      return;
    }
    break;
  }
  case Op::kBeq:
  case Op::kBne:
  case Op::kBlt:
  case Op::kBle:
  case Op::kBltu:
  case Op::kBleu: {
    const bool taken =
        (insn.op == Op::kBeq && rs == rt) ||
        (insn.op == Op::kBne && rs != rt) ||
        (insn.op == Op::kBlt &&
         static_cast<std::int32_t>(rs) < static_cast<std::int32_t>(rt)) ||
        (insn.op == Op::kBle &&
         static_cast<std::int32_t>(rs) <= static_cast<std::int32_t>(rt)) ||
        (insn.op == Op::kBltu && rs < rt) || (insn.op == Op::kBleu && rs <= rt);
    if (taken) {
      nextPc = static_cast<std::uint32_t>(
          static_cast<std::int64_t>(pc) + 4 +
          (static_cast<std::int64_t>(signExtend16(insn.imm16)) << 2));
    }
    break;
  }
  case Op::kJ:
    nextPc = (pc & 0xF0000000U) | (insn.target26 << 2U);
    break;
  case Op::kJal:
    write(14, pc + 4U);
    nextPc = (pc & 0xF0000000U) | (insn.target26 << 2U);
    break;
  case Op::kJr:
    nextPc = rs;
    break;
  case Op::kJalr:
    write(insn.rd, pc + 4U);
    nextPc = rs;
    break;
  case Op::kEbreak:
    fail(static_cast<std::uint32_t>(FaultCause::Breakpoint),
         static_cast<std::uint32_t>(EngineError::Breakpoint), pc, 0);
    return;
  case Op::kHalt:
    exitCode_ = regs_[1];
    state_ = EngineState::Done;
    if (io.trace) {
      tracef("ENGINE scalar DONE exit=%u\n", exitCode_);
    }
    return;
  case Op::kFence:
    break;
  default:
    fail(static_cast<std::uint32_t>(FaultCause::IllegalInstruction),
         static_cast<std::uint32_t>(EngineError::Unsupported), pc, 0);
    return;
  }
  if (nextPc >= io.sram->size()) {
    fail(static_cast<std::uint32_t>(FaultCause::InstructionAccessFault),
         static_cast<std::uint32_t>(EngineError::AccessFault), pc, nextPc);
    return;
  }
  pc_ = nextPc;
}

} // namespace loongrisc
