#pragma once

#include <cstdint>

#include "functional/host_core.h"
#include "functional/system_bus.h"
#include "isa/decoder.h"

namespace loongrisc {

enum class HostMemKind : std::uint8_t { None, Load, Store };

struct HostMemRequest {
  HostMemKind kind = HostMemKind::None;
  std::uint32_t addr = 0;
  BusSize size = BusSize::Word;
  std::uint32_t storeValue = 0;
  std::uint8_t destReg = 0;
  Op loadOp = Op::kIllegal;
};

struct HostExecResult {
  enum class Kind : std::uint8_t { Retired, NeedMemory, Halted, Faulted };
  Kind kind = Kind::Retired;
  std::uint32_t nextPc = 0;
  HostMemRequest memory;
  FaultCause faultCause = FaultCause::None;
  std::uint32_t faultAddress = 0;
};

// 执行一条 Host 指令的非访存部分。
// Load/Store 返回 NeedMemory，由调用方完成总线访问后调用 commitHostMemory。
HostExecResult beginHostInstruction(HostCore& state,
                                    const DecodedInstruction& insn, bool trace);

// 提交 Load/Store 的总线响应：成功时写回寄存器并更新 PC，失败时进入 FAULT。
void commitHostMemory(HostCore& state, const HostExecResult& exec,
                      const BusResponse& response);

} // namespace loongrisc
