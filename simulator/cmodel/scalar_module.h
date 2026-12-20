#pragma once

#include <cstdint>

#include <systemc.h>

#include "cmodel/cmodel_types.h"
#include "functional/device_sram.h"
#include "functional/scalar_core.h"

namespace loongrisc {

// Scalar Core 的 SystemC 模块：持有功能计算 ScalarCore 和自身时序 FSM。
class ScalarModule : public sc_core::sc_module {
public:
  sc_core::sc_in<bool> clk;

  explicit ScalarModule(sc_core::sc_module_name name);

  void rebind(DeviceSram& sram);
  void reset();
  void setTrace(bool enabled);

  void advance(bool sramGranted, const SimulatorConfig& config,
               const ScalarCore::Io& io);

  ScalarCore& core() {
    return core_;
  }
  const ScalarCore& core() const {
    return core_;
  }

private:
  void resetTiming();

  DeviceSram* sram_ = nullptr;
  ScalarCore core_;
  bool trace_ = false;
  std::uint32_t remaining_ = 0;
};

} // namespace loongrisc
