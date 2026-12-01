#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace loongrisc {

enum class SramStatus : std::uint8_t { Ok, Misaligned, OutOfBounds };

// Device SRAM is not a SystemBus slave. Core Load/Store cannot reach it.
class DeviceSram {
public:
  static constexpr std::size_t kDefaultBytes = 64U * 1024U;
  static constexpr std::size_t kMinBytes = 4U * 1024U;
  static constexpr std::size_t kMaxBytes = 256U * 1024U;

  explicit DeviceSram(std::size_t bytes = kDefaultBytes);

  SramStatus readByte(std::uint32_t addr, std::uint8_t* data) const;
  SramStatus readWord(std::uint32_t addr, std::uint32_t* data) const;
  SramStatus writeByte(std::uint32_t addr, std::uint8_t data);
  SramStatus writeWord(std::uint32_t addr, std::uint32_t data);
  void reset();
  std::size_t size() const {
    return data_.size();
  }

private:
  bool contains(std::uint32_t addr, std::uint32_t width) const;
  std::vector<std::uint8_t> data_;
};

} // namespace loongrisc
