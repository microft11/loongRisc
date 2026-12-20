#pragma once

#include <cstdint>

namespace loongrisc {

enum class MmioStatus : std::uint8_t { Ok, Unmapped, SlaveError };

struct MmioResponse {
  MmioStatus status = MmioStatus::Unmapped;
  std::uint32_t data = 0;
};

// MMIO 从设备接口：SystemBus 通过该接口把地址路由到设备。
// 功能模型的 Device 与 cmodel 的 DeviceModule 都实现它。
class MmioTarget {
public:
  virtual ~MmioTarget() = default;
  virtual MmioResponse access(std::uint32_t addr, std::uint32_t width,
                              bool write, std::uint32_t data) = 0;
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
