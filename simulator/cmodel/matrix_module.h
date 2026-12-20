#pragma once

#include <cstdint>

#include <systemc.h>

#include "cmodel/cmodel_types.h"
#include "functional/device_sram.h"
#include "functional/matrix_engine.h"

namespace loongrisc {

// Matrix Engine 的 SystemC 模块：持有功能计算 MatrixEngine 和自身时序 FSM。
class MatrixModule : public sc_core::sc_module {
public:
  sc_core::sc_in<bool> clk;

  explicit MatrixModule(sc_core::sc_module_name name);

  void rebind(DeviceSram& sram);
  void reset();
  void setTrace(bool enabled);

  void advance(bool sramGranted, const SimulatorConfig& config);

  MatrixEngine& engine() {
    return engine_;
  }
  const MatrixEngine& engine() const {
    return engine_;
  }

private:
  void resetTiming();

  DeviceSram* sram_ = nullptr;
  MatrixEngine engine_;
  bool trace_ = false;
  bool active_ = false;
  bool starting_ = false;
  std::uint32_t remaining_ = 0;
};

} // namespace loongrisc
