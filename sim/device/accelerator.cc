#include "device/accelerator.h"

namespace loongrisc {
namespace {
constexpr std::uint32_t kWindowBytes = 256;
constexpr std::uint32_t kDeviceId = 0x4C524143U;
constexpr std::uint32_t kVersion = 0x00010000U;
} // namespace

AcceleratorDevice::AcceleratorDevice(DeviceSram& sram, HostMemory& dram)
    : sram_(sram), dram_(dram) {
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
    engine.cursor = 0;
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
  engine.cursor = 0;
  engine.error = 0;
  if (engine.id == 1U) {
    const EngineError error = checkDma(engine);
    if (error != EngineError::None) {
      enterError(engine, error);
      return;
    }
  }
  engine.state = EngineState::Busy;
}

EngineError AcceleratorDevice::checkDma(const Engine& engine) const {
  const std::uint32_t host = engine.latched[0];
  const std::uint32_t sramAddr = engine.latched[1];
  const std::uint32_t count = engine.latched[2];
  const std::uint32_t direction = engine.latched[3];
  if (direction > 2U || count == 0U) {
    return EngineError::BadConfig;
  }
  if ((count & 3U) != 0U || (sramAddr & 3U) != 0U ||
      (direction != 2U && (host & 3U) != 0U)) {
    return EngineError::Misaligned;
  }
  if (static_cast<std::uint64_t>(sramAddr) + count > sram_.size()) {
    return EngineError::SramOutOfBounds;
  }
  if (direction != 2U &&
      static_cast<std::uint64_t>(host) + count > dram_.size()) {
    return EngineError::HostOutOfBounds;
  }
  return EngineError::None;
}

void AcceleratorDevice::tickDma(Engine& engine) {
  const std::uint32_t host = engine.latched[0] + engine.cursor;
  const std::uint32_t sramAddr = engine.latched[1] + engine.cursor;
  const std::uint32_t direction = engine.latched[3];
  if (direction == 2U) {
    sram_.writeWord(sramAddr, engine.latched[4]);
  } else if (direction == 0U) {
    std::uint32_t value = 0;
    dram_.load(host, 4U, &value);
    sram_.writeWord(sramAddr, value);
  } else {
    std::uint32_t value = 0;
    sram_.readWord(sramAddr, &value);
    dram_.store(host, 4U, value);
  }
  engine.cursor += 4U;
  if (engine.cursor == engine.latched[2]) {
    engine.state = EngineState::Done;
  }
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
  // SystemBus 把 0xFFFF0000 以上的访问转到这里。低于该地址的是 Host
  // DRAM，不属于本设备。
  MmioResponse response;
  if (addr < kGlobalBase) {
    return response;
  }
  // 256 字节为一个窗口：Global，以及 DMA/Matrix/Vector 三个
  // Engine。窗口之间的空洞保持未映射。
  const bool global = addr >= kGlobalBase && addr < kGlobalBase + kWindowBytes;
  std::uint32_t offset = 0;
  Engine* engine = engineAt(addr, &offset);
  if (!global && engine == nullptr) {
    return response;
  }
  // MMIO 只接受对齐的 32 位读写。字节、半字或未对齐访问不改变任何寄存器。
  if (width != 4U || (addr & 3U) != 0U) {
    response.status = MmioStatus::SlaveError;
    return response;
  }
  response.status = MmioStatus::Ok;
  if (global) {
    // 全局窗口只提供设备标识、版本、SRAM 容量、汇总状态和最近错误。除 RESET
    // 外全部只读。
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
    // 写 1 到 RESET 只恢复三个 Engine 的状态，不清 Device SRAM。
    if (globalOffset == 0x14 && data == 1U) {
      resetEngines();
    }
    return response;
  }
  // 其余命中的窗口是某个 Engine：读配置或状态，写配置、START 或 CLEAR。
  if (!write) {
    response.data = readEngine(*engine, offset);
    return response;
  }
  writeEngine(*engine, offset, data);
  return response;
}

void AcceleratorDevice::tick() {
  for (Engine& engine : engines_) {
    if (engine.state != EngineState::Busy) {
      continue;
    }
    if (engine.id == 1U) {
      tickDma(engine);
    } else {
      engine.state = EngineState::Done;
    }
  }
}

} // namespace loongrisc
