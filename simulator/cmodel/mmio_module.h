#pragma once

#include <systemc.h>
#include <tlm_utils/simple_target_socket.h>

#include "cmodel/runtime_state.h"

namespace loongrisc {

// SystemC 的 MMIO 目标模型：TLM-2.0 target，转发到 DeviceModule。
class MmioModule : public sc_core::sc_module {
public:
  tlm_utils::simple_target_socket<MmioModule> socket;

  MmioModule(sc_core::sc_module_name name, CmodelContext* context);

  void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay);

private:
  CmodelContext* context_;
};

} // namespace loongrisc
