#include "functional/dma_engine.h"

#include "functional/trace.h"

namespace loongrisc {

void DmaEngine::reset() {
  config_.fill(0);
  latched_.fill(0);
  cursor_ = 0;
  state_ = EngineState::Idle;
  error_ = 0;
}

void DmaEngine::fail(EngineError error) {
  state_ = EngineState::Error;
  error_ = static_cast<std::uint32_t>(error);
}

EngineError DmaEngine::check(const DeviceSram& sram,
                             const HostMemory& dram) const {
  const std::uint32_t host = latched_[0];
  const std::uint32_t sramAddr = latched_[1];
  const std::uint32_t count = latched_[2];
  const std::uint32_t direction = latched_[3];
  if (direction > 2U || count == 0U) {
    return EngineError::BadConfig;
  }
  if ((count & 3U) != 0U || (sramAddr & 3U) != 0U ||
      (direction != 2U && (host & 3U) != 0U)) {
    return EngineError::Misaligned;
  }
  if (static_cast<std::uint64_t>(sramAddr) + count > sram.size()) {
    return EngineError::SramOutOfBounds;
  }
  if (direction != 2U &&
      static_cast<std::uint64_t>(host) + count > dram.size()) {
    return EngineError::HostOutOfBounds;
  }
  return EngineError::None;
}

MmioResponse DmaEngine::access(std::uint32_t offset, bool write,
                               std::uint32_t data, DeviceSram& sram,
                               HostMemory& dram, bool fromScalar,
                               bool scalarBusy, bool trace) {
  MmioResponse response;
  response.status = MmioStatus::Ok;
  if (!write) {
    if ((offset & 3U) == 0U && offset / 4U < config_.size()) {
      response.data = config_[offset / 4U];
    } else if (offset == 0xF4) {
      response.data = static_cast<std::uint32_t>(state_);
    } else if (offset == 0xF8) {
      response.data = error_;
    }
    return response;
  }
  if (state_ == EngineState::Busy) {
    return response;
  }
  if ((offset & 3U) == 0U && offset / 4U < config_.size()) {
    config_[offset / 4U] = data;
    return response;
  }
  if (offset != 0xF0) {
    return response;
  }
  if ((data & ~0x3U) != 0U || (data & 0x3U) == 0x3U) {
    fail(EngineError::BadConfig);
    return response;
  }
  if ((data & 2U) != 0U &&
      (state_ == EngineState::Done || state_ == EngineState::Error)) {
    state_ = EngineState::Idle;
    error_ = 0;
  }
  if ((data & 1U) == 0U || state_ == EngineState::Error) {
    return response;
  }
  if (scalarBusy || fromScalar) {
    fail(EngineError::Ownership);
    if (trace) {
      tracef("ENGINE dma ERROR code=%u\n", error_);
    }
    return response;
  }
  latched_ = config_;
  cursor_ = 0;
  const EngineError checked = check(sram, dram);
  if (checked != EngineError::None) {
    fail(checked);
    if (trace) {
      tracef("ENGINE dma ERROR code=%u\n", error_);
    }
    return response;
  }
  state_ = EngineState::Busy;
  if (trace) {
    tracef("ENGINE dma BUSY dir=%u host=0x%08x sram=0x%08x count=%u\n",
           latched_[3], latched_[0], latched_[1], latched_[2]);
  }
  return response;
}

void DmaEngine::tick(DeviceSram& sram, HostMemory& dram, bool trace) {
  if (state_ != EngineState::Busy) {
    return;
  }
  const std::uint32_t host = latched_[0] + cursor_;
  const std::uint32_t sramAddr = latched_[1] + cursor_;
  const std::uint32_t direction = latched_[3];
  if (direction == 2U) {
    sram.writeWord(sramAddr, latched_[4]);
  } else if (direction == 0U) {
    std::uint32_t value = 0;
    dram.load(host, 4U, &value);
    sram.writeWord(sramAddr, value);
  } else {
    std::uint32_t value = 0;
    sram.readWord(sramAddr, &value);
    dram.store(host, 4U, value);
  }
  cursor_ += 4U;
  if (cursor_ == latched_[2]) {
    state_ = EngineState::Done;
    if (trace) {
      tracef("ENGINE dma DONE\n");
    }
  }
}

} // namespace loongrisc
