#pragma once

#include <cstdint>

#include "functional/device_sram.h"
#include "functional/device_types.h"
#include "functional/dma_engine.h"
#include "functional/host_memory.h"
#include "functional/matrix_engine.h"
#include "functional/scalar_core.h"
#include "functional/vector_engine.h"

namespace loongrisc {

class Device : public MmioTarget {
public:
  static constexpr std::uint32_t kGlobalBase = 0xFFFF0000U;
  static constexpr std::uint32_t kDmaBase = 0xFFFF1000U;
  static constexpr std::uint32_t kMatrixBase = 0xFFFF2000U;
  static constexpr std::uint32_t kVectorBase = 0xFFFF3000U;
  static constexpr std::uint32_t kScalarBase = 0xFFFF4000U;

  explicit Device(DeviceSram& sram, HostMemory& dram);

  MmioResponse access(std::uint32_t addr, std::uint32_t width, bool write,
                      std::uint32_t data) override;
  MmioResponse scalarAccess(std::uint32_t addr, std::uint32_t width, bool write,
                            std::uint32_t data);
  void tick();
  void tickDma();
  void tickMatrix();
  void tickVector();
  void tickScalar();
  void setTrace(bool enabled) {
    trace_ = enabled;
  }
  bool dmaBusy() const {
    return dma_.busy();
  }
  std::uint32_t dmaDirection() const {
    return dma_.latchedDirection();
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
  bool matrixOrVectorBusy() const {
    return matrix_.busy() || vector_.busy();
  }
  DeviceSram& sram() {
    return sram_;
  }

private:
  void resetAll();
  std::uint32_t deviceStatus() const;
  void observe(std::uint32_t id, EngineState state, std::uint32_t error);

  DeviceSram& sram_;
  HostMemory& dram_;
  DmaEngine dma_;
  ScalarCore scalar_;
  MatrixEngine matrix_;
  VectorEngine vector_;
  std::uint32_t lastError_ = 0;
  bool trace_ = false;
};

} // namespace loongrisc
