#include "functional/host_memory.h"

#include <stdexcept>

namespace loongrisc {

HostMemory::HostMemory(std::size_t bytes) {
  if (bytes < kMinBytes || bytes > kMaxBytes) {
    throw std::invalid_argument(
        "Host DRAM size is outside the supported range");
  }
  data_.assign(bytes, 0);
}

bool HostMemory::contains(std::uint32_t addr, std::uint32_t width) const {
  // if not, addr = 0xFFFFFFFC、width = 8 then 32 add to 4, 4 <= size(64) is
  // true
  return static_cast<std::uint64_t>(addr) + width <= data_.size();
}

bool HostMemory::load(std::uint32_t addr, std::uint32_t width,
                      std::uint32_t* value) const {
  if (!contains(addr, width)) {
    return false;
  }
  std::uint32_t result = 0;
  for (std::uint32_t i = 0; i < width; ++i) {
    result |= static_cast<std::uint32_t>(data_[addr + i]) << (8U * i);
  }
  *value = result;
  return true;
}

bool HostMemory::store(std::uint32_t addr, std::uint32_t width,
                       std::uint32_t value) {
  if (!contains(addr, width)) {
    return false;
  }
  for (std::uint32_t i = 0; i < width; ++i) {
    data_[addr + i] = static_cast<std::uint8_t>((value >> (8U * i)) & 0xFFU);
  }
  return true;
}

} // namespace loongrisc
