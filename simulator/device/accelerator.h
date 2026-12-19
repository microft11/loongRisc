#pragma once

#include <cstdint>

#include "device/device_types.h"
#include "device/dma_engine.h"
#include "device/matrix_engine.h"
#include "device/scalar_core.h"
#include "device/vector_engine.h"
#include "memory/device_sram.h"
#include "memory/host_memory.h"
#include "timing/timing.h"

namespace loongrisc {

class AcceleratorDevice {
public:
  static constexpr std::uint32_t kGlobalBase = 0xFFFF0000U;
  static constexpr std::uint32_t kDmaBase = 0xFFFF1000U;
  static constexpr std::uint32_t kMatrixBase = 0xFFFF2000U;
  static constexpr std::uint32_t kVectorBase = 0xFFFF3000U;
  static constexpr std::uint32_t kScalarBase = 0xFFFF4000U;

  explicit AcceleratorDevice(DeviceSram& sram, HostMemory& dram);

  MmioResponse access(std::uint32_t addr, std::uint32_t width, bool write,
                      std::uint32_t data);
  MmioResponse scalarAccess(std::uint32_t addr, std::uint32_t width, bool write,
                            std::uint32_t data);
  void tick();
  void tickTimed(const TimingConfig& timing);
  void setTrace(bool enabled) {
    trace_ = enabled;
  }
  bool dmaBusy() const {
    return dma_.busy();
  }
  bool scalarBusy() const {
    return scalar_.busy();
  }
  bool matrixBusy() const {
    return matrix_.busy();
  }
  bool vectorBusy() const {
    return vector_.busy();
  }
  DeviceSram& sram() {
    return sram_;
  }

private:
  void resetAll();
  std::uint32_t deviceStatus() const;
  struct EngineTimingState {
    bool wasBusy = false;
    std::uint32_t delay = 0;
    std::uint32_t countdown = 0;
  };
  void resetTimingState();
  void observe(std::uint32_t id, EngineState state, std::uint32_t error);
  bool matrixOrVectorBusy() const;

  DeviceSram& sram_;
  HostMemory& dram_;
  DmaEngine dma_;
  ScalarCore scalar_;
  MatrixEngine matrix_;
  VectorEngine vector_;
  EngineTimingState dmaTiming_;
  EngineTimingState scalarTiming_;
  EngineTimingState matrixTiming_;
  EngineTimingState vectorTiming_;
  std::uint32_t lastError_ = 0;
  bool trace_ = false;
};

} // namespace loongrisc
