#include "cmodel/scalar_module.h"

namespace loongrisc {

ScalarModule::ScalarModule(sc_core::sc_module_name name)
    : sc_core::sc_module(name) {}

void ScalarModule::rebind(DeviceSram& sram) {
  sram_ = &sram;
}

void ScalarModule::reset() {
  core_.reset();
  resetTiming();
}

void ScalarModule::resetTiming() {
  remaining_ = 0;
}

void ScalarModule::setTrace(bool enabled) {
  trace_ = enabled;
}

void ScalarModule::advance(bool sramGranted, const SimulatorConfig& config,
                           const ScalarCore::Io& io) {
  if (!core_.busy()) {
    resetTiming();
    return;
  }
  if (!sramGranted) {
    return;
  }
  const std::uint32_t period = config.scalarInstructionCycles == 0U
                                   ? 1U
                                   : config.scalarInstructionCycles;
  if (remaining_ == 0U) {
    remaining_ = period;
  }
  --remaining_;
  if (remaining_ == 0U) {
    core_.step(io);
    remaining_ = 0;
  }
}

} // namespace loongrisc
