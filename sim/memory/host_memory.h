#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace loongrisc {

class HostMemory {
public:
  static constexpr std::size_t kMinBytes = 64U * 1024U;
  static constexpr std::size_t kMaxBytes = 0xFFFF0000U;

  explicit HostMemory(std::size_t bytes);

  bool load(std::uint32_t addr, std::uint32_t width,
            std::uint32_t* value) const;
  bool store(std::uint32_t addr, std::uint32_t width, std::uint32_t value);
  std::size_t size() const {
    return data_.size();
  }

private:
  bool contains(std::uint32_t addr, std::uint32_t width) const;
  std::vector<std::uint8_t> data_;
};

} // namespace loongrisc
