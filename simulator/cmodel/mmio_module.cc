#include "cmodel/mmio_module.h"

#include "cmodel/tlm_util.h"

namespace loongrisc {

MmioModule::MmioModule(sc_core::sc_module_name name, CmodelContext* context)
    : sc_core::sc_module(name), context_(context) {
  socket.register_b_transport(this, &MmioModule::b_transport);
}

void MmioModule::b_transport(tlm::tlm_generic_payload& trans,
                             sc_core::sc_time& delay) {
  BusExtension* ext = trans.get_extension<BusExtension>();
  if (ext == nullptr || context_ == nullptr || context_->device == nullptr) {
    setReadResponse(trans, BusStatus::Unmapped);
    if (ext != nullptr) {
      ext->status = BusStatus::Unmapped;
    }
    return;
  }
  const std::uint32_t addr = static_cast<std::uint32_t>(trans.get_address());
  const std::uint32_t length = trans.get_data_length();
  const bool write = trans.is_write();
  const MmioResponse response =
      context_->device->access(addr, length, write, readPayload(trans));
  BusStatus status = BusStatus::Ok;
  if (response.status == MmioStatus::Unmapped) {
    status = BusStatus::Unmapped;
  } else if (response.status == MmioStatus::SlaveError) {
    status = BusStatus::SlaveError;
  } else if (!write) {
    writePayload(trans, response.data);
  }
  ext->status = status;
  setReadResponse(trans, status);
  delay += cyclesToTime(context_->config.mmioLatency);
}

} // namespace loongrisc
