#pragma once

#include <cstdint>

#include "functional/device_types.h"
#include "functional/host_memory.h"

namespace loongrisc {

enum class BusSize : std::uint8_t { Byte = 1, Half = 2, Word = 4 };

enum class BusStatus : std::uint8_t {
  Ok,
  Misaligned,
  Unmapped,
  Prohibited,
  SlaveError
};

struct BusRequest {
  std::uint8_t masterId = 0;
  std::uint32_t addr = 0;
  BusSize size = BusSize::Word;
  bool write = false;
  std::uint32_t data = 0;
};

struct BusResponse {
  BusStatus status = BusStatus::Unmapped;
  std::uint32_t data = 0;
};

class SystemBus {
public:
  static constexpr std::uint8_t kCoreInstruction = 0;
  static constexpr std::uint8_t kCoreData = 1;
  static constexpr std::uint8_t kDma = 2;
  static constexpr std::uint32_t kMmioBase = 0xFFFF0000U;

  explicit SystemBus(HostMemory& dram);

  void attach(MmioTarget& device);
  BusResponse access(const BusRequest& request);

private:
  bool aligned(const BusRequest& request) const;
  bool allowed(const BusRequest& request) const;
  bool dramAddress(std::uint32_t addr) const;
  HostMemory& dram_;
  MmioTarget* device_ = nullptr;
};

} // namespace loongrisc
