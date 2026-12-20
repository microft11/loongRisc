#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "cmodel/cmodel.h"
#include "functional/functional_model.h"

namespace {
class Program {
public:
  void addi(std::uint8_t rt, std::uint8_t rs, std::uint16_t imm) {
    emit((0x01U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void ori(std::uint8_t rt, std::uint8_t rs, std::uint16_t imm) {
    emit((0x03U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void lui(std::uint8_t rt, std::uint16_t imm) {
    emit((0x05U << 26U) | (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void lw(std::uint8_t rt, std::uint16_t imm, std::uint8_t rs) {
    emit((0x06U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void sw(std::uint8_t rt, std::uint16_t imm, std::uint8_t rs) {
    emit((0x07U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void lb(std::uint8_t rt, std::uint16_t imm, std::uint8_t rs) {
    emit((0x21U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void sb(std::uint8_t rt, std::uint16_t imm, std::uint8_t rs) {
    emit((0x25U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm);
  }
  void beq(std::uint8_t rs, std::uint8_t rt, std::uint32_t target) {
    const std::int32_t imm = static_cast<std::int32_t>(target) -
                             static_cast<std::int32_t>(words.size() + 1U);
    emit((0x09U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) |
         static_cast<std::uint16_t>(imm));
  }
  void fence() {
    emit(0x0FU << 26U);
  }
  void halt() {
    emit((0x0FU << 26U) | 0x03U);
  }
  void li(std::uint8_t rt, std::uint32_t value) {
    if (value <= 0x7FFFU) {
      addi(rt, 0, static_cast<std::uint16_t>(value));
      return;
    }
    lui(rt, static_cast<std::uint16_t>(value >> 16U));
    if ((value & 0xFFFFU) != 0U) {
      ori(rt, rt, static_cast<std::uint16_t>(value));
    }
  }
  void swImm(std::uint8_t base, std::uint16_t offset, std::uint32_t value) {
    li(6, value);
    sw(6, offset, base);
  }
  void pollWhileBusy(std::uint8_t base) {
    const std::uint32_t loop = static_cast<std::uint32_t>(words.size());
    lw(7, 0xF4, base);
    addi(8, 0, 1);
    beq(7, 8, loop);
  }

  std::vector<std::uint32_t> words;

private:
  void emit(std::uint32_t word) {
    words.push_back(word);
  }
};

void storeDram(loongrisc::FunctionalModel& sim, std::uint32_t addr,
               const std::vector<std::uint32_t>& words) {
  for (std::size_t index = 0; index < words.size(); ++index) {
    const loongrisc::BusResponse response = sim.bus().access(
        loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                              addr + static_cast<std::uint32_t>(index * 4U),
                              loongrisc::BusSize::Word, true, words[index]});
    ASSERT_EQ(response.status, loongrisc::BusStatus::Ok);
  }
}

std::uint32_t readDram(loongrisc::FunctionalModel& sim, std::uint32_t addr) {
  return sim.bus()
      .access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                    loongrisc::BusSize::Word, false, 0})
      .data;
}

std::uint32_t readMmio(loongrisc::FunctionalModel& sim, std::uint32_t addr) {
  return sim.bus()
      .access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                    loongrisc::BusSize::Word, false, 0})
      .data;
}

void dmaCopy(Program& host, std::uint32_t dram, std::uint32_t sram,
             std::uint32_t count, std::uint32_t direction) {
  host.swImm(12, 0, dram);
  host.swImm(12, 4, sram);
  host.swImm(12, 8, count);
  host.swImm(12, 12, direction);
  host.li(1, 1);
  host.sw(1, 0xF0, 12);
  host.pollWhileBusy(12);
}

void storeZeros(Program& kernel, std::uint8_t base, std::uint16_t begin,
                std::uint16_t end) {
  for (std::uint16_t offset = begin; offset <= end; offset += 4U) {
    kernel.swImm(base, offset, 0);
  }
}

void launchEngine(Program& kernel, std::uint8_t base, std::uint32_t desc) {
  kernel.fence();
  kernel.li(6, desc);
  kernel.sw(6, 0, base);
  kernel.li(6, 1);
  kernel.sw(6, 0xF0, base);
  kernel.pollWhileBusy(base);
}

void buildMatrixDescriptor(Program& kernel, std::uint32_t k) {
  kernel.li(5, 0x400);
  kernel.swImm(5, 0, 0x4C524453U);
  kernel.swImm(5, 4, 1);
  kernel.swImm(5, 8, 1);
  kernel.swImm(5, 12, 20);
  kernel.sw(1, 16, 5);
  kernel.sw(2, 20, 5);
  kernel.sw(3, 24, 5);
  kernel.swImm(5, 28, 1);
  kernel.swImm(5, 32, 1);
  kernel.swImm(5, 36, 1);
  kernel.swImm(5, 40, k);
  storeZeros(kernel, 5, 44, 76);
}

void buildVectorDescriptor(Program& kernel, std::uint32_t addr,
                           std::uint8_t src, std::uint8_t dst,
                           std::uint32_t type, std::uint32_t op,
                           std::uint32_t multiplier) {
  kernel.li(5, addr);
  kernel.swImm(5, 0, 0x4C524453U);
  kernel.swImm(5, 4, 1);
  kernel.swImm(5, 8, 2);
  kernel.swImm(5, 12, 16);
  kernel.sw(src, 16, 5);
  kernel.swImm(5, 20, 0);
  kernel.sw(dst, 24, 5);
  kernel.swImm(5, 28, 1);
  kernel.swImm(5, 32, type);
  kernel.swImm(5, 36, op);
  kernel.swImm(5, 40, multiplier);
  storeZeros(kernel, 5, 44, 60);
}

Program bmmRequantReluKernel() {
  Program kernel;
  kernel.li(10, 0xFFFF2000U);
  kernel.li(11, 0xFFFF3000U);
  buildMatrixDescriptor(kernel, 2);
  launchEngine(kernel, 10, 0x400);
  buildVectorDescriptor(kernel, 0x480, 3, 4, 1, 4, 1);
  launchEngine(kernel, 11, 0x480);
  buildVectorDescriptor(kernel, 0x500, 4, 4, 0, 3, 0);
  launchEngine(kernel, 11, 0x500);
  kernel.li(1, 0);
  kernel.halt();
  return kernel;
}

Program badDescriptorKernel() {
  Program kernel;
  kernel.li(10, 0xFFFF2000U);
  kernel.li(1, 0x600);
  kernel.li(6, 3);
  kernel.sb(6, 0, 1);
  kernel.li(2, 0x610);
  kernel.li(6, 5);
  kernel.sb(6, 0, 2);
  kernel.li(3, 0x640);
  kernel.li(6, 0x5A);
  kernel.sb(6, 0, 3);
  kernel.li(5, 0x400);
  kernel.swImm(5, 0, 0);
  kernel.swImm(5, 4, 1);
  kernel.swImm(5, 8, 1);
  kernel.swImm(5, 12, 20);
  kernel.sw(1, 16, 5);
  kernel.sw(2, 20, 5);
  kernel.sw(3, 24, 5);
  kernel.swImm(5, 28, 1);
  kernel.swImm(5, 32, 1);
  kernel.swImm(5, 36, 1);
  kernel.swImm(5, 40, 1);
  storeZeros(kernel, 5, 44, 76);
  launchEngine(kernel, 10, 0x400);
  kernel.lw(1, 0xF8, 10);
  kernel.halt();
  return kernel;
}

void launchScalar(Program& host, std::uint32_t codeBytes) {
  host.li(11, 0xFFFF4000U);
  host.swImm(11, 0x00, 0);
  host.swImm(11, 0x04, 0xF00);
  host.swImm(11, 0x08, 0x600);
  host.swImm(11, 0x0C, 0x610);
  host.swImm(11, 0x10, 0x620);
  host.swImm(11, 0x14, 0x640);
  host.swImm(11, 0x18, 0);
  host.swImm(11, 0x1C, codeBytes);
  host.li(1, 1);
  host.sw(1, 0xF0, 11);
}

Program hostLaunch(std::uint32_t codeBytes, bool ownershipProbe,
                   bool copyBack) {
  Program host;
  host.li(12, 0xFFFF1000U);
  dmaCopy(host, 0x2000, 0, codeBytes, 0);
  if (copyBack) {
    dmaCopy(host, 0x3000, 0x600, 4, 0);
    dmaCopy(host, 0x3010, 0x610, 4, 0);
  }
  launchScalar(host, codeBytes);
  if (ownershipProbe) {
    host.swImm(12, 8, 4);
    host.li(1, 1);
    host.sw(1, 0xF0, 12);
    host.lw(7, 0xF8, 12);
    host.li(8, 8);
    host.beq(7, 8, static_cast<std::uint32_t>(host.words.size() + 3U));
    host.li(1, 9);
    host.halt();
    host.li(1, 2);
    host.sw(1, 0xF0, 12);
  }
  host.pollWhileBusy(11);
  host.lw(7, 0xF4, 11);
  host.li(8, 2);
  host.beq(7, 8, static_cast<std::uint32_t>(host.words.size() + 3U));
  host.li(1, 8);
  host.halt();
  if (copyBack) {
    dmaCopy(host, 0x3020, 0x640, 4, 1);
    host.li(1, 0x3020);
    host.lw(1, 0, 1);
  } else {
    host.lw(1, 0x20, 11);
  }
  host.halt();
  return host;
}

std::string runHost(loongrisc::FunctionalModel& sim, const Program& host) {
  std::stringstream captured;
  std::streambuf* previous = std::cout.rdbuf(captured.rdbuf());
  sim.loadProgramWords(host.words, 0);
  sim.run(20000, true);
  std::cout.rdbuf(previous);
  return captured.str();
}
} // namespace

TEST(EndToEnd, HostUploadsKernelAndScalarDrivesBmmRequantRelu) {
  const Program kernel = bmmRequantReluKernel();
  const std::uint32_t codeBytes =
      static_cast<std::uint32_t>(kernel.words.size() * 4U);
  ASSERT_LT(codeBytes, 0x400U);
  const Program host = hostLaunch(codeBytes, true, true);
  ASSERT_LT(host.words.size() * 4U, 0x2000U);

  loongrisc::FunctionalModel sim(64 * 1024);
  storeDram(sim, 0x2000, kernel.words);
  storeDram(sim, 0x3000, {0x00000103U});
  storeDram(sim, 0x3010, {5U});
  const std::string trace = runHost(sim, host);

  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted) << trace;
  EXPECT_EQ(sim.state().readReg(1), 15U) << trace;
  EXPECT_EQ(readDram(sim, 0x3020), 15U);
  EXPECT_EQ(readMmio(sim, 0xFFFF40F4U),
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(readMmio(sim, 0xFFFF4020U), 0U);
  EXPECT_EQ(readMmio(sim, 0xFFFF40F8U), 0U);
  EXPECT_EQ(readMmio(sim, 0xFFFF0018U), 0U);

  EXPECT_NE(trace.find("HOST PC="), std::string::npos);
  EXPECT_NE(trace.find("SCALAR PC="), std::string::npos);
  EXPECT_NE(trace.find("MMIO addr="), std::string::npos);
  EXPECT_NE(trace.find("DESC matrix addr=0x00000400"), std::string::npos);
  EXPECT_NE(trace.find("K=2"), std::string::npos);
  EXPECT_NE(trace.find("DESC vector addr=0x00000480"), std::string::npos);
  EXPECT_NE(trace.find("op=4"), std::string::npos);
  EXPECT_NE(trace.find("DESC vector addr=0x00000500"), std::string::npos);
  EXPECT_NE(trace.find("op=3"), std::string::npos);
  EXPECT_NE(trace.find("ENGINE dma ERROR code=8"), std::string::npos);
  EXPECT_NE(trace.find("ENGINE scalar BUSY"), std::string::npos);
  EXPECT_NE(trace.find("ENGINE scalar DONE exit=0"), std::string::npos);
  EXPECT_NE(trace.find("ENGINE vector DONE"), std::string::npos);

  const std::size_t busy = trace.find("ENGINE matrix BUSY\n");
  const std::size_t done = trace.find("ENGINE matrix DONE\n", busy);
  ASSERT_NE(busy, std::string::npos);
  ASSERT_NE(done, std::string::npos);
  EXPECT_EQ(trace.substr(busy, done - busy).find("SCALAR PC="),
            std::string::npos)
      << trace.substr(busy, done - busy);
}

TEST(EndToEnd, BadDescriptorStopsBeforeWritingOutput) {
  const Program kernel = badDescriptorKernel();
  const std::uint32_t codeBytes =
      static_cast<std::uint32_t>(kernel.words.size() * 4U);
  ASSERT_LT(codeBytes, 0x400U);
  loongrisc::FunctionalModel sim(64 * 1024);
  storeDram(sim, 0x2000, kernel.words);
  const std::string trace = runHost(sim, hostLaunch(codeBytes, false, false));

  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted) << trace;
  EXPECT_EQ(sim.state().readReg(1),
            static_cast<std::uint32_t>(loongrisc::EngineError::BadDescriptor))
      << trace;
  EXPECT_EQ(readMmio(sim, 0xFFFF20F4U),
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readMmio(sim, 0xFFFF20F8U),
            static_cast<std::uint32_t>(loongrisc::EngineError::BadDescriptor));
  std::uint8_t output = 0;
  ASSERT_EQ(sim.sram().readByte(0x640, &output), loongrisc::SramStatus::Ok);
  EXPECT_EQ(output, 0x5A);
  EXPECT_NE(trace.find("DESC matrix addr=0x00000400 magic=0x00000000"),
            std::string::npos);
  EXPECT_NE(trace.find("ENGINE matrix ERROR code=7"), std::string::npos);
  EXPECT_EQ(trace.find("ENGINE matrix DONE"), std::string::npos);
  EXPECT_EQ(trace.find("ENGINE matrix BUSY"), std::string::npos);
}

TEST(EndToEnd, SimulatorRunsClosedLoopWithCycleStats) {
  const Program kernel = bmmRequantReluKernel();
  const std::uint32_t codeBytes =
      static_cast<std::uint32_t>(kernel.words.size() * 4U);
  ASSERT_LT(codeBytes, 0x400U);
  const Program host = hostLaunch(codeBytes, true, true);
  ASSERT_LT(host.words.size() * 4U, 0x2000U);

  auto runSimulator = [&](loongrisc::Simulator& sim) {
    loongrisc::SimulatorConfig config;
    config.executeCycles = 1;
    config.dramReadLatency = 4;
    config.dramWriteLatency = 2;
    config.mmioLatency = 2;
    config.engineStartCycles = 1;
    config.dmaBeatCycles = 1;
    config.scalarInstructionCycles = 2;
    config.matrixMacCycles = 2;
    config.vectorElementCycles = 2;
    sim.setConfig(config);
    auto writeDram = [&](std::uint32_t addr,
                         const std::vector<std::uint32_t>& words) {
      for (std::size_t index = 0; index < words.size(); ++index) {
        ASSERT_EQ(sim.bus()
                      .access(loongrisc::BusRequest{
                          loongrisc::SystemBus::kCoreData,
                          addr + static_cast<std::uint32_t>(index * 4U),
                          loongrisc::BusSize::Word, true, words[index]})
                      .status,
                  loongrisc::BusStatus::Ok);
      }
    };
    writeDram(0x2000U, kernel.words);
    writeDram(0x3000U, {0x00000103U});
    writeDram(0x3010U, {5U});
    ASSERT_TRUE(sim.loadProgramWords(host.words, 0U));
    ASSERT_TRUE(sim.runUntilHalt(2000000U));
    EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
    EXPECT_EQ(sim.state().readReg(1), 15U);
    const loongrisc::BusResponse output = sim.bus().access(
        loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0x3020U,
                              loongrisc::BusSize::Word, false, 0});
    ASSERT_EQ(output.status, loongrisc::BusStatus::Ok);
    EXPECT_EQ(output.data, 15U);
  };

  loongrisc::Simulator first(64 * 1024);
  runSimulator(first);
  // SystemC 运行时由 Simulator 实例共享，保存快照用于比较第二个实例的结果。
  const loongrisc::SimulatorStats stats = first.stats();
  EXPECT_GT(stats.cycles, 0U);
  EXPECT_GT(stats.instructionsRetired, 0U);
  EXPECT_GT(stats.matrixBusyCycles, 0U);
  EXPECT_GT(stats.vectorBusyCycles, 0U);
  EXPECT_GT(stats.dmaBusyCycles, 0U);
  EXPECT_GT(stats.scalarBusyCycles, 0U);
  EXPECT_GT(stats.scalarStallCycles, 0U);
  EXPECT_GT(stats.sramPortCycles, 0U);
  EXPECT_LE(stats.sramPortCycles, stats.cycles);
  EXPECT_EQ(stats.sramPortCycles,
            stats.sramMatrixCycles + stats.sramVectorCycles +
                stats.sramScalarCycles + stats.sramDmaCycles);
  EXPECT_GT(stats.hostStallCycles, 0U);
  EXPECT_GT(stats.busContentionCycles, 0U);

  loongrisc::Simulator second(64 * 1024);
  runSimulator(second);
  EXPECT_EQ(second.stats().cycles, stats.cycles);
  EXPECT_EQ(second.stats().instructionsRetired, stats.instructionsRetired);
}

TEST(EndToEnd, SramAccessLatencyDelaysMasterSwitch) {
  const Program kernel = bmmRequantReluKernel();
  const std::uint32_t codeBytes =
      static_cast<std::uint32_t>(kernel.words.size() * 4U);
  ASSERT_LT(codeBytes, 0x400U);
  const Program host = hostLaunch(codeBytes, true, true);
  ASSERT_LT(host.words.size() * 4U, 0x2000U);

  auto runLoop = [&](loongrisc::Simulator& sim,
                     std::uint32_t turnaround) -> std::uint64_t {
    loongrisc::SimulatorConfig config;
    config.executeCycles = 1;
    config.dramReadLatency = 4;
    config.dramWriteLatency = 2;
    config.mmioLatency = 2;
    config.engineStartCycles = 1;
    config.dmaBeatCycles = 1;
    config.scalarInstructionCycles = 2;
    config.matrixMacCycles = 2;
    config.vectorElementCycles = 2;
    config.sramAccessLatencyCycles = turnaround;
    sim.setConfig(config);
    auto writeDram = [&](std::uint32_t addr,
                         const std::vector<std::uint32_t>& words) {
      for (std::size_t index = 0; index < words.size(); ++index) {
        ASSERT_EQ(sim.bus()
                      .access(loongrisc::BusRequest{
                          loongrisc::SystemBus::kCoreData,
                          addr + static_cast<std::uint32_t>(index * 4U),
                          loongrisc::BusSize::Word, true, words[index]})
                      .status,
                  loongrisc::BusStatus::Ok);
      }
    };
    writeDram(0x2000U, kernel.words);
    writeDram(0x3000U, {0x00000103U});
    writeDram(0x3010U, {5U});
    EXPECT_TRUE(sim.loadProgramWords(host.words, 0U));
    EXPECT_TRUE(sim.runUntilHalt(2000000U));
    EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
    EXPECT_EQ(sim.state().readReg(1), 15U);
    return sim.stats().cycles;
  };

  loongrisc::Simulator baselineSim(64 * 1024);
  const std::uint64_t baseline = runLoop(baselineSim, 0U);
  loongrisc::Simulator delayedSim(64 * 1024);
  const std::uint64_t delayed = runLoop(delayedSim, 3U);
  // SRAM 端口背靠背切换使用者时会插入 sramAccessLatencyCycles 个空闲周期。
  EXPECT_GT(delayed, baseline);
  // 同一配置结果确定。
  loongrisc::Simulator repeatSim(64 * 1024);
  EXPECT_EQ(runLoop(repeatSim, 3U), delayed);
}
