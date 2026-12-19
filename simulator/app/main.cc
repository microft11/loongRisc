#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "engine/executor.h"

namespace {
constexpr const char* kUsage =
    "用法: loongrisc_sim [选项] <image.bin|image.elf>\n"
    "\n"
    "把小端原始 bin 或 ELF32 载入 Host DRAM，从入口 PC 执行到 HALT 或 FAULT。\n"
    "\n"
    "  --base ADDR     原始 bin 的加载地址，默认 0。ELF 使用程序头中的地址\n"
    "  --entry ADDR    入口 PC。bin 默认等于 --base，ELF 默认等于 e_entry\n"
    "  --steps N       最多执行的 Host 指令数，默认 1000000\n"
    "  --dram SIZE     Host DRAM 大小，默认 16M。支持十进制、0x 和 K/M 后缀\n"
    "  --trace         打印 Host、Scalar、MMIO、descriptor 和 Engine trace\n"
    "  --timing        启用默认性能时序模型，结束后打印周期统计\n"
    "  --dump ADDR:N   结束后按字节打印一段 Host DRAM\n"
    "  --help          显示本说明\n";

struct Options {
  std::string path;
  loongrisc::ImageLoadOptions image;
  std::size_t steps = 1000000;
  std::size_t dramBytes = 16U * 1024U * 1024U;
  bool trace = false;
  bool timing = false;
  bool dump = false;
  std::uint32_t dumpAddr = 0;
  std::uint32_t dumpLen = 0;
};

std::uint64_t parseNumber(const std::string& text) {
  if (text.empty()) {
    throw std::invalid_argument("缺少数值");
  }
  std::string number = text;
  char suffix = 0;
  const char tail = number.back();
  if (tail == 'K' || tail == 'k' || tail == 'M' || tail == 'm') {
    suffix = tail;
    number.pop_back();
  }
  char* end = nullptr;
  const unsigned long long value = std::strtoull(number.c_str(), &end, 0);
  if (end == number.c_str() || *end != '\0') {
    throw std::invalid_argument("无法解析数值: " + text);
  }
  unsigned long long scaled = value;
  if (suffix == 'K' || suffix == 'k') {
    scaled <<= 10U;
  } else if (suffix == 'M' || suffix == 'm') {
    scaled <<= 20U;
  }
  return scaled;
}

std::uint32_t parseAddress(const std::string& text) {
  const std::uint64_t value = parseNumber(text);
  if (value > 0xFFFFFFFFULL) {
    throw std::invalid_argument("地址超出 32 位: " + text);
  }
  return static_cast<std::uint32_t>(value);
}

Options parseArgs(int argc, char** argv) {
  Options options;
  for (int index = 1; index < argc; ++index) {
    const std::string arg = argv[index];
    auto needValue = [&](const char* name) {
      if (index + 1 >= argc) {
        throw std::invalid_argument(std::string(name) + " 缺少参数");
      }
      return std::string(argv[++index]);
    };
    if (arg == "--help" || arg == "-h") {
      std::cout << kUsage;
      std::exit(0);
    }
    if (arg == "--trace") {
      options.trace = true;
      continue;
    }
    if (arg == "--timing") {
      options.timing = true;
      continue;
    }
    if (arg == "--base") {
      options.image.rawBase = parseAddress(needValue("--base"));
      options.image.baseSet = true;
      continue;
    }
    if (arg == "--entry") {
      options.image.entry = parseAddress(needValue("--entry"));
      options.image.entrySet = true;
      continue;
    }
    if (arg == "--steps") {
      options.steps =
          static_cast<std::size_t>(parseNumber(needValue("--steps")));
      continue;
    }
    if (arg == "--dram") {
      options.dramBytes =
          static_cast<std::size_t>(parseNumber(needValue("--dram")));
      continue;
    }
    if (arg == "--dump") {
      const std::string spec = needValue("--dump");
      const std::size_t colon = spec.find(':');
      if (colon == std::string::npos) {
        throw std::invalid_argument("--dump 需要 ADDR:N");
      }
      options.dumpAddr = parseAddress(spec.substr(0, colon));
      options.dumpLen = parseAddress(spec.substr(colon + 1U));
      options.dump = true;
      continue;
    }
    if (!arg.empty() && arg[0] == '-') {
      throw std::invalid_argument("未知选项: " + arg);
    }
    if (!options.path.empty()) {
      throw std::invalid_argument("只能指定一个镜像文件");
    }
    options.path = arg;
  }
  if (options.path.empty()) {
    throw std::invalid_argument("缺少镜像文件");
  }
  return options;
}

std::vector<std::uint8_t> readFile(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::invalid_argument("无法打开镜像: " + path);
  }
  input.seekg(0, std::ios::end);
  const auto length = input.tellg();
  if (length < 0) {
    throw std::invalid_argument("无法读取镜像: " + path);
  }
  input.seekg(0, std::ios::beg);
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
  if (!bytes.empty()) {
    input.read(reinterpret_cast<char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!input) {
      throw std::invalid_argument("无法读取镜像: " + path);
    }
  }
  return bytes;
}

const char* statusName(loongrisc::CoreStatus status) {
  switch (status) {
  case loongrisc::CoreStatus::Running:
    return "running";
  case loongrisc::CoreStatus::Halted:
    return "halted";
  case loongrisc::CoreStatus::Fault:
    return "fault";
  }
  return "unknown";
}

const char* faultName(loongrisc::FaultCause cause) {
  switch (cause) {
  case loongrisc::FaultCause::None:
    return "none";
  case loongrisc::FaultCause::IllegalInstruction:
    return "illegal-instruction";
  case loongrisc::FaultCause::InstructionMisaligned:
    return "instruction-misaligned";
  case loongrisc::FaultCause::InstructionAccessFault:
    return "instruction-access";
  case loongrisc::FaultCause::LoadMisaligned:
    return "load-misaligned";
  case loongrisc::FaultCause::LoadAccessFault:
    return "load-access";
  case loongrisc::FaultCause::StoreMisaligned:
    return "store-misaligned";
  case loongrisc::FaultCause::StoreAccessFault:
    return "store-access";
  case loongrisc::FaultCause::EnvCall:
    return "ecall";
  case loongrisc::FaultCause::Breakpoint:
    return "breakpoint";
  case loongrisc::FaultCause::BusFault:
    return "bus-fault";
  }
  return "unknown";
}

void printState(const loongrisc::Simulator& sim) {
  const loongrisc::HostCore& core = sim.state();
  std::cout << "status: " << statusName(core.status) << "\n";
  std::cout << "pc: 0x" << std::hex << core.pc << std::dec << "\n";
  if (core.status == loongrisc::CoreStatus::Fault) {
    std::cout << "fault: " << faultName(core.faultCause) << " at 0x" << std::hex
              << core.faultPc << " addr 0x" << core.faultAddress << std::dec
              << "\n";
  }
  for (std::uint8_t index = 0; index < loongrisc::HostCore::kRegisterCount;
       ++index) {
    if ((index % 4U) == 0U && index != 0U) {
      std::cout << "\n";
    }
    std::cout << "r" << static_cast<int>(index) << "=0x" << std::hex
              << std::setw(8) << std::setfill('0') << core.readReg(index)
              << std::dec << "  ";
  }
  std::cout << "\n";
}

void printTiming(const loongrisc::Simulator& sim) {
  const loongrisc::TimingStats& stats = sim.timingStats();
  std::cout << "cycles: " << stats.cycles << "\n";
  std::cout << "timing: instructions=" << stats.hostInstructions
            << " issue=" << stats.hostInstructionCycles
            << " fetch=" << stats.hostFetchCycles
            << " memory=" << stats.hostMemoryCycles
            << " mmio=" << stats.hostMmioCycles
            << " contention=" << stats.hostBusContentionCycles
            << " dma_busy=" << stats.dmaBusyCycles
            << " matrix_busy=" << stats.matrixBusyCycles
            << " vector_busy=" << stats.vectorBusyCycles
            << " scalar_busy=" << stats.scalarBusyCycles << "\n";
}

void printDump(loongrisc::Simulator& sim, std::uint32_t addr,
               std::uint32_t length) {
  for (std::uint32_t offset = 0; offset < length; ++offset) {
    if ((offset % 16U) == 0U) {
      if (offset != 0U) {
        std::cout << "\n";
      }
      std::cout << std::hex << std::setw(8) << std::setfill('0')
                << (addr + offset) << ":";
    }
    const loongrisc::BusResponse response = sim.bus().access(
        loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr + offset,
                              loongrisc::BusSize::Byte, false, 0});
    if (response.status != loongrisc::BusStatus::Ok) {
      throw std::invalid_argument("dump 地址不可读");
    }
    std::cout << " " << std::hex << std::setw(2) << std::setfill('0')
              << (response.data & 0xFFU);
  }
  std::cout << std::dec << "\n";
}
} // namespace

int main(int argc, char** argv) {
  Options options;
  try {
    options = parseArgs(argc, argv);
  } catch (const std::invalid_argument& error) {
    std::cerr << error.what() << "\n\n" << kUsage;
    return 2;
  }

  try {
    const std::vector<std::uint8_t> bytes = readFile(options.path);
    const loongrisc::ProgramImage image =
        loongrisc::decodeProgramImage(bytes, options.image);
    loongrisc::Simulator sim(options.dramBytes);
    if (options.timing) {
      loongrisc::TimingConfig timing;
      timing.enabled = true;
      sim.setTiming(timing);
    }
    if (!sim.loadImage(image)) {
      printState(sim);
      return 1;
    }
    sim.run(options.steps, options.trace);
    printState(sim);
    if (options.timing) {
      printTiming(sim);
    }
    if (options.dump) {
      printDump(sim, options.dumpAddr, options.dumpLen);
    }
    return sim.state().status == loongrisc::CoreStatus::Halted ? 0 : 1;
  } catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 1;
  }
}
