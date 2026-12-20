#pragma once

#include <array>
#include <cstdint>

#include "functional/device_sram.h"
#include "functional/device_types.h"

namespace loongrisc {

class MatrixEngine {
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
  MmioResponse access(std::uint32_t offset, bool write, std::uint32_t data,
                      DeviceSram& sram, bool fromScalar, bool scalarBusy,
                      bool trace = false);
  void tick(DeviceSram& sram, bool trace = false);

private:
  EngineError loadAndCheck(DeviceSram& sram);
  void fail(EngineError error);
  std::uint32_t span(std::uint32_t batch, std::uint32_t stride,
                     std::uint32_t packed) const;

  std::uint32_t descAddr_ = 0;
  std::array<std::uint32_t, 20> desc_{};
  std::uint32_t batchIndex_ = 0;
  std::uint32_t row_ = 0;
  std::uint32_t col_ = 0;
  std::uint32_t kIndex_ = 0;
  std::int32_t acc_ = 0;
  EngineState state_ = EngineState::Idle;
  std::uint32_t error_ = 0;
};

} // namespace loongrisc
