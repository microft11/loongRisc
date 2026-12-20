#include "functional/device_sram.h"

#include <algorithm>
#include <stdexcept>

namespace loongrisc {

DeviceSram::DeviceSram(std::size_t bytes) {
  if (bytes < kMinBytes || bytes > kMaxBytes) {
    throw std::invalid_argument(
        "Device SRAM size is outside the supported range");
  }
  data_.assign(bytes, 0);
}

bool DeviceSram::contains(std::uint32_t addr, std::uint32_t width) const {
  return static_cast<std::uint64_t>(addr) + width <= data_.size();
}

SramStatus DeviceSram::readByte(std::uint32_t addr, std::uint8_t* data) const {
  if (!contains(addr, 1U)) {
    return SramStatus::OutOfBounds;
  }
  *data = data_[addr];
  return SramStatus::Ok;
}

SramStatus DeviceSram::readWord(std::uint32_t addr, std::uint32_t* data) const {
  if ((addr & 3U) != 0U) {
    return SramStatus::Misaligned;
  }
  if (!contains(addr, 4U)) {
    return SramStatus::OutOfBounds;
  }
  *data = static_cast<std::uint32_t>(data_[addr]) |
          (static_cast<std::uint32_t>(data_[addr + 1U]) << 8U) |
          (static_cast<std::uint32_t>(data_[addr + 2U]) << 16U) |
          (static_cast<std::uint32_t>(data_[addr + 3U]) << 24U);
  return SramStatus::Ok;
}

SramStatus DeviceSram::writeByte(std::uint32_t addr, std::uint8_t data) {
  if (!contains(addr, 1U)) {
    return SramStatus::OutOfBounds;
  }
  data_[addr] = data;
  return SramStatus::Ok;
}

SramStatus DeviceSram::writeWord(std::uint32_t addr, std::uint32_t data) {
  if ((addr & 3U) != 0U) {
    return SramStatus::Misaligned;
  }
  if (!contains(addr, 4U)) {
    return SramStatus::OutOfBounds;
  }
  data_[addr] = static_cast<std::uint8_t>(data & 0xFFU);
  data_[addr + 1U] = static_cast<std::uint8_t>((data >> 8U) & 0xFFU);
  data_[addr + 2U] = static_cast<std::uint8_t>((data >> 16U) & 0xFFU);
  data_[addr + 3U] = static_cast<std::uint8_t>((data >> 24U) & 0xFFU);
  return SramStatus::Ok;
}

void DeviceSram::reset() {
  std::fill(data_.begin(), data_.end(), 0);
}

} // namespace loongrisc
