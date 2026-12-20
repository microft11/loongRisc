#include "cmodel/dram_module.h"

#include "cmodel/tlm_util.h"

namespace loongrisc {

DramModule::DramModule(sc_core::sc_module_name name, CmodelContext* context)
    : sc_core::sc_module(name), context_(context) {
  socket.register_b_transport(this, &DramModule::b_transport);
}

void DramModule::b_transport(tlm::tlm_generic_payload& trans,
                             sc_core::sc_time& delay) {
  BusExtension* ext = trans.get_extension<BusExtension>();
  if (ext == nullptr || context_ == nullptr || context_->dram == nullptr) {
    setReadResponse(trans, BusStatus::Unmapped);
    if (ext != nullptr) {
      ext->status = BusStatus::Unmapped;
    }
    return;
  }
  const std::uint32_t addr = static_cast<std::uint32_t>(trans.get_address());
  const std::uint32_t length = trans.get_data_length();
  if (length != 1U && length != 2U && length != 4U) {
    ext->status = BusStatus::Prohibited;
    setReadResponse(trans, BusStatus::Prohibited);
    return;
  }
  if ((addr % length) != 0U) {
    ext->status = BusStatus::Misaligned;
    setReadResponse(trans, BusStatus::Misaligned);
    return;
  }
  if (static_cast<std::uint64_t>(addr) + length > context_->dram->size()) {
    ext->status = BusStatus::Unmapped;
    setReadResponse(trans, BusStatus::Unmapped);
    return;
  }
  const bool write = trans.is_write();
  if (write) {
    context_->dram->store(addr, length, readPayload(trans));
  } else {
    std::uint32_t value = 0;
    context_->dram->load(addr, length, &value);
    writePayload(trans, value);
  }
  delay += cyclesToTime(write ? context_->config.dramWriteLatency
                              : context_->config.dramReadLatency);
  ext->status = BusStatus::Ok;
  setReadResponse(trans, BusStatus::Ok);
}

} // namespace loongrisc
