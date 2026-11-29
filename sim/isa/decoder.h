#pragma once

#include <cstdint>
#include <string>

namespace loongrisc {

enum class Op {
  kAdd,
  kSub,
  kAnd,
  kOr,
  kXor,
  kSll,
  kSrl,
  kSra,
  kSlt,
  kSltu,
  kAddi,
  kAndi,
  kOri,
  kXori,
  kLui,
  kSlti,
  kSltiu,
  kSlli,
  kSrli,
  kSrai,
  kAuipc,
  kLb,
  kLbu,
  kLh,
  kLhu,
  kLw,
  kSb,
  kSh,
  kSw,
  kBeq,
  kBne,
  kBlt,
  kBle,
  kBltu,
  kBleu,
  kJ,
  kJal,
  kJr,
  kJalr,
  kFence,
  kEcall,
  kEbreak,
  kHalt,
  kMul,
  kMulh,
  kMulhu,
  kMulhsu,
  kDiv,
  kDivu,
  kRem,
  kRemu,
  kIllegal,
};

struct DecodedInstruction {
  Op op = Op::kIllegal;
  std::uint8_t rs = 0;
  std::uint8_t rt = 0;
  std::uint8_t rd = 0;
  std::uint8_t funct = 0;
  std::uint16_t imm16 = 0;
  std::uint32_t target26 = 0;
  std::uint32_t raw = 0;
};

DecodedInstruction decode(std::uint32_t raw);
std::string opToString(Op op);
std::int32_t signExtend16(std::uint16_t imm16);

} // namespace loongrisc
