#pragma once

#include <cstdint>

#include <systemc.h>

#include "cmodel/cmodel_types.h"
#include "functional/device_sram.h"

namespace loongrisc {

// SystemC 的 Device SRAM 模型：单端口 + 固定优先级仲裁 + 访问延迟。
// 仲裁结果由 DeviceModule 调用 arbitrate() 获得，引擎据此推进。
class SramModule : public sc_core::sc_module {
public:
  enum class Owner : std::uint8_t { None, Matrix, Vector, Scalar, Dma };

  sc_core::sc_in<bool> clk;

  explicit SramModule(sc_core::sc_module_name name);

  void rebind(DeviceSram& sram);
  void reset();
  void setConfig(const SimulatorConfig& config) {
    config_ = config;
  }
  void setStats(SimulatorStats* stats) {
    stats_ = stats;
  }

  // 每个时钟沿调用：按优先级选出本周期获得端口的使用者。
  Owner arbitrate(bool matrixBusy, bool vectorBusy, bool scalarBusy,
                  bool dmaRequest);

  DeviceSram& storage() {
    return *sram_;
  }
  const DeviceSram& storage() const {
    return *sram_;
  }

private:
  Owner grant(Owner owner);

  DeviceSram* sram_ = nullptr;
  SimulatorConfig config_;
  SimulatorStats* stats_ = nullptr;
  Owner owner_ = Owner::None;
  Owner pendingOwner_ = Owner::None;
  std::uint32_t turnaround_ = 0;
};

} // namespace loongrisc
