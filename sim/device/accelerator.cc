#include "device/accelerator.h"

namespace loongrisc {
namespace {
constexpr std::uint32_t kWindowBytes = 256;
constexpr std::uint32_t kDeviceId = 0x4C524143U;
constexpr std::uint32_t kVersion = 0x00010000U;
} // namespace

AcceleratorDevice::AcceleratorDevice(DeviceSram& sram) : sram_(sram) {
  engines_[0] = Engine{kDmaBase, 1, 0x14, 0x18, 0x1C};
  engines_[1] = Engine{kMatrixBase, 2, 0x40, 0x44, 0x48};
  engines_[2] = Engine{kVectorBase, 3, 0x24, 0x28, 0x2C};
  const std::uint32_t dmaConfig[] = {0x00, 0x04, 0x08, 0x0C, 0x10};
  const std::uint32_t matrixConfig[] = {0x00, 0x04, 0x08, 0x0C, 0x10, 0x14,
                                        0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C,
                                        0x30, 0x34, 0x38, 0x3C};
  const std::uint32_t vectorConfig[] = {0x00, 0x04, 0x08, 0x0C, 0x10,
                                        0x14, 0x18, 0x1C, 0x20};
  for (std::uint32_t offset : dmaConfig) {
    engines_[0].writable[offset / 4U] = true;
  }
  for (std::uint32_t offset : matrixConfig) {
    engines_[1].writable[offset / 4U] = true;
  }
  for (std::uint32_t offset : vectorConfig) {
    engines_[2].writable[offset / 4U] = true;
  }
}

AcceleratorDevice::Engine* AcceleratorDevice::engineAt(std::uint32_t addr,
                                                       std::uint32_t* offset) {
  return const_cast<Engine*>(
      static_cast<const AcceleratorDevice*>(this)->engineAt(addr, offset));
}

const AcceleratorDevice::Engine*
AcceleratorDevice::engineAt(std::uint32_t addr, std::uint32_t* offset) const {
  for (const Engine& engine : engines_) {
    if (addr >= engine.base && addr < engine.base + kWindowBytes) {
      *offset = addr - engine.base;
      return &engine;
    }
  }
  return nullptr;
}

bool AcceleratorDevice::configOffset(const Engine& engine, std::uint32_t offset,
                                     std::size_t* index) const {
  if ((offset & 3U) != 0U || offset / 4U >= engine.writable.size() ||
      !engine.writable[offset / 4U]) {
    return false;
  }
  *index = offset / 4U;
  return true;
}

void AcceleratorDevice::enterError(Engine& engine, EngineError error) {
  engine.state = EngineState::Error;
  engine.error = static_cast<std::uint32_t>(error);
  lastError_ = engine.error | (engine.id << 8U);
}

void AcceleratorDevice::resetEngines() {
  for (Engine& engine : engines_) {
    engine.state = EngineState::Idle;
    engine.error = 0;
    engine.config.fill(0);
    engine.latched.fill(0);
  }
  lastError_ = 0;
}

std::uint32_t AcceleratorDevice::deviceStatus() const {
  bool done = false;
  bool error = false;
  for (const Engine& engine : engines_) {
    if (engine.state == EngineState::Busy) {
      return static_cast<std::uint32_t>(EngineState::Busy);
    }
    done = done || engine.state == EngineState::Done;
    error = error || engine.state == EngineState::Error;
  }
  if (error) {
    return static_cast<std::uint32_t>(EngineState::Error);
  }
  return static_cast<std::uint32_t>(done ? EngineState::Done
                                         : EngineState::Idle);
}

void AcceleratorDevice::start(Engine& engine) {
  if (engine.state == EngineState::Busy || engine.state == EngineState::Error) {
    return;
  }
  engine.latched = engine.config;
  engine.error = 0;
  engine.state = EngineState::Busy;
}

void AcceleratorDevice::clear(Engine& engine) {
  if (engine.state == EngineState::Done || engine.state == EngineState::Error) {
    engine.state = EngineState::Idle;
    engine.error = 0;
  }
}

std::uint32_t AcceleratorDevice::readEngine(const Engine& engine,
                                            std::uint32_t offset) const {
  if (offset == engine.statusReg) {
    return static_cast<std::uint32_t>(engine.state);
  }
  if (offset == engine.errorReg) {
    return engine.error;
  }
  std::size_t index = 0;
  if (configOffset(engine, offset, &index)) {
    return engine.config[index];
  }
  return 0;
}

void AcceleratorDevice::writeEngine(Engine& engine, std::uint32_t offset,
                                    std::uint32_t data) {
  if (engine.state == EngineState::Busy) {
    return;
  }
  std::size_t index = 0;
  if (configOffset(engine, offset, &index)) {
    engine.config[index] = data;
    return;
  }
  if (offset != engine.control) {
    return;
  }
  const bool reserved = (data & ~0x3U) != 0U;
  const bool startBit = (data & 1U) != 0U;
  const bool clearBit = (data & 2U) != 0U;
  if (reserved || (startBit && clearBit)) {
    if (engine.state == EngineState::Idle ||
        engine.state == EngineState::Done) {
      enterError(engine, EngineError::BadConfig);
    }
    return;
  }
  if (startBit) {
    start(engine);
  } else if (clearBit) {
    clear(engine);
  }
}

MmioResponse AcceleratorDevice::access(std::uint32_t addr, std::uint32_t width,
                                       bool write, std::uint32_t data) {
  MmioResponse response;
  if (addr < kGlobalBase) {
    return response;
  }
  const bool global = addr >= kGlobalBase && addr < kGlobalBase + kWindowBytes;
  std::uint32_t offset = 0;
  Engine* engine = engineAt(addr, &offset);
  if (!global && engine == nullptr) {
    return response;
  }
  if (width != 4U || (addr & 3U) != 0U) {
    response.status = MmioStatus::SlaveError;
    return response;
  }
  response.status = MmioStatus::Ok;
  if (global) {
    const std::uint32_t globalOffset = addr - kGlobalBase;
    if (!write) {
      switch (globalOffset) {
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
      default:
        break;
      }
      return response;
    }
    if (globalOffset == 0x14 && data == 1U) {
      resetEngines();
    }
    return response;
  }
  if (!write) {
    response.data = readEngine(*engine, offset);
    return response;
  }
  writeEngine(*engine, offset, data);
  return response;
}

void AcceleratorDevice::tick() {
  for (Engine& engine : engines_) {
    if (engine.state == EngineState::Busy) {
      engine.state = EngineState::Done;
    }
  }
}

} // namespace loongrisc
