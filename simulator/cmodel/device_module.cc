#include "cmodel/device_module.h"

#include "functional/trace.h"

namespace loongrisc {
namespace {
constexpr std::uint32_t kWindowBytes = 256;
constexpr std::uint32_t kDeviceId = 0x4C524143U;
constexpr std::uint32_t kVersion = 0x00010000U;

bool inWindow(std::uint32_t addr, std::uint32_t base) {
  return addr >= base && addr < base + kWindowBytes;
}

struct MmioTrace {
  bool enabled = false;
  std::uint32_t addr = 0;
  bool write = false;
  std::uint32_t data = 0;
  const MmioResponse* response = nullptr;

  ~MmioTrace() {
    if (!enabled || response == nullptr) {
      return;
    }
    tracef("MMIO addr=0x%08x %s data=0x%08x\n", addr, write ? "W" : "R",
           write ? data : response->data);
  }
};
} // namespace

DeviceModule::DeviceModule(sc_core::sc_module_name name)
    : sc_core::sc_module(name), sram_("sram"), dma_("dma"), scalar_("scalar"),
      matrix_("matrix"), vector_("vector") {
  SC_METHOD(onClock);
  sensitive << clk.pos();
  sram_.clk(clk);
  dma_.clk(clk);
  scalar_.clk(clk);
  matrix_.clk(clk);
  vector_.clk(clk);
}

void DeviceModule::rebind(DeviceSram& sram, HostMemory& dram) {
  dram_ = &dram;
  sram_.rebind(sram);
  dma_.rebind(sram, dram);
  scalar_.rebind(sram);
  matrix_.rebind(sram);
  vector_.rebind(sram);
}

void DeviceModule::reset() {
  resetAll();
}

void DeviceModule::setTrace(bool enabled) {
  trace_ = enabled;
  dma_.setTrace(enabled);
  scalar_.setTrace(enabled);
  matrix_.setTrace(enabled);
  vector_.setTrace(enabled);
}

void DeviceModule::setConfig(const SimulatorConfig& config) {
  config_ = config;
  sram_.setConfig(config);
}

void DeviceModule::setStats(SimulatorStats* stats) {
  stats_ = stats;
  sram_.setStats(stats);
}

void DeviceModule::resetAll() {
  sram_.reset();
  dma_.reset();
  scalar_.reset();
  matrix_.reset();
  vector_.reset();
  lastError_ = 0;
}

std::uint32_t DeviceModule::deviceStatus() const {
  const EngineState states[] = {dma_.engine().state(), scalar_.core().state(),
                                matrix_.engine().state(),
                                vector_.engine().state()};
  bool done = false;
  bool error = false;
  for (EngineState state : states) {
    if (state == EngineState::Busy) {
      return static_cast<std::uint32_t>(EngineState::Busy);
    }
    done = done || state == EngineState::Done;
    error = error || state == EngineState::Error;
  }
  if (error) {
    return static_cast<std::uint32_t>(EngineState::Error);
  }
  return static_cast<std::uint32_t>(done ? EngineState::Done
                                         : EngineState::Idle);
}

void DeviceModule::observe(std::uint32_t id, EngineState state,
                           std::uint32_t error) {
  if (state == EngineState::Error) {
    lastError_ = error | (id << 8U);
  }
}

MmioResponse DeviceModule::access(std::uint32_t addr, std::uint32_t width,
                                  bool write, std::uint32_t data) {
  MmioResponse response;
  if (addr < kGlobalBase) {
    return response;
  }
  const bool global = inWindow(addr, kGlobalBase);
  const bool dmaWindow = inWindow(addr, kDmaBase);
  const bool matrixWindow = inWindow(addr, kMatrixBase);
  const bool vectorWindow = inWindow(addr, kVectorBase);
  const bool scalarWindow = inWindow(addr, kScalarBase);
  if (!global && !dmaWindow && !matrixWindow && !vectorWindow &&
      !scalarWindow) {
    return response;
  }
  if (width != 4U || (addr & 3U) != 0U) {
    response.status = MmioStatus::SlaveError;
    return response;
  }
  response.status = MmioStatus::Ok;
  const MmioTrace traced{trace_, addr, write, data, &response};
  if (global) {
    const std::uint32_t offset = addr - kGlobalBase;
    if (!write) {
      switch (offset) {
      case 0x00:
        response.data = kDeviceId;
        break;
      case 0x04:
        response.data = kVersion;
        break;
      case 0x08:
        response.data = static_cast<std::uint32_t>(sram_.storage().size());
        break;
      case 0x0C:
        response.data = deviceStatus();
        break;
      case 0x10:
        response.data = lastError_;
        break;
      case 0x18:
        response.data = scalarBusy() ? 1U : 0U;
        break;
      default:
        break;
      }
      return response;
    }
    if (offset == 0x14 && data == 1U) {
      resetAll();
    }
    return response;
  }
  if (scalarWindow) {
    const std::uint32_t offset = addr - kScalarBase;
    if (!write) {
      response.data = scalar_.core().read(offset);
    } else {
      ScalarCore::Io io{&sram_.storage(), nullptr, nullptr, nullptr, trace_};
      scalar_.core().write(offset, data, io);
      observe(4U, scalar_.core().state(), scalar_.core().error());
    }
    return response;
  }
  if (dmaWindow) {
    response =
        dma_.engine().access(addr - kDmaBase, write, data, sram_.storage(),
                             *dram_, false, scalarBusy(), trace_);
    observe(1U, dma_.engine().state(), dma_.engine().error());
    return response;
  }
  if (matrixWindow) {
    response =
        matrix_.engine().access(addr - kMatrixBase, write, data,
                                sram_.storage(), false, scalarBusy(), trace_);
    observe(2U, matrix_.engine().state(), matrix_.engine().error());
    return response;
  }
  response =
      vector_.engine().access(addr - kVectorBase, write, data, sram_.storage(),
                              false, scalarBusy(), trace_);
  observe(3U, vector_.engine().state(), vector_.engine().error());
  return response;
}

MmioResponse DeviceModule::scalarAccess(std::uint32_t addr, std::uint32_t width,
                                        bool write, std::uint32_t data) {
  MmioResponse response;
  const bool matrixWindow = inWindow(addr, kMatrixBase);
  const bool vectorWindow = inWindow(addr, kVectorBase);
  if ((!matrixWindow && !vectorWindow) || width != 4U || (addr & 3U) != 0U) {
    response.status = MmioStatus::SlaveError;
    return response;
  }
  response.status = MmioStatus::Ok;
  const MmioTrace traced{trace_, addr, write, data, &response};
  if (matrixWindow) {
    response =
        matrix_.engine().access(addr - kMatrixBase, write, data,
                                sram_.storage(), true, scalarBusy(), trace_);
    observe(2U, matrix_.engine().state(), matrix_.engine().error());
  } else {
    response =
        vector_.engine().access(addr - kVectorBase, write, data,
                                sram_.storage(), true, scalarBusy(), trace_);
    observe(3U, vector_.engine().state(), vector_.engine().error());
  }
  return response;
}

void DeviceModule::onClock() {
  if (sc_core::sc_time_stamp() == sc_core::SC_ZERO_TIME) {
    return;
  }
  const bool matrixBusy = matrix_.engine().busy();
  const bool vectorBusy = vector_.engine().busy();
  const bool scalarBusy = scalar_.core().busy();
  const bool dmaSramRequest = dma_.sramRequest();

  if (stats_ != nullptr) {
    if (dma_.engine().busy()) {
      stats_->dmaBusyCycles++;
    }
    if (matrixBusy) {
      stats_->matrixBusyCycles++;
    }
    if (vectorBusy) {
      stats_->vectorBusyCycles++;
    }
    if (scalarBusy) {
      stats_->scalarBusyCycles++;
    }
    if (scalarBusy && (matrixBusy || vectorBusy)) {
      stats_->scalarStallCycles++;
    }
  }

  const SramModule::Owner owner =
      sram_.arbitrate(matrixBusy, vectorBusy, scalarBusy, dmaSramRequest);
  matrix_.advance(owner == SramModule::Owner::Matrix, config_);
  vector_.advance(owner == SramModule::Owner::Vector, config_);
  dma_.advance(owner == SramModule::Owner::Dma, config_);

  ScalarCore::Io io{
      &sram_.storage(),
      [](void* ctx) {
        return static_cast<DeviceModule*>(ctx)->matrixOrVectorBusy();
      },
      [](void* ctx, std::uint32_t addr, std::uint32_t width, bool write,
         std::uint32_t data) {
        return static_cast<DeviceModule*>(ctx)->scalarAccess(addr, width, write,
                                                             data);
      },
      this, trace_};
  scalar_.advance(owner == SramModule::Owner::Scalar, config_, io);

  observe(1U, dma_.engine().state(), dma_.engine().error());
  observe(2U, matrix_.engine().state(), matrix_.engine().error());
  observe(3U, vector_.engine().state(), vector_.engine().error());
  observe(4U, scalar_.core().state(), scalar_.core().error());
}

} // namespace loongrisc
