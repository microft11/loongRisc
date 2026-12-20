#pragma once

#include <cstdint>
#include <memory>

#include <systemc.h>

#include "cmodel/cmodel_types.h"
#include "cmodel/device_module.h"
#include "functional/device_sram.h"
#include "functional/host_core.h"
#include "functional/host_memory.h"
#include "functional/system_bus.h"

namespace loongrisc {

// cmodel 顶层装配上下文：持有所有功能对象和动态运行状态。
// 各 SystemC 模块通过该上下文共享 DRAM/SRAM/Bus/Host/Device/配置/统计。
struct CmodelContext {
  std::unique_ptr<HostMemory> dram;
  std::unique_ptr<DeviceSram> sram;
  std::unique_ptr<SystemBus> bus;
  std::unique_ptr<HostCore> host;
  DeviceModule* device = nullptr;
  SimulatorConfig config;
  SimulatorStats stats;
  bool sessionActive = false;
  bool hostStopped = false;
  bool hostRunPending = false;
  bool trace = false;
  std::uint64_t epoch = 0;
  sc_core::sc_time sessionStartTime = sc_core::SC_ZERO_TIME;
};

} // namespace loongrisc
