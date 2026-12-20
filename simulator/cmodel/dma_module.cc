#include "cmodel/dma_module.h"

namespace loongrisc {

DmaModule::DmaModule(sc_core::sc_module_name name) : sc_core::sc_module(name) {}

void DmaModule::rebind(DeviceSram& sram, HostMemory& dram) {
  sram_ = &sram;
  dram_ = &dram;
}

void DmaModule::reset() {
  engine_.reset();
  resetTiming();
}

void DmaModule::resetTiming() {
  phase_ = Phase::Idle;
  startRemaining_ = 0;
  dramRemaining_ = 0;
  sramRemaining_ = 0;
}

void DmaModule::setTrace(bool enabled) {
  trace_ = enabled;
}

bool DmaModule::sramRequest() const {
  return engine_.busy() && phase_ == Phase::Sram;
}

bool DmaModule::dramActive() const {
  return engine_.busy() && phase_ == Phase::Dram;
}

void DmaModule::advance(bool sramGranted, const SimulatorConfig& config) {
  if (!engine_.busy()) {
    resetTiming();
    return;
  }
  const std::uint32_t beat =
      config.dmaBeatCycles == 0U ? 1U : config.dmaBeatCycles;
  const Phase phaseAtStart = phase_;
  auto enterDataPhase = [&] {
    const std::uint32_t direction = engine_.latchedDirection();
    if (direction == 2U) { // fill
      phase_ = Phase::Sram;
      sramRemaining_ = beat;
    } else { // h2d/d2h
      phase_ = Phase::Dram;
      dramRemaining_ =
          direction == 0U ? config.dramReadLatency : config.dramWriteLatency;
    }
  };
  if (phase_ == Phase::Idle) {
    phase_ = Phase::Start;
    startRemaining_ = config.engineStartCycles;
  }
  if (phase_ == Phase::Start) {
    if (startRemaining_ == 0U) {
      enterDataPhase();
    } else { // 等下个 cycle
      --startRemaining_;
      if (startRemaining_ == 0U) {
        enterDataPhase();
      }
    }
  }
  if (phaseAtStart == Phase::Dram && phase_ == Phase::Dram) {
    if (dramRemaining_ == 0U) {
      phase_ = Phase::Sram;
      sramRemaining_ = beat;
    } else {
      --dramRemaining_;
      if (dramRemaining_ == 0U) {
        phase_ = Phase::Sram;
        sramRemaining_ = beat;
      }
    }
  }
  if (sramGranted && phase_ == Phase::Sram) {
    if (sramRemaining_ == 0U) {
      sramRemaining_ = beat;
    }
    --sramRemaining_;
    if (sramRemaining_ == 0U) {
      engine_.tick(*sram_, *dram_, trace_);
      // 多字传输：搬完一个字后若仍 busy，需要重新进入数据阶段，
      // 让 H2D/D2H 的每个字都付一次 DRAM 事务延迟（FILL 继续 SRAM 节拍）。
      if (engine_.busy()) {
        enterDataPhase();
      }
    }
  }
}

} // namespace loongrisc
