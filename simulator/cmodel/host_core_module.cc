#include "cmodel/host_core_module.h"

#include "cmodel/tlm_util.h"
#include "functional/host_ops.h"

namespace loongrisc {
namespace {
constexpr std::uint32_t kWordBytes = 4;
} // namespace

HostCoreModule::HostCoreModule(sc_core::sc_module_name name,
                               CmodelContext* context)
    : sc_core::sc_module(name), busSocket("bus_socket"), context_(context) {
  SC_THREAD(hostThread);
}

void HostCoreModule::notifyStart() {
  if (sc_core::sc_get_status() != sc_core::SC_ELABORATION) {
    startEvent.notify(sc_core::SC_ZERO_TIME);
  }
}

BusStatus HostCoreModule::transfer(std::uint64_t epoch, bool isFetch,
                                   bool write, std::uint32_t addr,
                                   std::uint32_t* data, std::uint32_t length) {
  auto* host = context_->host.get();
  if (host == nullptr || context_->bus == nullptr || context_->epoch != epoch) {
    return BusStatus::Prohibited;
  }
  tlm::tlm_generic_payload trans;
  BusExtension ext;
  ext.isFetch = isFetch;
  ext.status = BusStatus::Unmapped;
  trans.set_extension(&ext);
  trans.set_command(write ? tlm::TLM_WRITE_COMMAND : tlm::TLM_READ_COMMAND);
  trans.set_address(static_cast<sc_dt::uint64>(addr));
  trans.set_data_ptr(reinterpret_cast<unsigned char*>(data));
  trans.set_data_length(length);
  trans.set_streaming_width(length);
  trans.set_byte_enable_ptr(nullptr);
  trans.set_dmi_allowed(false);
  trans.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
  sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
  busSocket->b_transport(trans, delay);
  if (delay > sc_core::SC_ZERO_TIME) {
    sc_core::wait(delay);
  }
  const BusStatus status = ext.status;
  trans.clear_extension<BusExtension>();
  return status;
}

FaultCause HostCoreModule::fetchFault(BusStatus status) {
  if (status == BusStatus::Misaligned) {
    return FaultCause::InstructionMisaligned;
  }
  if (status == BusStatus::SlaveError || status == BusStatus::Prohibited) {
    return FaultCause::BusFault;
  }
  return FaultCause::InstructionAccessFault;
}

std::uint32_t HostCoreModule::elapsedCycles(const sc_core::sc_time& start) {
  const sc_core::sc_time elapsed = sc_core::sc_time_stamp() - start;
  return static_cast<std::uint32_t>(elapsed / cyclePeriod());
}

bool HostCoreModule::checkEpoch(std::uint64_t epoch) const {
  return context_->sessionActive && context_->epoch == epoch;
}

void HostCoreModule::hostThread() {
  while (true) {
    while (!context_->hostRunPending) {
      sc_core::wait(startEvent);
    }
    context_->hostRunPending = false;
    const std::uint64_t epoch = context_->epoch;
    runProgram(epoch);
  }
}

void HostCoreModule::runProgram(std::uint64_t epoch) {
  while (checkEpoch(epoch) && context_->host != nullptr &&
         !context_->hostStopped) {
    HostCore& host = *context_->host;
    if (host.status != CoreStatus::Running) {
      context_->hostStopped = true;
      break;
    }
    if ((host.pc & 3U) != 0U) {
      host.fault(FaultCause::InstructionMisaligned, host.pc, host.pc);
      context_->hostStopped = true;
      break;
    }
    const sc_core::sc_time fetchStart = sc_core::sc_time_stamp();
    std::uint32_t raw = 0;
    const BusStatus fetchStatus =
        transfer(epoch, true, false, host.pc, &raw, kWordBytes);
    if (!checkEpoch(epoch)) {
      return;
    }
    context_->stats.hostFetchCycles += elapsedCycles(fetchStart);
    if (fetchStatus != BusStatus::Ok) {
      host.fault(fetchFault(fetchStatus), host.pc, host.pc);
      context_->hostStopped = true;
      break;
    }

    const std::uint32_t execCycles = context_->config.executeCycles == 0U
                                         ? 1U
                                         : context_->config.executeCycles;
    sc_core::wait(cyclesToTime(execCycles));
    if (!checkEpoch(epoch)) {
      return;
    }
    context_->stats.hostExecuteCycles += execCycles;

    const HostExecResult exec =
        beginHostInstruction(host, decode(raw), context_->trace);
    if (exec.kind == HostExecResult::Kind::Retired) {
      context_->stats.instructionsRetired++;
      continue;
    }
    if (exec.kind == HostExecResult::Kind::Halted) {
      context_->stats.instructionsRetired++;
      context_->hostStopped = true;
      break;
    }
    if (exec.kind == HostExecResult::Kind::Faulted) {
      context_->hostStopped = true;
      break;
    }

    const HostMemRequest& memory = exec.memory;
    const bool write = memory.kind == HostMemKind::Store;
    std::uint32_t data = write ? memory.storeValue : 0U;
    const std::uint32_t length = static_cast<std::uint32_t>(memory.size);
    const bool isMmio = memory.addr >= SystemBus::kMmioBase;
    const sc_core::sc_time memStart = sc_core::sc_time_stamp();
    const BusStatus memStatus =
        transfer(epoch, false, write, memory.addr, &data, length);
    if (!checkEpoch(epoch)) {
      return;
    }
    const std::uint32_t memCycles = elapsedCycles(memStart);
    if (isMmio) {
      context_->stats.hostMmioCycles += memCycles;
    } else {
      context_->stats.hostMemoryCycles += memCycles;
    }
    const BusResponse response{memStatus, data};
    commitHostMemory(host, exec, response);
    if (memStatus != BusStatus::Ok) {
      context_->hostStopped = true;
      break;
    }
    context_->stats.instructionsRetired++;
  }
  if (context_->hostStopped && context_->epoch == epoch) {
    sc_core::sc_pause();
  }
}

} // namespace loongrisc
