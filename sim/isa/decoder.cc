#include "isa/decoder.h"

namespace loongrisc {
namespace {
std::uint32_t field(std::uint32_t value, std::uint8_t hi, std::uint8_t lo) {
  return (value >> lo) & ((1U << (hi - lo + 1U)) - 1U);
}
} // namespace

DecodedInstruction decode(std::uint32_t raw) {
  DecodedInstruction insn{};
  insn.raw = raw;
  const std::uint8_t opcode = static_cast<std::uint8_t>(field(raw, 31, 26));
  insn.rs = static_cast<std::uint8_t>(field(raw, 25, 21));
  insn.rt = static_cast<std::uint8_t>(field(raw, 20, 16));
  insn.rd = static_cast<std::uint8_t>(field(raw, 15, 11));
  const std::uint8_t reserved = static_cast<std::uint8_t>(field(raw, 10, 6));
  insn.funct = static_cast<std::uint8_t>(field(raw, 5, 0));
  insn.imm16 = static_cast<std::uint16_t>(raw & 0xFFFFU);
  insn.target26 = raw & 0x03FFFFFFU;

  const bool rFormat =
      opcode == 0x00U || opcode == 0x08U || opcode == 0x0FU || opcode == 0x20U;
  if (rFormat && reserved != 0U) {
    return insn;
  }

  if (opcode == 0x00U) {
    switch (insn.funct) {
    case 0x00:
      insn.op = Op::kAdd;
      return insn;
    case 0x01:
      insn.op = Op::kSub;
      return insn;
    case 0x02:
      insn.op = Op::kAnd;
      return insn;
    case 0x03:
      insn.op = Op::kOr;
      return insn;
    case 0x04:
      insn.op = Op::kXor;
      return insn;
    case 0x05:
      insn.op = Op::kSll;
      return insn;
    case 0x06:
      insn.op = Op::kSrl;
      return insn;
    case 0x07:
      insn.op = Op::kSra;
      return insn;
    case 0x08:
      insn.op = Op::kSlt;
      return insn;
    case 0x09:
      insn.op = Op::kSltu;
      return insn;
    default:
      return insn;
    }
  }
  if (opcode == 0x08U) {
    switch (insn.funct) {
    case 0x00:
      insn.op = Op::kJr;
      return insn;
    case 0x01:
      insn.op = Op::kJalr;
      return insn;
    default:
      return insn;
    }
  }
  if (opcode == 0x0FU) {
    if (insn.rs != 0U || insn.rt != 0U || insn.rd != 0U) {
      return insn;
    }
    switch (insn.funct) {
    case 0x00:
      insn.op = Op::kFence;
      return insn;
    case 0x01:
      insn.op = Op::kEcall;
      return insn;
    case 0x02:
      insn.op = Op::kEbreak;
      return insn;
    case 0x03:
      insn.op = Op::kHalt;
      return insn;
    default:
      return insn;
    }
  }
  if (opcode == 0x20U) {
    switch (insn.funct) {
    case 0x00:
      insn.op = Op::kMul;
      return insn;
    case 0x01:
      insn.op = Op::kMulh;
      return insn;
    case 0x02:
      insn.op = Op::kMulhu;
      return insn;
    case 0x03:
      insn.op = Op::kMulhsu;
      return insn;
    case 0x04:
      insn.op = Op::kDiv;
      return insn;
    case 0x05:
      insn.op = Op::kDivu;
      return insn;
    case 0x06:
      insn.op = Op::kRem;
      return insn;
    case 0x07:
      insn.op = Op::kRemu;
      return insn;
    default:
      return insn;
    }
  }

  if ((opcode == 0x29U || opcode == 0x2AU || opcode == 0x2BU) &&
      (insn.imm16 >> 5U) != 0U) {
    return insn;
  }
  if (opcode == 0x05U && insn.rs != 0U) {
    return insn;
  }

  switch (opcode) {
  case 0x01:
    insn.op = Op::kAddi;
    break;
  case 0x02:
    insn.op = Op::kAndi;
    break;
  case 0x03:
    insn.op = Op::kOri;
    break;
  case 0x04:
    insn.op = Op::kXori;
    break;
  case 0x05:
    insn.op = Op::kLui;
    break;
  case 0x06:
    insn.op = Op::kLw;
    break;
  case 0x07:
    insn.op = Op::kSw;
    break;
  case 0x09:
    insn.op = Op::kBeq;
    break;
  case 0x0A:
    insn.op = Op::kBne;
    break;
  case 0x0B:
    insn.op = Op::kBlt;
    break;
  case 0x0C:
    insn.op = Op::kBle;
    break;
  case 0x0D:
    insn.op = Op::kJ;
    break;
  case 0x0E:
    insn.op = Op::kJal;
    break;
  case 0x21:
    insn.op = Op::kLb;
    break;
  case 0x22:
    insn.op = Op::kLbu;
    break;
  case 0x23:
    insn.op = Op::kLh;
    break;
  case 0x24:
    insn.op = Op::kLhu;
    break;
  case 0x25:
    insn.op = Op::kSb;
    break;
  case 0x26:
    insn.op = Op::kSh;
    break;
  case 0x27:
    insn.op = Op::kSlti;
    break;
  case 0x28:
    insn.op = Op::kSltiu;
    break;
  case 0x29:
    insn.op = Op::kSlli;
    break;
  case 0x2A:
    insn.op = Op::kSrli;
    break;
  case 0x2B:
    insn.op = Op::kSrai;
    break;
  case 0x2C:
    insn.op = Op::kBltu;
    break;
  case 0x2D:
    insn.op = Op::kBleu;
    break;
  case 0x2E:
    insn.op = Op::kAuipc;
    break;
  default:
    break;
  }
  return insn;
}

std::string opToString(Op op) {
  switch (op) {
  case Op::kAdd:
    return "ADD";
  case Op::kSub:
    return "SUB";
  case Op::kAnd:
    return "AND";
  case Op::kOr:
    return "OR";
  case Op::kXor:
    return "XOR";
  case Op::kSll:
    return "SLL";
  case Op::kSrl:
    return "SRL";
  case Op::kSra:
    return "SRA";
  case Op::kSlt:
    return "SLT";
  case Op::kSltu:
    return "SLTU";
  case Op::kAddi:
    return "ADDI";
  case Op::kAndi:
    return "ANDI";
  case Op::kOri:
    return "ORI";
  case Op::kXori:
    return "XORI";
  case Op::kLui:
    return "LUI";
  case Op::kSlti:
    return "SLTI";
  case Op::kSltiu:
    return "SLTIU";
  case Op::kSlli:
    return "SLLI";
  case Op::kSrli:
    return "SRLI";
  case Op::kSrai:
    return "SRAI";
  case Op::kAuipc:
    return "AUIPC";
  case Op::kLb:
    return "LB";
  case Op::kLbu:
    return "LBU";
  case Op::kLh:
    return "LH";
  case Op::kLhu:
    return "LHU";
  case Op::kLw:
    return "LW";
  case Op::kSb:
    return "SB";
  case Op::kSh:
    return "SH";
  case Op::kSw:
    return "SW";
  case Op::kBeq:
    return "BEQ";
  case Op::kBne:
    return "BNE";
  case Op::kBlt:
    return "BLT";
  case Op::kBle:
    return "BLE";
  case Op::kBltu:
    return "BLTU";
  case Op::kBleu:
    return "BLEU";
  case Op::kJ:
    return "J";
  case Op::kJal:
    return "JAL";
  case Op::kJr:
    return "JR";
  case Op::kJalr:
    return "JALR";
  case Op::kFence:
    return "FENCE";
  case Op::kEcall:
    return "ECALL";
  case Op::kEbreak:
    return "EBREAK";
  case Op::kHalt:
    return "HALT";
  case Op::kMul:
    return "MUL";
  case Op::kMulh:
    return "MULH";
  case Op::kMulhu:
    return "MULHU";
  case Op::kMulhsu:
    return "MULHSU";
  case Op::kDiv:
    return "DIV";
  case Op::kDivu:
    return "DIVU";
  case Op::kRem:
    return "REM";
  case Op::kRemu:
    return "REMU";
  case Op::kIllegal:
    return "ILLEGAL";
  }
  return "ILLEGAL";
}

std::int32_t signExtend16(std::uint16_t imm16) {
  return static_cast<std::int16_t>(imm16);
}

} // namespace loongrisc
