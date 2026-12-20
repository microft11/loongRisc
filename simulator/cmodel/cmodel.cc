#include "cmodel/cmodel.h"

#include <cstdint>
#include <memory>

#include <systemc.h>

#include "cmodel/dram_module.h"
#include "cmodel/host_core_module.h"
#include "cmodel/mmio_module.h"
#include "cmodel/runtime_state.h"
#include "cmodel/system_bus_module.h"
#include "cmodel/tlm_util.h"

namespace loongrisc {
namespace {

struct Runtime {
  CmodelContext context;
  sc_core::sc_clock clock;
  DramModule dram;
  MmioModule mmio;
  SystemBusModule bus;
  HostCoreModule host;
  DeviceModule device;

  Runtime()
      : clock("cmodel_clock", cyclePeriod(), 0.5,
              sc_core::sc_time(0.5, sc_core::SC_NS), true),
        dram("dram", &context), mmio("mmio", &context), bus("bus", &context),
        host("host", &context), device("device") {
    host.busSocket.bind(bus.hostSocket);
    bus.dramSocket.bind(dram.socket);
    bus.mmioSocket.bind(mmio.socket);
    device.clk(clock);
  }

  void reset(std::size_t dramBytes, std::size_t sramBytes) {
    context.sessionActive = false;
    context.dram = std::make_unique<HostMemory>(dramBytes);
    context.sram = std::make_unique<DeviceSram>(sramBytes);
    context.bus = std::make_unique<SystemBus>(*context.dram);
    context.host = std::make_unique<HostCore>(*context.bus);
    context.config = SimulatorConfig{};
    context.stats = SimulatorStats{};
    context.sessionActive = true;
    context.hostStopped = false;
    context.hostRunPending = false;
    context.trace = false;
    context.epoch++;
    context.sessionStartTime = sc_core::sc_time_stamp();

    device.rebind(*context.sram, *context.dram);
    device.setConfig(context.config);
    device.setStats(&context.stats);
    device.reset();
    context.device = &device;
    context.bus->attach(device);
  }

  void syncCycles() {
    const sc_core::sc_time elapsed =
        sc_core::sc_time_stamp() - context.sessionStartTime;
    context.stats.cycles = static_cast<std::uint64_t>(elapsed / cyclePeriod());
  }
};

Runtime& runtime() {
  // SystemC 的 elaboration 每个进程只允许一次；运行时及其模块保持进程生命周期。
  static Runtime* instance = new Runtime();
  return *instance;
}

void setTrace(CmodelContext& context, bool enabled) {
  context.trace = enabled;
  if (context.device != nullptr) {
    context.device->setTrace(enabled);
  }
}

} // namespace

Simulator::Simulator(std::size_t memoryBytes)
    : Simulator(memoryBytes, DeviceSram::kDefaultBytes) {}

Simulator::Simulator(std::size_t memoryBytes, std::size_t sramBytes) {
  runtime().reset(memoryBytes, sramBytes);
}

Simulator::~Simulator() {
  runtime().context.sessionActive = false;
}

void Simulator::setConfig(const SimulatorConfig& config) {
  Runtime& rt = runtime();
  rt.context.config = config;
  rt.device.setConfig(config);
}

const SimulatorConfig& Simulator::config() const {
  return runtime().context.config;
}

bool Simulator::loadProgramWords(const std::vector<std::uint32_t>& words,
                                 std::uint32_t baseAddr) {
  Runtime& rt = runtime();
  CmodelContext& context = rt.context;
  if (context.bus == nullptr || context.host == nullptr) {
    return false;
  }
  std::uint32_t addr = baseAddr;
  for (std::uint32_t word : words) {
    const BusResponse response = context.bus->access(
        BusRequest{SystemBus::kCoreData, addr, BusSize::Word, true, word});
    if (response.status != BusStatus::Ok) {
      context.host->fault(FaultCause::StoreAccessFault, baseAddr, addr);
      return false;
    }
    addr += 4U;
  }
  context.host->pc = baseAddr;
  context.host->status = CoreStatus::Running;
  context.host->faultCause = FaultCause::None;
  context.host->faultPc = 0;
  context.host->faultAddress = 0;
  context.hostStopped = false;
  context.hostRunPending = true;
  rt.host.notifyStart();
  return true;
}

bool Simulator::loadImage(const ProgramImage& image) {
  Runtime& rt = runtime();
  CmodelContext& context = rt.context;
  if (context.bus == nullptr || context.host == nullptr) {
    return false;
  }
  for (const MemorySegment& segment : image.segments) {
    std::uint32_t addr = segment.address;
    std::size_t index = 0;
    while (index < segment.bytes.size()) {
      const std::size_t remaining = segment.bytes.size() - index;
      BusSize size = BusSize::Byte;
      std::uint32_t value = segment.bytes[index];
      if ((addr & 3U) == 0U && remaining >= 4U) {
        size = BusSize::Word;
        value = static_cast<std::uint32_t>(segment.bytes[index]) |
                (static_cast<std::uint32_t>(segment.bytes[index + 1U]) << 8U) |
                (static_cast<std::uint32_t>(segment.bytes[index + 2U]) << 16U) |
                (static_cast<std::uint32_t>(segment.bytes[index + 3U]) << 24U);
      } else if ((addr & 1U) == 0U && remaining >= 2U) {
        size = BusSize::Half;
        value = static_cast<std::uint32_t>(segment.bytes[index]) |
                (static_cast<std::uint32_t>(segment.bytes[index + 1U]) << 8U);
      }
      const BusResponse response = context.bus->access(
          BusRequest{SystemBus::kCoreData, addr, size, true, value});
      if (response.status != BusStatus::Ok) {
        context.host->fault(FaultCause::StoreAccessFault, image.entry, addr);
        return false;
      }
      const auto width = static_cast<std::uint32_t>(size);
      addr += width;
      index += width;
    }
  }
  if ((image.entry & 3U) != 0U) {
    context.host->fault(FaultCause::InstructionMisaligned, image.entry,
                        image.entry);
    return false;
  }
  context.host->pc = image.entry;
  context.host->status = CoreStatus::Running;
  context.host->faultCause = FaultCause::None;
  context.host->faultPc = 0;
  context.host->faultAddress = 0;
  context.hostStopped = false;
  context.hostRunPending = true;
  rt.host.notifyStart();
  return true;
}

void Simulator::tick(bool trace) {
  Runtime& rt = runtime();
  if (!rt.context.sessionActive) {
    return;
  }
  setTrace(rt.context, trace);
  sc_core::sc_start(cyclePeriod());
  setTrace(rt.context, false);
  rt.syncCycles();
}

void Simulator::runCycles(std::uint64_t maxCycles, bool trace) {
  Runtime& rt = runtime();
  if (!rt.context.sessionActive || maxCycles == 0U) {
    return;
  }
  setTrace(rt.context, trace);
  sc_core::sc_start(cyclePeriod() * static_cast<double>(maxCycles));
  setTrace(rt.context, false);
  rt.syncCycles();
}

bool Simulator::runUntilHalt(std::uint64_t maxCycles, bool trace) {
  Runtime& rt = runtime();
  if (!rt.context.sessionActive) {
    return false;
  }
  if (!rt.context.hostStopped && maxCycles > 0U) {
    setTrace(rt.context, trace);
    sc_core::sc_start(cyclePeriod() * static_cast<double>(maxCycles));
    setTrace(rt.context, false);
  }
  rt.syncCycles();
  return rt.context.hostStopped;
}

bool Simulator::hostStopped() const {
  return runtime().context.hostStopped;
}

const SimulatorStats& Simulator::stats() const {
  return runtime().context.stats;
}

void Simulator::resetStats() {
  Runtime& rt = runtime();
  rt.context.stats = SimulatorStats{};
  rt.context.sessionStartTime = sc_core::sc_time_stamp();
}

std::uint64_t Simulator::cycle() const {
  return runtime().context.stats.cycles;
}

HostCore& Simulator::state() {
  return *runtime().context.host;
}

const HostCore& Simulator::state() const {
  return *runtime().context.host;
}

SystemBus& Simulator::bus() {
  return *runtime().context.bus;
}

HostMemory& Simulator::dram() {
  return *runtime().context.dram;
}

const HostMemory& Simulator::dram() const {
  return *runtime().context.dram;
}

DeviceSram& Simulator::sram() {
  return *runtime().context.sram;
}

DeviceModule& Simulator::device() {
  return *runtime().context.device;
}

} // namespace loongrisc
