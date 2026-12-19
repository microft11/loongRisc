#include "device/accelerator.h"

#include "device/trace.h"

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

AcceleratorDevice::AcceleratorDevice(DeviceSram& sram, HostMemory& dram)
    : sram_(sram), dram_(dram) {}

void AcceleratorDevice::resetAll() {
  dma_.reset();
  scalar_.reset();
  matrix_.reset();
  vector_.reset();
  resetTimingState();
  lastError_ = 0;
}

void AcceleratorDevice::resetTimingState() {
  dmaTiming_ = EngineTimingState{};
  scalarTiming_ = EngineTimingState{};
  matrixTiming_ = EngineTimingState{};
  vectorTiming_ = EngineTimingState{};
}

std::uint32_t AcceleratorDevice::deviceStatus() const {
  const EngineState states[] = {dma_.state(), scalar_.state(), matrix_.state(),
                                vector_.state()};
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

void AcceleratorDevice::observe(std::uint32_t id, EngineState state,
                                std::uint32_t error) {
  if (state == EngineState::Error) {
    lastError_ = error | (id << 8U);
  }
}

bool AcceleratorDevice::matrixOrVectorBusy() const {
  return matrix_.busy() || vector_.busy();
}

MmioResponse AcceleratorDevice::access(std::uint32_t addr, std::uint32_t width,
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
        response.data = static_cast<std::uint32_t>(sram_.size());
        break;
      case 0x0C:
        response.data = deviceStatus();
        break;
      case 0x10:
        response.data = lastError_;
        break;
      case 0x18:
        response.data = scalar_.busy() ? 1U : 0U;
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
      response.data = scalar_.read(offset);
    } else {
      ScalarCore::Io io{&sram_, nullptr, nullptr, nullptr, trace_};
      scalar_.write(offset, data, io);
      observe(4U, scalar_.state(), scalar_.error());
    }
    return response;
  }
  if (dmaWindow) {
    response = dma_.access(addr - kDmaBase, write, data, sram_, dram_, false,
                           scalar_.busy(), trace_);
    observe(1U, dma_.state(), dma_.error());
    return response;
  }
  if (matrixWindow) {
    response = matrix_.access(addr - kMatrixBase, write, data, sram_, false,
                              scalar_.busy(), trace_);
    observe(2U, matrix_.state(), matrix_.error());
    return response;
  }
  response = vector_.access(addr - kVectorBase, write, data, sram_, false,
                            scalar_.busy(), trace_);
  observe(3U, vector_.state(), vector_.error());
  return response;
}

MmioResponse AcceleratorDevice::scalarAccess(std::uint32_t addr,
                                             std::uint32_t width, bool write,
                                             std::uint32_t data) {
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
    response = matrix_.access(addr - kMatrixBase, write, data, sram_, true,
                              scalar_.busy(), trace_);
    observe(2U, matrix_.state(), matrix_.error());
  } else {
    response = vector_.access(addr - kVectorBase, write, data, sram_, true,
                              scalar_.busy(), trace_);
    observe(3U, vector_.state(), vector_.error());
  }
  return response;
}

void AcceleratorDevice::tick() {
  dma_.tick(sram_, dram_, trace_);
  observe(1U, dma_.state(), dma_.error());
  matrix_.tick(sram_, trace_);
  vector_.tick(sram_, trace_);
  observe(2U, matrix_.state(), matrix_.error());
  observe(3U, vector_.state(), vector_.error());
  ScalarCore::Io io{
      &sram_,
      [](void* ctx) {
        return static_cast<AcceleratorDevice*>(ctx)->matrixOrVectorBusy();
      },
      [](void* ctx, std::uint32_t addr, std::uint32_t width, bool write,
         std::uint32_t data) {
        return static_cast<AcceleratorDevice*>(ctx)->scalarAccess(addr, width,
                                                                  write, data);
      },
      this, trace_};
  scalar_.step(io);
  observe(4U, scalar_.state(), scalar_.error());
}

void AcceleratorDevice::tickTimed(const TimingConfig& timing) {
  auto advance = [&](EngineTimingState& state, bool busy, std::uint32_t period,
                     auto&& step, auto&& stillBusy) {
    if (!busy) {
      state = EngineTimingState{};
      return;
    }
    if (!state.wasBusy) {
      state.wasBusy = true;
      state.delay = timing.engineStartCycles;
      state.countdown = period == 0U ? 1U : period;
    }
    if (state.delay > 0U) {
      --state.delay;
      return;
    }
    if (state.countdown > 0U) {
      --state.countdown;
    }
    if (state.countdown == 0U) {
      step();
      if (!stillBusy()) {
        state = EngineTimingState{};
      } else {
        state.countdown = period == 0U ? 1U : period;
      }
    }
  };

  const std::uint32_t dmaPeriod =
      (timing.dmaWordCycles == 0U ? 1U : timing.dmaWordCycles) +
      (dma_.busy() && dma_.latchedDirection() != 2U ? timing.dramLatencyCycles
                                                    : 0U);
  advance(
      dmaTiming_, dma_.busy(), dmaPeriod,
      [&] {
        dma_.tick(sram_, dram_, trace_);
        observe(1U, dma_.state(), dma_.error());
      },
      [&] { return dma_.busy(); });

  advance(
      matrixTiming_, matrix_.busy(),
      timing.matrixMacCycles == 0U ? 1U : timing.matrixMacCycles,
      [&] {
        matrix_.tick(sram_, trace_);
        observe(2U, matrix_.state(), matrix_.error());
      },
      [&] { return matrix_.busy(); });

  advance(
      vectorTiming_, vector_.busy(),
      timing.vectorElementCycles == 0U ? 1U : timing.vectorElementCycles,
      [&] {
        vector_.tick(sram_, trace_);
        observe(3U, vector_.state(), vector_.error());
      },
      [&] { return vector_.busy(); });

  ScalarCore::Io io{
      &sram_,
      [](void* ctx) {
        return static_cast<AcceleratorDevice*>(ctx)->matrixOrVectorBusy();
      },
      [](void* ctx, std::uint32_t addr, std::uint32_t width, bool write,
         std::uint32_t data) {
        return static_cast<AcceleratorDevice*>(ctx)->scalarAccess(addr, width,
                                                                  write, data);
      },
      this, trace_};
  advance(
      scalarTiming_, scalar_.busy(),
      timing.scalarInstructionCycles == 0U ? 1U
                                           : timing.scalarInstructionCycles,
      [&] {
        scalar_.step(io);
        observe(4U, scalar_.state(), scalar_.error());
      },
      [&] { return scalar_.busy(); });
}

} // namespace loongrisc
