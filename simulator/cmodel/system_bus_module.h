#pragma once

#include <systemc.h>
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>

#include "cmodel/runtime_state.h"

namespace loongrisc {

// SystemC 的 SystemBus 模型：Host initiator 连接后分派到 DRAM 或 MMIO，
// 并处理 DMA 占用 DRAM 时的 Host 仲裁等待。
class SystemBusModule : public sc_core::sc_module {
public:
  tlm_utils::simple_target_socket<SystemBusModule> hostSocket;
  tlm_utils::simple_initiator_socket<SystemBusModule> dramSocket;
  tlm_utils::simple_initiator_socket<SystemBusModule> mmioSocket;

  SystemBusModule(sc_core::sc_module_name name, CmodelContext* context);

  void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay);

private:
  CmodelContext* context_;
};

} // namespace loongrisc
