#pragma once

#include <systemc.h>
#include <tlm_utils/simple_target_socket.h>

#include "cmodel/runtime_state.h"

namespace loongrisc {

// SystemC 的 Host DRAM 模型：TLM-2.0 target，按读写延迟累加 sc_time。
class DramModule : public sc_core::sc_module {
public:
  tlm_utils::simple_target_socket<DramModule> socket;

  DramModule(sc_core::sc_module_name name, CmodelContext* context);

  void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay);

private:
  CmodelContext* context_;
};

} // namespace loongrisc
