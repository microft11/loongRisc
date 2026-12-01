#pragma once

#include <array>
#include <cstdint>

#include "memory/device_sram.h"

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
  Internal = 255,
};

class AcceleratorDevice {
public:
  static constexpr std::uint32_t kGlobalBase = 0xFFFF0000U;
  static constexpr std::uint32_t kDmaBase = 0xFFFF1000U;
  static constexpr std::uint32_t kMatrixBase = 0xFFFF2000U;
  static constexpr std::uint32_t kVectorBase = 0xFFFF3000U;

  explicit AcceleratorDevice(DeviceSram& sram);

  MmioResponse access(std::uint32_t addr, std::uint32_t width, bool write,
                      std::uint32_t data);
  void tick();
  DeviceSram& sram() {
    return sram_;
  }

private:
  struct Engine {
    std::uint32_t base = 0;
    std::uint32_t id = 0;
    std::uint32_t control = 0;
    std::uint32_t statusReg = 0;
    std::uint32_t errorReg = 0;
    EngineState state = EngineState::Idle;
    std::uint32_t error = 0;
    std::array<std::uint32_t, 16> config{};
    std::array<std::uint32_t, 16> latched{};
    std::array<bool, 16> writable{};
  };

  Engine* engineAt(std::uint32_t addr, std::uint32_t* offset);
  const Engine* engineAt(std::uint32_t addr, std::uint32_t* offset) const;
  bool configOffset(const Engine& engine, std::uint32_t offset,
                    std::size_t* index) const;
  void enterError(Engine& engine, EngineError error);
  void resetEngines();
  std::uint32_t deviceStatus() const;
  std::uint32_t readEngine(const Engine& engine, std::uint32_t offset) const;
  void writeEngine(Engine& engine, std::uint32_t offset, std::uint32_t data);
  void start(Engine& engine);
  void clear(Engine& engine);

  DeviceSram& sram_;
  std::array<Engine, 3> engines_{};
  std::uint32_t lastError_ = 0;
};

} // namespace loongrisc
