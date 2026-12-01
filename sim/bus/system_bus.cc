#include "bus/system_bus.h"

#include "device/accelerator.h"

namespace loongrisc {

SystemBus::SystemBus(HostMemory& dram) : dram_(dram) {}

void SystemBus::attach(AcceleratorDevice& device) {
  device_ = &device;
}

bool SystemBus::aligned(const BusRequest& request) const {
  const auto width = static_cast<std::uint32_t>(request.size);
  return width == 1U || (request.addr & (width - 1U)) == 0U;
}

bool SystemBus::allowed(const BusRequest& request) const {
  const auto width = static_cast<std::uint32_t>(request.size);
  if (request.masterId == kCoreInstruction) {
    return !request.write && width == 4U;
  }
  if (request.masterId == kCoreData) {
    return width == 1U || width == 2U || width == 4U;
  }
  return request.masterId == kDma && width == 4U;
}

bool SystemBus::dramAddress(std::uint32_t addr) const {
  return addr < dram_.size();
}

BusResponse SystemBus::access(const BusRequest& request) {
  BusResponse response;
  if (!aligned(request)) {
    response.status = BusStatus::Misaligned;
    return response;
  }
  if (!allowed(request)) {
    response.status = BusStatus::Prohibited;
    return response;
  }
  if (request.masterId == kDma && request.addr >= kMmioBase) {
    response.status = BusStatus::Prohibited;
    return response;
  }
  if (request.addr >= kMmioBase) {
    if (device_ == nullptr) {
      response.status = BusStatus::Unmapped;
      return response;
    }
    const MmioResponse mmio =
        device_->access(request.addr, static_cast<std::uint32_t>(request.size),
                        request.write, request.data);
    if (mmio.status == MmioStatus::SlaveError) {
      response.status = BusStatus::SlaveError;
    } else if (mmio.status == MmioStatus::Unmapped) {
      response.status = BusStatus::Unmapped;
    } else {
      response.status = BusStatus::Ok;
      response.data = mmio.data;
    }
    return response;
  }
  if (!dramAddress(request.addr)) {
    response.status = BusStatus::Unmapped;
    return response;
  }
  const auto width = static_cast<std::uint32_t>(request.size);
  const bool ok = request.write
                      ? dram_.store(request.addr, width, request.data)
                      : dram_.load(request.addr, width, &response.data);
  response.status = ok ? BusStatus::Ok : BusStatus::Unmapped;
  return response;
}

} // namespace loongrisc
