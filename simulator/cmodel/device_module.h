#pragma once

#include <cstdint>

#include <systemc.h>

#include "cmodel/cmodel_types.h"
#include "cmodel/dma_module.h"
#include "cmodel/matrix_module.h"
#include "cmodel/scalar_module.h"
#include "cmodel/sram_module.h"
#include "cmodel/vector_module.h"
#include "functional/device_sram.h"
#include "functional/device_types.h"
#include "functional/host_memory.h"

namespace loongrisc {

// Device 顶层的 SystemC 模块：持有 SRAM + DMA/Scalar/Matrix/Vector 四个
// Engine 模块，在时钟沿做 MMIO 路由，并把单端口 SRAM 仲裁交给 SramModule。
class DeviceModule : public sc_core::sc_module, public MmioTarget {
public:
  static constexpr std::uint32_t kGlobalBase = 0xFFFF0000U;
  static constexpr std::uint32_t kDmaBase = 0xFFFF1000U;
  static constexpr std::uint32_t kMatrixBase = 0xFFFF2000U;
  static constexpr std::uint32_t kVectorBase = 0xFFFF3000U;
  static constexpr std::uint32_t kScalarBase = 0xFFFF4000U;

  sc_core::sc_in<bool> clk;

  explicit DeviceModule(sc_core::sc_module_name name);

  void rebind(DeviceSram& sram, HostMemory& dram);
  void reset();
  void setTrace(bool enabled);
  void setConfig(const SimulatorConfig& config);
  void setStats(SimulatorStats* stats);

  MmioResponse access(std::uint32_t addr, std::uint32_t width, bool write,
                      std::uint32_t data) override;
  MmioResponse scalarAccess(std::uint32_t addr, std::uint32_t width, bool write,
                            std::uint32_t data);

  bool dmaBusy() const {
    return dma_.engine().busy();
  }
  bool scalarBusy() const {
    return scalar_.core().busy();
  }
  bool matrixBusy() const {
    return matrix_.engine().busy();
  }
  bool vectorBusy() const {
    return vector_.engine().busy();
  }
  bool matrixOrVectorBusy() const {
    return matrixBusy() || vectorBusy();
  }
  std::uint32_t dmaDirection() const {
    return dma_.engine().latchedDirection();
  }
  bool dmaSramRequest() const {
    return dma_.sramRequest();
  }
  bool dmaDramActive() const {
    return dma_.dramActive();
  }

  DeviceSram& sram() {
    return sram_.storage();
  }

private:
  void onClock();
  void resetAll();
  std::uint32_t deviceStatus() const;
  void observe(std::uint32_t id, EngineState state, std::uint32_t error);

  SramModule sram_;
  DmaModule dma_;
  ScalarModule scalar_;
  MatrixModule matrix_;
  VectorModule vector_;
  HostMemory* dram_ = nullptr;
  SimulatorConfig config_;
  SimulatorStats* stats_ = nullptr;
  std::uint32_t lastError_ = 0;
  bool trace_ = false;
};

} // namespace loongrisc
