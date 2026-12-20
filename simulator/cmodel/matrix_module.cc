#include "cmodel/matrix_module.h"

namespace loongrisc {

MatrixModule::MatrixModule(sc_core::sc_module_name name)
    : sc_core::sc_module(name) {}

void MatrixModule::rebind(DeviceSram& sram) {
  sram_ = &sram;
}

void MatrixModule::reset() {
  engine_.reset();
  resetTiming();
}

void MatrixModule::resetTiming() {
  active_ = false;
  starting_ = false;
  remaining_ = 0;
}

void MatrixModule::setTrace(bool enabled) {
  trace_ = enabled;
}

void MatrixModule::advance(bool sramGranted, const SimulatorConfig& config) {
  if (!engine_.busy()) {
    resetTiming();
    return;
  }
  const std::uint32_t period =
      config.matrixMacCycles == 0U ? 1U : config.matrixMacCycles;
  if (!active_) {
    active_ = true;
    starting_ = true;
    remaining_ = config.engineStartCycles;
  }
  if (!sramGranted) {
    return;
  }
  bool skippedForStart = false;
  if (starting_) {
    if (remaining_ == 0U) {
      starting_ = false;
      remaining_ = period;
    } else {
      --remaining_;
      if (remaining_ == 0U) {
        starting_ = false;
        remaining_ = period;
        skippedForStart = true;
      }
    }
  }
  if (!starting_ && !skippedForStart) {
    --remaining_;
    if (remaining_ == 0U) {
      engine_.tick(*sram_, trace_);
      remaining_ = period;
      if (!engine_.busy()) {
        reset();
      }
    }
  }
}

} // namespace loongrisc
