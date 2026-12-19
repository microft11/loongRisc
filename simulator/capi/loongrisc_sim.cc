#include "capi/loongrisc_sim.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "engine/executor.h"

struct lrSim {
  loongrisc::Simulator* impl = nullptr;
};

namespace {
constexpr std::uint32_t kDefaultDramBytes = 16U * 1024U * 1024U;
constexpr std::uint32_t kDmaBase = 0xFFFF1000U;
constexpr std::uint32_t kGlobalReset = 0xFFFF0014U;
constexpr std::uint32_t kDmaControl = 0xFFFF10F0U;
constexpr std::uint32_t kDmaStatus = 0xFFFF10F4U;

lrSimResult fromBus(loongrisc::BusStatus status) {
  switch (status) {
  case loongrisc::BusStatus::Ok:
    return LR_SIM_OK;
  case loongrisc::BusStatus::Misaligned:
    return LR_SIM_ERROR_MISALIGNED;
  case loongrisc::BusStatus::Unmapped:
    return LR_SIM_ERROR_OUT_OF_RANGE;
  case loongrisc::BusStatus::Prohibited:
  case loongrisc::BusStatus::SlaveError:
    return LR_SIM_ERROR_BUS;
  }
  return LR_SIM_ERROR_BUS;
}

lrSimCoreStatus coreStatus(loongrisc::CoreStatus status) {
  switch (status) {
  case loongrisc::CoreStatus::Running:
    return LR_SIM_CORE_RUNNING;
  case loongrisc::CoreStatus::Halted:
    return LR_SIM_CORE_HALTED;
  case loongrisc::CoreStatus::Fault:
    return LR_SIM_CORE_FAULT;
  }
  return LR_SIM_CORE_FAULT;
}

lrSimFaultCause faultCause(loongrisc::FaultCause cause) {
  switch (cause) {
  case loongrisc::FaultCause::None:
    return LR_SIM_FAULT_NONE;
  case loongrisc::FaultCause::IllegalInstruction:
    return LR_SIM_FAULT_ILLEGAL_INSTRUCTION;
  case loongrisc::FaultCause::InstructionMisaligned:
    return LR_SIM_FAULT_INSTRUCTION_MISALIGNED;
  case loongrisc::FaultCause::InstructionAccessFault:
    return LR_SIM_FAULT_INSTRUCTION_ACCESS;
  case loongrisc::FaultCause::LoadMisaligned:
    return LR_SIM_FAULT_LOAD_MISALIGNED;
  case loongrisc::FaultCause::LoadAccessFault:
    return LR_SIM_FAULT_LOAD_ACCESS;
  case loongrisc::FaultCause::StoreMisaligned:
    return LR_SIM_FAULT_STORE_MISALIGNED;
  case loongrisc::FaultCause::StoreAccessFault:
    return LR_SIM_FAULT_STORE_ACCESS;
  case loongrisc::FaultCause::EnvCall:
    return LR_SIM_FAULT_ECALL;
  case loongrisc::FaultCause::Breakpoint:
    return LR_SIM_FAULT_BREAKPOINT;
  case loongrisc::FaultCause::BusFault:
    return LR_SIM_FAULT_BUS;
  }
  return LR_SIM_FAULT_BUS;
}

lrSimResult busAccess(lrSim* sim, std::uint32_t addr, std::uint32_t width,
                      bool write, std::uint32_t data, std::uint32_t* value) {
  if (sim == nullptr || sim->impl == nullptr ||
      (width != 1U && width != 2U && width != 4U)) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const loongrisc::BusSize size = width == 4U   ? loongrisc::BusSize::Word
                                  : width == 2U ? loongrisc::BusSize::Half
                                                : loongrisc::BusSize::Byte;
  const loongrisc::BusResponse response =
      sim->impl->bus().access(loongrisc::BusRequest{
          loongrisc::SystemBus::kCoreData, addr, size, write, data});
  if (response.status == loongrisc::BusStatus::Ok && !write &&
      value != nullptr) {
    *value = response.data;
  }
  return fromBus(response.status);
}

std::uint32_t readMmio(lrSim* sim, std::uint32_t addr) {
  std::uint32_t value = 0;
  busAccess(sim, addr, 4U, false, 0, &value);
  return value;
}

lrSimResult writeMmio(lrSim* sim, std::uint32_t addr, std::uint32_t value) {
  return busAccess(sim, addr, 4U, true, value, nullptr);
}

lrSimResult dmaTransfer(lrSim* sim, std::uint32_t dram, std::uint32_t sram,
                        std::uint32_t bytes, std::uint32_t direction,
                        std::uint32_t fill) {
  if (sim == nullptr || sim->impl == nullptr || bytes == 0U ||
      (bytes & 3U) != 0U || (sram & 3U) != 0U ||
      (direction != 2U && (dram & 3U) != 0U) || direction > 2U) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  if (readMmio(sim, kDmaStatus) ==
      static_cast<std::uint32_t>(loongrisc::EngineState::Busy)) {
    return LR_SIM_ERROR_BUSY;
  }
  lrSimResult result = writeMmio(sim, kDmaBase + 0x00U, dram);
  if (result != LR_SIM_OK) {
    return result;
  }
  result = writeMmio(sim, kDmaBase + 0x04U, sram);
  if (result != LR_SIM_OK) {
    return result;
  }
  result = writeMmio(sim, kDmaBase + 0x08U, bytes);
  if (result != LR_SIM_OK) {
    return result;
  }
  result = writeMmio(sim, kDmaBase + 0x0CU, direction);
  if (result != LR_SIM_OK) {
    return result;
  }
  result = writeMmio(sim, kDmaBase + 0x10U, fill);
  if (result != LR_SIM_OK) {
    return result;
  }
  result = writeMmio(sim, kDmaControl, 1U);
  if (result != LR_SIM_OK) {
    return result;
  }
  std::uint32_t status = readMmio(sim, kDmaStatus);
  if (status == static_cast<std::uint32_t>(loongrisc::EngineState::Error)) {
    return LR_SIM_ERROR_DEVICE;
  }
  std::uint64_t maxCycles = bytes / 4U + 1U;
  if (sim->impl->timing().enabled) {
    const loongrisc::TimingConfig& timing = sim->impl->timing();
    const std::uint64_t beatPeriod =
        static_cast<std::uint64_t>(std::max(1U, timing.dmaWordCycles)) +
        (direction == 2U ? 0U : timing.dramLatencyCycles);
    const std::uint64_t required =
        static_cast<std::uint64_t>(bytes / 4U) * beatPeriod +
        timing.engineStartCycles + 8U;
    maxCycles = std::min<std::uint64_t>(
        required, std::numeric_limits<std::uint32_t>::max());
  }
  for (std::uint64_t tick = 0;
       tick < maxCycles &&
       status == static_cast<std::uint32_t>(loongrisc::EngineState::Busy);
       ++tick) {
    sim->impl->advanceCycles(1U);
    status = readMmio(sim, kDmaStatus);
  }
  if (status == static_cast<std::uint32_t>(loongrisc::EngineState::Error)) {
    return LR_SIM_ERROR_DEVICE;
  }
  if (status != static_cast<std::uint32_t>(loongrisc::EngineState::Done)) {
    return LR_SIM_ERROR_TIMEOUT;
  }
  writeMmio(sim, kDmaControl, 2U);
  return LR_SIM_OK;
}

std::vector<std::uint8_t> readFile(const std::string& path, bool* ok) {
  *ok = false;
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  input.seekg(0, std::ios::end);
  const auto length = input.tellg();
  if (length < 0) {
    return {};
  }
  input.seekg(0, std::ios::beg);
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
  if (!bytes.empty()) {
    input.read(reinterpret_cast<char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!input) {
      return {};
    }
  }
  *ok = true;
  return bytes;
}

lrSimResult checkRange(std::uint32_t addr, std::uint32_t bytes,
                       std::size_t limit, bool requireWordAlign) {
  if (requireWordAlign && (addr & 3U) != 0U) {
    return LR_SIM_ERROR_MISALIGNED;
  }
  if (static_cast<std::uint64_t>(addr) + bytes > limit ||
      static_cast<std::uint64_t>(addr) + bytes > 0xFFFF0000ULL) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  return LR_SIM_OK;
}
void timingToC(const loongrisc::TimingConfig& timing, lrSimTimingConfig* out) {
  out->enabled = timing.enabled ? 1U : 0U;
  out->host_issue_cycles = timing.hostIssueCycles;
  out->host_fetch_cycles = timing.hostFetchCycles;
  out->host_load_store_cycles = timing.hostLoadStoreCycles;
  out->dram_latency_cycles = timing.dramLatencyCycles;
  out->mmio_latency_cycles = timing.mmioLatencyCycles;
  out->bus_contention_cycles = timing.busContentionCycles;
  out->dma_word_cycles = timing.dmaWordCycles;
  out->scalar_instruction_cycles = timing.scalarInstructionCycles;
  out->matrix_mac_cycles = timing.matrixMacCycles;
  out->vector_element_cycles = timing.vectorElementCycles;
  out->engine_start_cycles = timing.engineStartCycles;
}

loongrisc::TimingConfig timingFromC(const lrSimTimingConfig& in) {
  loongrisc::TimingConfig timing;
  timing.enabled = in.enabled != 0U;
  timing.hostIssueCycles = in.host_issue_cycles;
  timing.hostFetchCycles = in.host_fetch_cycles;
  timing.hostLoadStoreCycles = in.host_load_store_cycles;
  timing.dramLatencyCycles = in.dram_latency_cycles;
  timing.mmioLatencyCycles = in.mmio_latency_cycles;
  timing.busContentionCycles = in.bus_contention_cycles;
  timing.dmaWordCycles = in.dma_word_cycles;
  timing.scalarInstructionCycles = in.scalar_instruction_cycles;
  timing.matrixMacCycles = in.matrix_mac_cycles;
  timing.vectorElementCycles = in.vector_element_cycles;
  timing.engineStartCycles = in.engine_start_cycles;
  return timing;
}

void statsToC(const loongrisc::TimingStats& stats, lrSimTimingStats* out) {
  out->cycles = stats.cycles;
  out->host_instructions = stats.hostInstructions;
  out->host_instruction_cycles = stats.hostInstructionCycles;
  out->host_fetch_cycles = stats.hostFetchCycles;
  out->host_memory_cycles = stats.hostMemoryCycles;
  out->host_mmio_cycles = stats.hostMmioCycles;
  out->host_bus_contention_cycles = stats.hostBusContentionCycles;
  out->dma_busy_cycles = stats.dmaBusyCycles;
  out->matrix_busy_cycles = stats.matrixBusyCycles;
  out->vector_busy_cycles = stats.vectorBusyCycles;
  out->scalar_busy_cycles = stats.scalarBusyCycles;
}
} // namespace

extern "C" {
lrSim* lrSimCreate(const lrSimConfig* config) {
  const std::size_t dram = config != nullptr && config->dram_bytes != 0U
                               ? config->dram_bytes
                               : kDefaultDramBytes;
  const std::size_t sram = config != nullptr && config->sram_bytes != 0U
                               ? config->sram_bytes
                               : loongrisc::DeviceSram::kDefaultBytes;
  lrSim* handle = nullptr;
  try {
    handle = new lrSim();
    handle->impl = new loongrisc::Simulator(dram, sram);
  } catch (...) {
    if (handle != nullptr) {
      delete handle->impl;
      delete handle;
    }
    return nullptr;
  }
  return handle;
}

void lrSimDestroy(lrSim* sim) {
  if (sim == nullptr) {
    return;
  }
  delete sim->impl;
  delete sim;
}

lrSimResult lrSimLoadImage(lrSim* sim, const void* image, std::uint32_t bytes,
                           const lrSimImageOptions* options) {
  if (sim == nullptr || sim->impl == nullptr ||
      (image == nullptr && bytes != 0U) || bytes == 0U) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const auto* begin = static_cast<const std::uint8_t*>(image);
  const std::vector<std::uint8_t> file(begin, begin + bytes);
  loongrisc::ImageLoadOptions load;
  if (options != nullptr) {
    load.rawBase = options->raw_base;
    load.baseSet = (options->flags & LR_SIM_IMAGE_RAW_BASE) != 0U;
    load.entry = options->entry;
    load.entrySet = (options->flags & LR_SIM_IMAGE_ENTRY) != 0U;
  }
  try {
    const loongrisc::ProgramImage program =
        loongrisc::decodeProgramImage(file, load);
    if (!sim->impl->loadImage(program)) {
      return LR_SIM_ERROR_IMAGE;
    }
  } catch (const std::exception&) {
    return LR_SIM_ERROR_IMAGE;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimLoadImageFile(lrSim* sim, const char* path,
                               const lrSimImageOptions* options) {
  if (sim == nullptr || sim->impl == nullptr || path == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  bool ok = false;
  const std::vector<std::uint8_t> bytes = readFile(path, &ok);
  if (!ok) {
    return LR_SIM_ERROR_IO;
  }
  if (bytes.empty()) {
    return LR_SIM_ERROR_IMAGE;
  }
  lrSimImageOptions local{};
  if (options != nullptr) {
    local = *options;
  }
  return lrSimLoadImage(sim, bytes.data(),
                        static_cast<std::uint32_t>(bytes.size()), &local);
}

lrSimResult lrSimLoadWords(lrSim* sim, const std::uint32_t* words,
                           std::uint32_t count, std::uint32_t base) {
  if (sim == nullptr || sim->impl == nullptr || words == nullptr ||
      count == 0U) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const std::uint64_t bytes = static_cast<std::uint64_t>(count) * 4U;
  if (bytes > 0xFFFF0000ULL) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  const lrSimResult range = checkRange(base, static_cast<std::uint32_t>(bytes),
                                       sim->impl->dram().size(), true);
  if (range != LR_SIM_OK) {
    return range;
  }
  std::vector<std::uint32_t> program(words, words + count);
  sim->impl->loadProgramWords(program, base);
  if (sim->impl->state().status == loongrisc::CoreStatus::Fault) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimRun(lrSim* sim, std::uint32_t max_steps, int trace) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const loongrisc::HostCore& state = sim->impl->state();
  for (std::uint32_t step = 0;
       step < max_steps && state.status == loongrisc::CoreStatus::Running;
       ++step) {
    if (!sim->impl->step(trace != 0)) {
      break;
    }
  }
  if (state.status == loongrisc::CoreStatus::Halted) {
    return LR_SIM_OK;
  }
  if (state.status == loongrisc::CoreStatus::Fault) {
    return LR_SIM_ERROR_CORE_FAULT;
  }
  return LR_SIM_ERROR_TIMEOUT;
}

lrSimResult lrSimStep(lrSim* sim, int trace) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  if (sim->impl->state().status != loongrisc::CoreStatus::Running) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  sim->impl->step(trace != 0);
  return sim->impl->state().status == loongrisc::CoreStatus::Fault
             ? LR_SIM_ERROR_CORE_FAULT
             : LR_SIM_OK;
}

lrSimResult lrSimDefaultTimingConfig(lrSimTimingConfig* config) {
  if (config == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  timingToC(loongrisc::TimingConfig{}, config);
  return LR_SIM_OK;
}

lrSimResult lrSimSetTiming(lrSim* sim, const lrSimTimingConfig* config) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  if (config == nullptr) {
    loongrisc::TimingConfig disabled;
    sim->impl->setTiming(disabled);
    return LR_SIM_OK;
  }
  sim->impl->setTiming(timingFromC(*config));
  return LR_SIM_OK;
}

lrSimResult lrSimGetTiming(const lrSim* sim, lrSimTimingConfig* config) {
  if (sim == nullptr || sim->impl == nullptr || config == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  timingToC(sim->impl->timing(), config);
  return LR_SIM_OK;
}

lrSimResult lrSimGetTimingStats(const lrSim* sim, lrSimTimingStats* stats) {
  if (sim == nullptr || sim->impl == nullptr || stats == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  statsToC(sim->impl->timingStats(), stats);
  return LR_SIM_OK;
}

lrSimResult lrSimResetTimingStats(lrSim* sim) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  sim->impl->resetTimingStats();
  return LR_SIM_OK;
}

lrSimResult lrSimAdvanceCycles(lrSim* sim, uint64_t cycles) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  sim->impl->advanceCycles(cycles);
  return LR_SIM_OK;
}

lrSimResult lrSimGetState(const lrSim* sim, lrSimState* state) {
  if (sim == nullptr || sim->impl == nullptr || state == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const loongrisc::HostCore& core = sim->impl->state();
  state->status = coreStatus(core.status);
  state->fault_cause = faultCause(core.faultCause);
  state->pc = core.pc;
  state->fault_pc = core.faultPc;
  state->fault_address = core.faultAddress;
  for (std::uint32_t index = 0; index < 32U; ++index) {
    state->registers[index] = core.readReg(static_cast<std::uint8_t>(index));
  }
  return LR_SIM_OK;
}

lrSimResult lrSimGetRegister(const lrSim* sim, std::uint32_t index,
                             std::uint32_t* value) {
  if (sim == nullptr || sim->impl == nullptr || value == nullptr ||
      index >= 32U) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  *value = sim->impl->state().readReg(static_cast<std::uint8_t>(index));
  return LR_SIM_OK;
}

lrSimResult lrSimSetRegister(lrSim* sim, std::uint32_t index,
                             std::uint32_t value) {
  if (sim == nullptr || sim->impl == nullptr || index >= 32U) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  sim->impl->state().writeReg(static_cast<std::uint8_t>(index), value);
  return LR_SIM_OK;
}

lrSimResult lrSimReadDram(lrSim* sim, std::uint32_t addr, void* data,
                          std::uint32_t bytes) {
  if (sim == nullptr || sim->impl == nullptr ||
      (data == nullptr && bytes != 0U)) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const lrSimResult range =
      checkRange(addr, bytes, sim->impl->dram().size(), false);
  if (range != LR_SIM_OK) {
    return range;
  }
  auto* out = static_cast<std::uint8_t*>(data);
  for (std::uint32_t index = 0; index < bytes; ++index) {
    std::uint32_t value = 0;
    sim->impl->dram().load(addr + index, 1U, &value);
    out[index] = static_cast<std::uint8_t>(value);
  }
  return LR_SIM_OK;
}

lrSimResult lrSimWriteDram(lrSim* sim, std::uint32_t addr, const void* data,
                           std::uint32_t bytes) {
  if (sim == nullptr || sim->impl == nullptr ||
      (data == nullptr && bytes != 0U)) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const lrSimResult range =
      checkRange(addr, bytes, sim->impl->dram().size(), false);
  if (range != LR_SIM_OK) {
    return range;
  }
  const auto* in = static_cast<const std::uint8_t*>(data);
  for (std::uint32_t index = 0; index < bytes; ++index) {
    sim->impl->dram().store(addr + index, 1U, in[index]);
  }
  return LR_SIM_OK;
}

lrSimResult lrSimReadDram32(lrSim* sim, std::uint32_t addr,
                            std::uint32_t* value) {
  if (sim == nullptr || sim->impl == nullptr || value == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const lrSimResult range =
      checkRange(addr, 4U, sim->impl->dram().size(), true);
  if (range != LR_SIM_OK) {
    return range;
  }
  if (!sim->impl->dram().load(addr, 4U, value)) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimWriteDram32(lrSim* sim, std::uint32_t addr,
                             std::uint32_t value) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const lrSimResult range =
      checkRange(addr, 4U, sim->impl->dram().size(), true);
  if (range != LR_SIM_OK) {
    return range;
  }
  if (!sim->impl->dram().store(addr, 4U, value)) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimBusRead(lrSim* sim, std::uint32_t addr, std::uint32_t width,
                         std::uint32_t* value) {
  if (value == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  return busAccess(sim, addr, width, false, 0, value);
}

lrSimResult lrSimBusWrite(lrSim* sim, std::uint32_t addr, std::uint32_t width,
                          std::uint32_t value) {
  return busAccess(sim, addr, width, true, value, nullptr);
}

lrSimResult lrSimMmioRead32(lrSim* sim, std::uint32_t addr,
                            std::uint32_t* value) {
  if (value == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  return busAccess(sim, addr, 4U, false, 0, value);
}

lrSimResult lrSimMmioWrite32(lrSim* sim, std::uint32_t addr,
                             std::uint32_t value) {
  return busAccess(sim, addr, 4U, true, value, nullptr);
}

lrSimResult lrSimReadSram(lrSim* sim, std::uint32_t addr, void* data,
                          std::uint32_t bytes) {
  if (sim == nullptr || sim->impl == nullptr ||
      (data == nullptr && bytes != 0U)) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const lrSimResult range =
      checkRange(addr, bytes, sim->impl->sram().size(), false);
  if (range != LR_SIM_OK) {
    return range;
  }
  auto* out = static_cast<std::uint8_t*>(data);
  for (std::uint32_t index = 0; index < bytes; ++index) {
    std::uint8_t value = 0;
    if (sim->impl->sram().readByte(addr + index, &value) !=
        loongrisc::SramStatus::Ok) {
      return LR_SIM_ERROR_OUT_OF_RANGE;
    }
    out[index] = value;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimWriteSram(lrSim* sim, std::uint32_t addr, const void* data,
                           std::uint32_t bytes) {
  if (sim == nullptr || sim->impl == nullptr ||
      (data == nullptr && bytes != 0U)) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  const lrSimResult range =
      checkRange(addr, bytes, sim->impl->sram().size(), false);
  if (range != LR_SIM_OK) {
    return range;
  }
  const auto* in = static_cast<const std::uint8_t*>(data);
  for (std::uint32_t index = 0; index < bytes; ++index) {
    if (sim->impl->sram().writeByte(addr + index, in[index]) !=
        loongrisc::SramStatus::Ok) {
      return LR_SIM_ERROR_OUT_OF_RANGE;
    }
  }
  return LR_SIM_OK;
}

lrSimResult lrSimReadSram32(lrSim* sim, std::uint32_t addr,
                            std::uint32_t* value) {
  if (sim == nullptr || sim->impl == nullptr || value == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  if ((addr & 3U) != 0U) {
    return LR_SIM_ERROR_MISALIGNED;
  }
  if (sim->impl->sram().readWord(addr, value) != loongrisc::SramStatus::Ok) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimWriteSram32(lrSim* sim, std::uint32_t addr,
                             std::uint32_t value) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  if ((addr & 3U) != 0U) {
    return LR_SIM_ERROR_MISALIGNED;
  }
  if (sim->impl->sram().writeWord(addr, value) != loongrisc::SramStatus::Ok) {
    return LR_SIM_ERROR_OUT_OF_RANGE;
  }
  return LR_SIM_OK;
}

lrSimResult lrSimTick(lrSim* sim, std::uint32_t ticks) {
  if (sim == nullptr || sim->impl == nullptr) {
    return LR_SIM_ERROR_INVALID_ARGUMENT;
  }
  sim->impl->advanceCycles(ticks);
  return LR_SIM_OK;
}

lrSimResult lrSimDeviceReset(lrSim* sim) {
  return busAccess(sim, kGlobalReset, 4U, true, 1U, nullptr);
}

lrSimResult lrSimDmaCopyToSram(lrSim* sim, std::uint32_t dram_addr,
                               std::uint32_t sram_addr, std::uint32_t bytes) {
  return dmaTransfer(sim, dram_addr, sram_addr, bytes, 0U, 0U);
}

lrSimResult lrSimDmaCopyFromSram(lrSim* sim, std::uint32_t sram_addr,
                                 std::uint32_t dram_addr, std::uint32_t bytes) {
  return dmaTransfer(sim, dram_addr, sram_addr, bytes, 1U, 0U);
}

lrSimResult lrSimDmaFillSram(lrSim* sim, std::uint32_t sram_addr,
                             std::uint32_t value, std::uint32_t bytes) {
  return dmaTransfer(sim, 0U, sram_addr, bytes, 2U, value);
}

std::uint32_t lrSimDramBytes(const lrSim* sim) {
  if (sim == nullptr || sim->impl == nullptr) {
    return 0U;
  }
  return static_cast<std::uint32_t>(sim->impl->dram().size());
}

std::uint32_t lrSimSramBytes(const lrSim* sim) {
  if (sim == nullptr || sim->impl == nullptr) {
    return 0U;
  }
  return static_cast<std::uint32_t>(sim->impl->sram().size());
}
} // extern "C"
