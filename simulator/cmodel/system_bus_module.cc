#include "cmodel/system_bus_module.h"

#include "cmodel/tlm_util.h"

namespace loongrisc {
namespace {
constexpr std::uint32_t kMmioBase = SystemBus::kMmioBase;
constexpr std::uint32_t kWordBytes = 4;
} // namespace

SystemBusModule::SystemBusModule(sc_core::sc_module_name name,
                                 CmodelContext* context)
    : sc_core::sc_module(name), hostSocket("host_socket"),
      dramSocket("dram_socket"), mmioSocket("mmio_socket"), context_(context) {
  hostSocket.register_b_transport(this, &SystemBusModule::b_transport);
}

void SystemBusModule::b_transport(tlm::tlm_generic_payload& trans,
                                  sc_core::sc_time& delay) {
  BusExtension* ext = trans.get_extension<BusExtension>();
  if (ext == nullptr) {
    setReadResponse(trans, BusStatus::Unmapped);
    return;
  }
  const std::uint32_t addr = static_cast<std::uint32_t>(trans.get_address());
  const std::uint32_t length = trans.get_data_length();
  const bool isMmio = addr >= kMmioBase;
  if (length == 0U || length > kWordBytes) {
    ext->status = BusStatus::Prohibited;
    setReadResponse(trans, BusStatus::Prohibited);
    return;
  }
  if (!isMmio && (addr % length) != 0U) {
    ext->status = BusStatus::Misaligned;
    setReadResponse(trans, BusStatus::Misaligned);
    return;
  }
  if (isMmio && (length != kWordBytes || (addr & 3U) != 0U)) {
    ext->status = BusStatus::SlaveError;
    setReadResponse(trans, BusStatus::SlaveError);
    return;
  }
  // DMA 占用 DRAM 时，Host 的 DRAM 事务等待；MMIO 走独立目标，可并行。
  if (!isMmio) {
    while (context_->sessionActive && context_->device != nullptr &&
           context_->device->dmaDramActive()) {
      context_->stats.busContentionCycles++;
      context_->stats.hostStallCycles++;
      if (ext->isFetch) {
        context_->stats.fetchStallCycles++;
      } else {
        context_->stats.dataStallCycles++;
      }
      sc_core::wait(cyclePeriod());
    }
  }
  if (isMmio) {
    mmioSocket->b_transport(trans, delay);
  } else {
    dramSocket->b_transport(trans, delay);
  }
}

} // namespace loongrisc
