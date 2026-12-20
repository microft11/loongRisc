#pragma once

#include <systemc.h>
#include <tlm_utils/simple_initiator_socket.h>

#include "cmodel/runtime_state.h"

namespace loongrisc {

// SystemC 的 Host Core 模型：SC_THREAD 驱动的 Fetch → Execute → Memory
// 流水阶段，通过 TLM-2.0 initiator 发出取指和 Load/Store。
class HostCoreModule : public sc_core::sc_module {
public:
  tlm_utils::simple_initiator_socket<HostCoreModule> busSocket;
  sc_core::sc_event startEvent;

  HostCoreModule(sc_core::sc_module_name name, CmodelContext* context);

  void notifyStart();

private:
  BusStatus transfer(std::uint64_t epoch, bool isFetch, bool write,
                     std::uint32_t addr, std::uint32_t* data,
                     std::uint32_t length);
  static FaultCause fetchFault(BusStatus status);
  static std::uint32_t elapsedCycles(const sc_core::sc_time& start);
  bool checkEpoch(std::uint64_t epoch) const;
  void hostThread();
  void runProgram(std::uint64_t epoch);

  CmodelContext* context_;
};

} // namespace loongrisc
