#pragma once

#include <cstdint>

namespace loongrisc {

enum class MmioStatus : std::uint8_t { Ok, Unmapped, SlaveError };

struct MmioResponse {
  MmioStatus status = MmioStatus::Unmapped;
  std::uint32_t data = 0;
};

enum class EngineState : std::uint32_t {
  Idle = 0,
  Busy = 1,
  Done = 2,
  Error = 3
};

enum class EngineError : std::uint32_t {
  None = 0,
  BadConfig = 1,
  HostOutOfBounds = 2,
  SramOutOfBounds = 3,
  Misaligned = 4,
  Unsupported = 5,
  Overlap = 6,
  BadDescriptor = 7,
  Ownership = 8,
  Breakpoint = 9,
  AccessFault = 10,
  Internal = 255,
};

} // namespace loongrisc
