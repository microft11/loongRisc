#pragma once

#include <array>
#include <cstdint>

#include "functional/device_sram.h"
#include "functional/device_types.h"
#include "functional/host_memory.h"

namespace loongrisc {

class DmaEngine {
public:
  void reset();
  bool busy() const {
    return state_ == EngineState::Busy;
  }
  EngineState state() const {
    return state_;
  }
  std::uint32_t error() const {
    return error_;
  }
  // BUSY 时为本次锁存的搬运方向。
  std::uint32_t latchedDirection() const {
    return latched_[3];
  }
  MmioResponse access(std::uint32_t offset, bool write, std::uint32_t data,
                      DeviceSram& sram, HostMemory& dram, bool fromScalar,
                      bool scalarBusy, bool trace = false);
  void tick(DeviceSram& sram, HostMemory& dram, bool trace = false);

private:
  EngineError check(const DeviceSram& sram, const HostMemory& dram) const;
  void fail(EngineError error);

  std::array<std::uint32_t, 5> config_{};
  std::array<std::uint32_t, 5> latched_{};
  std::uint32_t cursor_ = 0;
  EngineState state_ = EngineState::Idle;
  std::uint32_t error_ = 0;
};

} // namespace loongrisc
