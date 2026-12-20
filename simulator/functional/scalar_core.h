#pragma once

#include <array>
#include <cstdint>

#include "functional/device_sram.h"
#include "functional/device_types.h"

namespace loongrisc {

struct MmioResponse;

// Device 内的 LR32S 核。它不走 SystemBus，只访问 SRAM 和 M/V 本地 MMIO。
class ScalarCore {
public:
  struct Io {
    DeviceSram* sram = nullptr;
    bool (*matrixOrVectorBusy)(void* ctx) = nullptr;
    MmioResponse (*mmio)(void* ctx, std::uint32_t addr, std::uint32_t width,
                         bool write, std::uint32_t data) = nullptr;
    void* ctx = nullptr;
    bool trace = false;
  };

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
  std::uint32_t exitCode() const {
    return exitCode_;
  }
  std::uint32_t faultPc() const {
    return faultPc_;
  }
  std::uint32_t faultCause() const {
    return faultCause_;
  }
  std::uint32_t faultAddress() const {
    return faultAddress_;
  }
  std::uint32_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint32_t data, const Io& io);
  void step(const Io& io);

private:
  bool load(const Io& io, std::uint32_t addr, std::uint32_t width,
            std::uint32_t* value);
  bool store(const Io& io, std::uint32_t addr, std::uint32_t width,
             std::uint32_t value);
  void fail(std::uint32_t faultCause, std::uint32_t error, std::uint32_t pc,
            std::uint32_t address);

  std::array<std::uint32_t, 16> regs_{};
  std::uint32_t pc_ = 0;
  std::uint32_t entry_ = 0;
  std::uint32_t stackTop_ = 0;
  std::array<std::uint32_t, 4> args_{};
  std::uint32_t codeBase_ = 0;
  std::uint32_t codeBytes_ = 0;
  std::uint32_t exitCode_ = 0;
  std::uint32_t faultPc_ = 0;
  std::uint32_t faultCause_ = 0;
  std::uint32_t faultAddress_ = 0;
  EngineState state_ = EngineState::Idle;
  std::uint32_t error_ = 0;
};

} // namespace loongrisc
