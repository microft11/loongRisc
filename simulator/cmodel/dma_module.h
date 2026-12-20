#pragma once

#include <cstdint>

#include <systemc.h>

#include "cmodel/cmodel_types.h"
#include "functional/device_sram.h"
#include "functional/dma_engine.h"
#include "functional/host_memory.h"

namespace loongrisc {

// DMA Engine 的 SystemC 模块：持有功能计算 DmaEngine 和自身时序 FSM。
// 内存对象在 reset 时通过 rebind 注入，以兼容 SystemC 单次 elaboration。
class DmaModule : public sc_core::sc_module {
public:
  sc_core::sc_in<bool> clk;

  explicit DmaModule(sc_core::sc_module_name name);

  void rebind(DeviceSram& sram, HostMemory& dram);
  void reset();
  void setTrace(bool enabled);
  bool sramRequest() const;
  bool dramActive() const;

  void advance(bool sramGranted, const SimulatorConfig& config);

  DmaEngine& engine() {
    return engine_;
  }
  const DmaEngine& engine() const {
    return engine_;
  }

private:
  enum class Phase : std::uint8_t { Idle, Start, Dram, Sram };

  void resetTiming();

  DeviceSram* sram_ = nullptr;
  HostMemory* dram_ = nullptr;
  DmaEngine engine_;
  bool trace_ = false;
  Phase phase_ = Phase::Idle;
  std::uint32_t startRemaining_ = 0;
  std::uint32_t dramRemaining_ = 0;
  std::uint32_t sramRemaining_ = 0;
};

} // namespace loongrisc
