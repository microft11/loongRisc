#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "gtest/gtest.h"

#include "bus/system_bus.h"
#include "device/accelerator.h"
#include "engine/executor.h"
#include "memory/device_sram.h"
#include "memory/host_memory.h"

namespace isa {
namespace {
std::uint32_t encodeI(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint16_t imm16) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm16;
}
std::uint32_t encodeR(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint8_t rd, std::uint8_t funct) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) |
         (static_cast<std::uint32_t>(rd) << 11U) | funct;
}
std::uint32_t encodeJ(std::uint8_t opcode, std::uint32_t target26) {
  return (static_cast<std::uint32_t>(opcode) << 26U) | (target26 & 0x03FFFFFFU);
}
std::uint32_t halt() {
  return encodeR(0x0F, 0, 0, 0, 0x03);
}

loongrisc::Simulator makeSim(const std::vector<std::uint32_t>& program) {
  loongrisc::Simulator sim(64 * 1024);
  sim.loadProgramWords(program, 0);
  return sim;
}
} // namespace

TEST(CoreIsa, ArithmeticAndCompare) {
  auto sim = makeSim(
      {encodeI(0x01, 0, 1, 20), encodeI(0x01, 0, 2, 9),
       encodeR(0x00, 1, 2, 3, 0x00), encodeR(0x00, 1, 2, 4, 0x01),
       encodeR(0x00, 1, 2, 5, 0x08), encodeR(0x00, 1, 2, 6, 0x09), halt()});
  sim.run(8);
  EXPECT_EQ(sim.state().readReg(3), 29U);
  EXPECT_EQ(sim.state().readReg(4), 11U);
  EXPECT_EQ(sim.state().readReg(5), 0U);
  EXPECT_EQ(sim.state().readReg(6), 0U);
}

TEST(CoreIsa, LogicAndShifts) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 0x00F0), encodeI(0x03, 1, 1, 0x000F),
                      encodeI(0x29, 1, 2, 4), encodeI(0x2A, 2, 3, 4),
                      encodeR(0x00, 1, 0, 4, 0x04), halt()});
  sim.run(6);
  EXPECT_EQ(sim.state().readReg(1), 0x00FFU);
  EXPECT_EQ(sim.state().readReg(2), 0x0FF0U);
  EXPECT_EQ(sim.state().readReg(3), 0x00FFU);
  EXPECT_EQ(sim.state().readReg(4), 0x00FFU);
}

TEST(CoreIsa, ImmediateCompareAndAuipc) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 1), encodeI(0x27, 1, 2, 2),
                      encodeI(0x28, 0, 3, 0xFFFF), encodeI(0x05, 0, 4, 0x1234),
                      encodeI(0x2E, 0, 5, 1), halt()});
  sim.run(6);
  EXPECT_EQ(sim.state().readReg(2), 1U);
  EXPECT_EQ(sim.state().readReg(3), 1U);
  EXPECT_EQ(sim.state().readReg(4), 0x12340000U);
  EXPECT_EQ(sim.state().readReg(5), 0x00010010U);
}

TEST(CoreIsa, ByteAndHalfMemory) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 0xAB), encodeI(0x01, 0, 2, 256),
                      encodeI(0x25, 2, 1, 0), encodeI(0x21, 2, 3, 0),
                      encodeI(0x22, 2, 4, 0), encodeI(0x01, 0, 5, 0x1234),
                      encodeI(0x26, 2, 5, 2), encodeI(0x23, 2, 6, 2), halt()});
  sim.run(9);
  EXPECT_EQ(sim.state().readReg(3), 0xFFFFFFABU);
  EXPECT_EQ(sim.state().readReg(4), 0xABU);
  EXPECT_EQ(sim.state().readReg(6), 0x1234U);
}

TEST(CoreIsa, WordMemoryAndR0) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 256), encodeI(0x01, 0, 2, 0x1234),
                      encodeI(0x07, 1, 2, 0), encodeI(0x06, 1, 3, 0),
                      encodeI(0x01, 0, 0, 99), halt()});
  sim.run(6);
  EXPECT_EQ(sim.state().readReg(3), 0x1234U);
  EXPECT_EQ(sim.state().readReg(0), 0U);
}

TEST(CoreIsa, UnsignedBranchAndJalLink) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 1), encodeI(0x05, 0, 2, 0x8000),
                      encodeI(0x2C, 1, 2, 1), encodeI(0x01, 0, 3, 99),
                      encodeI(0x01, 0, 4, 7), encodeJ(0x0E, 7),
                      encodeI(0x01, 0, 4, 8), halt()});
  sim.run(8);
  EXPECT_EQ(sim.state().readReg(3), 0U);
  EXPECT_EQ(sim.state().readReg(4), 7U);
  EXPECT_EQ(sim.state().readReg(31), 24U);
}

TEST(CoreIsa, JalrSkipsAndHalts) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 16), encodeR(0x08, 1, 0, 31, 0x01),
                      encodeI(0x01, 0, 2, 9), encodeI(0x01, 0, 3, 8), halt()});
  sim.run(4);
  EXPECT_EQ(sim.state().readReg(2), 0U);
  EXPECT_EQ(sim.state().readReg(31), 8U);
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
}

TEST(CoreIsa, MultiplyDivideEdges) {
  auto sim =
      makeSim({encodeI(0x01, 0, 1, 6), encodeI(0x01, 0, 2, 7),
               encodeR(0x20, 1, 2, 3, 0x00), encodeR(0x20, 1, 0, 4, 0x05),
               encodeR(0x20, 1, 0, 5, 0x07), halt()});
  sim.run(6);
  EXPECT_EQ(sim.state().readReg(3), 42U);
  EXPECT_EQ(sim.state().readReg(4), 0xFFFFFFFFU);
  EXPECT_EQ(sim.state().readReg(5), 6U);
}

TEST(CoreIsa, FaultsDoNotCommit) {
  auto sim = makeSim({encodeI(0x01, 0, 1, 1), encodeI(0x06, 1, 2, 0), halt()});
  sim.run(3);
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Fault);
  EXPECT_EQ(sim.state().faultCause, loongrisc::FaultCause::LoadMisaligned);
  EXPECT_EQ(sim.state().readReg(2), 0U);
  EXPECT_EQ(sim.state().pc, 4U);

  auto illegal = makeSim({0xFFFFFFFFU});
  illegal.step();
  EXPECT_EQ(illegal.state().faultCause,
            loongrisc::FaultCause::IllegalInstruction);
  EXPECT_EQ(illegal.state().pc, 0U);
}
} // namespace isa

namespace bus {
TEST(HostDram, RejectsSizeOutsidePlatformRange) {
  EXPECT_THROW(loongrisc::HostMemory(1024), std::invalid_argument);
  EXPECT_THROW(loongrisc::HostMemory(0xFFFF0001U), std::invalid_argument);
}

TEST(SystemBus, CoreDataRoundTripStaysOutsideCore) {
  loongrisc::HostMemory dram(64 * 1024);
  loongrisc::SystemBus bus(dram);
  const loongrisc::BusResponse stored = bus.access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 16,
                            loongrisc::BusSize::Word, true, 0x11223344U});
  const loongrisc::BusResponse loaded = bus.access(loongrisc::BusRequest{
      loongrisc::SystemBus::kCoreData, 16, loongrisc::BusSize::Word, false, 0});
  EXPECT_EQ(stored.status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(loaded.status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(loaded.data, 0x11223344U);
}

TEST(SystemBus, RoutesUnmappedAndProtectsMmioFromDma) {
  loongrisc::HostMemory dram(64 * 1024);
  loongrisc::SystemBus bus(dram);
  const loongrisc::BusResponse hole = bus.access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 64 * 1024,
                            loongrisc::BusSize::Word, false, 0});
  const loongrisc::BusResponse mmio =
      bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kDma, 0xFFFF0000U,
                                       loongrisc::BusSize::Word, false, 0});
  const loongrisc::BusResponse misaligned = bus.access(loongrisc::BusRequest{
      loongrisc::SystemBus::kCoreData, 1, loongrisc::BusSize::Word, true, 1});
  EXPECT_EQ(hole.status, loongrisc::BusStatus::Unmapped);
  EXPECT_EQ(mmio.status, loongrisc::BusStatus::Prohibited);
  EXPECT_EQ(misaligned.status, loongrisc::BusStatus::Misaligned);
  std::uint32_t untouched = 0;
  EXPECT_TRUE(dram.load(0, 4, &untouched));
  EXPECT_EQ(untouched, 0U);
}
} // namespace bus

namespace sram {
TEST(DeviceSram, DefaultsTo64KiBZeros) {
  const loongrisc::DeviceSram sram;
  std::uint8_t byte = 0xFF;
  std::uint32_t word = 0xFFFFFFFFU;
  EXPECT_EQ(sram.size(), 64U * 1024U);
  EXPECT_EQ(sram.readByte(0, &byte), loongrisc::SramStatus::Ok);
  EXPECT_EQ(sram.readWord(65532, &word), loongrisc::SramStatus::Ok);
  EXPECT_EQ(byte, 0U);
  EXPECT_EQ(word, 0U);
}

TEST(DeviceSram, ByteWriteIsVisibleToLittleEndianWord) {
  loongrisc::DeviceSram sram;
  EXPECT_EQ(sram.writeByte(1, 0xAB), loongrisc::SramStatus::Ok);
  std::uint32_t word = 0;
  EXPECT_EQ(sram.readWord(0, &word), loongrisc::SramStatus::Ok);
  EXPECT_EQ(word, 0x0000AB00U);
}

TEST(DeviceSram, FailedAccessDoesNotModifyStorage) {
  loongrisc::DeviceSram sram;
  ASSERT_EQ(sram.writeWord(0, 0x11223344U), loongrisc::SramStatus::Ok);
  EXPECT_EQ(sram.writeWord(1, 0), loongrisc::SramStatus::Misaligned);
  EXPECT_EQ(sram.writeWord(64U * 1024U - 2U, 0),
            loongrisc::SramStatus::Misaligned);
  EXPECT_EQ(sram.writeByte(64U * 1024U, 0), loongrisc::SramStatus::OutOfBounds);
  std::uint32_t word = 0;
  EXPECT_EQ(sram.readWord(0, &word), loongrisc::SramStatus::Ok);
  EXPECT_EQ(word, 0x11223344U);
}

TEST(DeviceSram, ResetClearsButHostAddressZeroStaysSeparate) {
  loongrisc::DeviceSram sram;
  loongrisc::HostMemory dram(64 * 1024);
  loongrisc::SystemBus bus(dram);
  ASSERT_EQ(sram.writeWord(0, 0xAABBCCDD), loongrisc::SramStatus::Ok);
  const loongrisc::BusResponse host = bus.access(loongrisc::BusRequest{
      loongrisc::SystemBus::kCoreData, 0, loongrisc::BusSize::Word, false, 0});
  EXPECT_EQ(host.status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(host.data, 0U);

  sram.reset();
  std::uint32_t word = 1;
  EXPECT_EQ(sram.readWord(0, &word), loongrisc::SramStatus::Ok);
  EXPECT_EQ(word, 0U);
}

TEST(DeviceSram, RejectsSizeOutsideRange) {
  EXPECT_THROW(loongrisc::DeviceSram(1024), std::invalid_argument);
  EXPECT_THROW(loongrisc::DeviceSram(256U * 1024U + 1U), std::invalid_argument);
}
} // namespace sram

namespace mmio {
namespace {
std::uint32_t encodeI(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint16_t imm16) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm16;
}
std::uint32_t halt() {
  return (0x0FU << 26U) | 0x03U;
}

loongrisc::BusResponse writeWord(loongrisc::SystemBus& bus, std::uint32_t addr,
                                 std::uint32_t data) {
  return bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                          loongrisc::BusSize::Word, true,
                                          data});
}

loongrisc::BusResponse readWord(loongrisc::SystemBus& bus, std::uint32_t addr) {
  return bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                          loongrisc::BusSize::Word, false, 0});
}
} // namespace

TEST(MmioStatus, CoreReadsIdentityAndSramSize) {
  loongrisc::Simulator sim(64 * 1024);
  sim.loadProgramWords({encodeI(0x05, 0, 1, 0xFFFF), encodeI(0x06, 1, 2, 0),
                        encodeI(0x06, 1, 3, 4), encodeI(0x06, 1, 4, 8),
                        halt()});
  sim.run(5);
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  EXPECT_EQ(sim.state().readReg(2), 0x4C524143U);
  EXPECT_EQ(sim.state().readReg(3), 0x00010000U);
  EXPECT_EQ(sim.state().readReg(4), 65536U);
}

TEST(MmioStatus, StartClearAndIllegalConfig) {
  loongrisc::DeviceSram sram;
  loongrisc::HostMemory dram(64 * 1024);
  loongrisc::AcceleratorDevice device(sram, dram);
  loongrisc::SystemBus bus(dram);
  bus.attach(device);
  ASSERT_EQ(sram.writeWord(0, 0x11223344U), loongrisc::SramStatus::Ok);

  EXPECT_EQ(writeWord(bus, 0xFFFF1004U, 0x80U).status,
            loongrisc::BusStatus::Ok);
  EXPECT_EQ(writeWord(bus, 0xFFFF1008U, 4U).status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(writeWord(bus, 0xFFFF100CU, 2U).status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(writeWord(bus, 0xFFFF10F0U, 1U).status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(readWord(bus, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Busy));
  EXPECT_EQ(writeWord(bus, 0xFFFF1000U, 99U).status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(readWord(bus, 0xFFFF1000U).data, 0U);

  device.tick();
  EXPECT_EQ(readWord(bus, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(readWord(bus, 0xFFFF000CU).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  writeWord(bus, 0xFFFF10F0U, 2U);
  EXPECT_EQ(readWord(bus, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Idle));

  writeWord(bus, 0xFFFF20F0U, 0x5U);
  EXPECT_EQ(readWord(bus, 0xFFFF20F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(bus, 0xFFFF20F8U).data,
            static_cast<std::uint32_t>(loongrisc::EngineError::BadConfig));
  EXPECT_EQ(readWord(bus, 0xFFFF0010U).data, 1U | (2U << 8U));
  writeWord(bus, 0xFFFF20F0U, 1U);
  EXPECT_EQ(readWord(bus, 0xFFFF20F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));

  writeWord(bus, 0xFFFF0014U, 1U);
  EXPECT_EQ(readWord(bus, 0xFFFF20F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Idle));
  EXPECT_EQ(readWord(bus, 0xFFFF0010U).data, 0U);
  std::uint32_t word = 0;
  EXPECT_EQ(sram.readWord(0, &word), loongrisc::SramStatus::Ok);
  EXPECT_EQ(word, 0x11223344U);
}

TEST(MmioStatus, CoreCannotReachSramOrMmioHoles) {
  loongrisc::Simulator sim(64 * 1024);
  ASSERT_EQ(sim.sram().writeWord(0, 0xAABBCCDD), loongrisc::SramStatus::Ok);
  const loongrisc::BusResponse host = readWord(sim.bus(), 0);
  const loongrisc::BusResponse hole = readWord(sim.bus(), 0xFFFF0100U);
  const loongrisc::BusResponse byte = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF0000U,
                            loongrisc::BusSize::Byte, false, 0});
  EXPECT_EQ(host.status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(host.data, 0U);
  EXPECT_EQ(hole.status, loongrisc::BusStatus::Unmapped);
  EXPECT_EQ(byte.status, loongrisc::BusStatus::SlaveError);
}
} // namespace mmio

namespace dma {
namespace {
std::uint32_t encodeI(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint16_t imm16) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm16;
}
std::uint32_t halt() {
  return (0x0FU << 26U) | 0x03U;
}

loongrisc::BusResponse writeWord(loongrisc::SystemBus& bus, std::uint32_t addr,
                                 std::uint32_t data) {
  return bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                          loongrisc::BusSize::Word, true,
                                          data});
}

loongrisc::BusResponse readWord(loongrisc::SystemBus& bus, std::uint32_t addr) {
  return bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                          loongrisc::BusSize::Word, false, 0});
}

void configureDma(loongrisc::SystemBus& bus, std::uint32_t host,
                  std::uint32_t sram, std::uint32_t bytes,
                  std::uint32_t direction, std::uint32_t fill) {
  writeWord(bus, 0xFFFF1000U, host);
  writeWord(bus, 0xFFFF1004U, sram);
  writeWord(bus, 0xFFFF1008U, bytes);
  writeWord(bus, 0xFFFF100CU, direction);
  writeWord(bus, 0xFFFF1010U, fill);
  writeWord(bus, 0xFFFF10F0U, 1U);
}
} // namespace

TEST(DmaEngine, FillThenRoundTripOneWordPerTick) {
  loongrisc::Simulator sim(64 * 1024);
  ASSERT_EQ(writeWord(sim.bus(), 0x200, 0x89ABCDEFU).status,
            loongrisc::BusStatus::Ok);
  configureDma(sim.bus(), 0, 0x40, 8U, 2U, 0x11223344U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Busy));
  sim.device().tick();
  std::uint32_t first = 0;
  std::uint32_t second = 1;
  EXPECT_EQ(sim.sram().readWord(0x40, &first), loongrisc::SramStatus::Ok);
  EXPECT_EQ(sim.sram().readWord(0x44, &second), loongrisc::SramStatus::Ok);
  EXPECT_EQ(first, 0x11223344U);
  EXPECT_EQ(second, 0U);
  writeWord(sim.bus(), 0xFFFF10F0U, 1U);
  sim.device().tick();
  EXPECT_EQ(sim.sram().readWord(0x44, &second), loongrisc::SramStatus::Ok);
  EXPECT_EQ(second, 0x11223344U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));

  configureDma(sim.bus(), 0x200, 0x80, 4U, 0U, 0U);
  sim.device().tick();
  std::uint32_t copied = 0;
  EXPECT_EQ(sim.sram().readWord(0x80, &copied), loongrisc::SramStatus::Ok);
  EXPECT_EQ(copied, 0x89ABCDEFU);
  configureDma(sim.bus(), 0x300, 0x80, 4U, 1U, 0U);
  sim.device().tick();
  EXPECT_EQ(readWord(sim.bus(), 0x300).data, 0x89ABCDEFU);
}

TEST(DmaEngine, RejectsBadRangeWithoutPartialWrite) {
  loongrisc::Simulator sim(64 * 1024);
  ASSERT_EQ(sim.sram().writeWord(0x10, 0x01020304U), loongrisc::SramStatus::Ok);
  ASSERT_EQ(writeWord(sim.bus(), 0x20, 0x55667788U).status,
            loongrisc::BusStatus::Ok);
  configureDma(sim.bus(), 0x20, 0x10, 2U, 0U, 0U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF10F8U).data,
            static_cast<std::uint32_t>(loongrisc::EngineError::Misaligned));
  std::uint32_t sramWord = 0;
  EXPECT_EQ(sim.sram().readWord(0x10, &sramWord), loongrisc::SramStatus::Ok);
  EXPECT_EQ(sramWord, 0x01020304U);
  EXPECT_EQ(readWord(sim.bus(), 0x20).data, 0x55667788U);
}

TEST(DmaEngine, CpuProgramConfiguresAndWaits) {
  loongrisc::Simulator sim(64 * 1024);
  const std::vector<std::uint32_t> program = {
      encodeI(0x01, 0, 1, 0x100),
      encodeI(0x05, 0, 2, 0x1234),
      encodeI(0x03, 2, 2, 0x5678),
      encodeI(0x07, 1, 2, 0),
      encodeI(0x01, 0, 3, 0x40),
      encodeI(0x01, 0, 4, 4),
      encodeI(0x01, 0, 5, 0),
      encodeI(0x05, 0, 12, 0xFFFF),
      encodeI(0x03, 12, 12, 0x1000),
      encodeI(0x07, 12, 1, 0),
      encodeI(0x07, 12, 3, 4),
      encodeI(0x07, 12, 4, 8),
      encodeI(0x07, 12, 5, 12),
      encodeI(0x01, 0, 6, 1),
      encodeI(0x07, 12, 6, 0xF0),
      encodeI(0x06, 12, 7, 0xF4),
      encodeI(0x01, 0, 8, 1),
      encodeI(0x09, 7, 8, 0xFFFD),
      halt(),
  };
  sim.loadProgramWords(program);
  sim.run(64);
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  std::uint32_t copied = 0;
  EXPECT_EQ(sim.sram().readWord(0x40, &copied), loongrisc::SramStatus::Ok);
  EXPECT_EQ(copied, 0x12345678U);
}
} // namespace dma

namespace scalar {
namespace {
std::uint32_t addi(std::uint8_t rt, std::uint8_t rs, std::uint16_t imm) {
  return (0x01U << 26U) | (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm;
}
std::uint32_t halt() {
  return (0x0FU << 26U) | 0x03U;
}

loongrisc::BusResponse writeWord(loongrisc::SystemBus& bus, std::uint32_t addr,
                                 std::uint32_t data) {
  return bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                          loongrisc::BusSize::Word, true,
                                          data});
}
loongrisc::BusResponse readWord(loongrisc::SystemBus& bus, std::uint32_t addr) {
  return bus.access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, addr,
                                          loongrisc::BusSize::Word, false, 0});
}
} // namespace

TEST(ScalarCore, HostLaunchesKernelAndReadsExitCode) {
  loongrisc::Simulator sim(64 * 1024);
  ASSERT_EQ(sim.sram().writeWord(0, addi(1, 0, 7)), loongrisc::SramStatus::Ok);
  ASSERT_EQ(sim.sram().writeWord(4, halt()), loongrisc::SramStatus::Ok);
  writeWord(sim.bus(), 0xFFFF4000U, 0);     // ENTRY
  writeWord(sim.bus(), 0xFFFF4004U, 0x100); // STACK
  writeWord(sim.bus(), 0xFFFF4018U, 0);     // CODE_BASE
  writeWord(sim.bus(), 0xFFFF401CU, 8);     // CODE_BYTES
  writeWord(sim.bus(), 0xFFFF40F0U, 1);     // START
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF0018U).data, 1U);
  sim.device().tick();
  sim.device().tick();
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF40F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF4020U).data, 7U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF0018U).data, 0U);
}
} // namespace scalar

namespace vector {
namespace {
void writeWord(loongrisc::DeviceSram& sram, std::uint32_t addr,
               std::uint32_t value) {
  ASSERT_EQ(sram.writeWord(addr, value), loongrisc::SramStatus::Ok);
}

void writeByte(loongrisc::DeviceSram& sram, std::uint32_t addr,
               std::uint8_t value) {
  ASSERT_EQ(sram.writeByte(addr, value), loongrisc::SramStatus::Ok);
}

std::uint8_t readByte(loongrisc::DeviceSram& sram, std::uint32_t addr) {
  std::uint8_t value = 0;
  EXPECT_EQ(sram.readByte(addr, &value), loongrisc::SramStatus::Ok);
  return value;
}

std::uint32_t readWord(loongrisc::DeviceSram& sram, std::uint32_t addr) {
  std::uint32_t value = 0;
  EXPECT_EQ(sram.readWord(addr, &value), loongrisc::SramStatus::Ok);
  return value;
}

void putDescriptor(loongrisc::DeviceSram& sram, std::uint32_t addr,
                   const std::array<std::uint32_t, 16>& words) {
  for (std::uint32_t index = 0; index < words.size(); ++index) {
    writeWord(sram, addr + index * 4U, words[index]);
  }
}

std::array<std::uint32_t, 16>
descriptor(std::uint32_t src0, std::uint32_t src1, std::uint32_t dst,
           std::uint32_t length, std::uint32_t type, std::uint32_t op,
           std::uint32_t multiplier = 0, std::uint32_t shift = 0,
           std::uint32_t zeroPoint = 0) {
  return {0x4C524453U, 1U, 2U,         16U,   src0,      src1, dst, length,
          type,        op, multiplier, shift, zeroPoint, 0U,   0U,  0U};
}

loongrisc::EngineState run(loongrisc::Simulator& sim, std::uint32_t desc,
                           std::uint32_t ticks) {
  auto response = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF3000U,
                            loongrisc::BusSize::Word, true, desc});
  EXPECT_EQ(response.status, loongrisc::BusStatus::Ok);
  response = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF30F0U,
                            loongrisc::BusSize::Word, true, 1U});
  EXPECT_EQ(response.status, loongrisc::BusStatus::Ok);
  for (std::uint32_t index = 0; index < ticks; ++index) {
    sim.device().tick();
  }
  response = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF30F4U,
                            loongrisc::BusSize::Word, false, 0});
  return static_cast<loongrisc::EngineState>(response.data);
}

std::uint32_t error(loongrisc::Simulator& sim) {
  return sim.bus()
      .access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                    0xFFFF30F8U, loongrisc::BusSize::Word,
                                    false, 0})
      .data;
}
} // namespace

TEST(VectorEngine, ReluInt8AdvancesOneElementAndAllowsInPlace) {
  loongrisc::Simulator sim(64 * 1024);
  writeByte(sim.sram(), 0x200, static_cast<std::uint8_t>(-5));
  writeByte(sim.sram(), 0x201, 2);
  writeByte(sim.sram(), 0x202, static_cast<std::uint8_t>(-1));
  putDescriptor(sim.sram(), 0x100, descriptor(0x200, 0, 0x200, 3, 0, 3));
  EXPECT_EQ(run(sim, 0x100, 1), loongrisc::EngineState::Busy);
  EXPECT_EQ(readByte(sim.sram(), 0x200), 0);
  EXPECT_EQ(readByte(sim.sram(), 0x201), 2);
  EXPECT_EQ(readByte(sim.sram(), 0x202), static_cast<std::uint8_t>(-1));
  sim.device().tick();
  sim.device().tick();
  EXPECT_EQ(readByte(sim.sram(), 0x201), 2);
  EXPECT_EQ(readByte(sim.sram(), 0x202), 0);
}

TEST(VectorEngine, AddMaxAndMulCoverBothTypesAndSaturation) {
  loongrisc::Simulator sim(64 * 1024);
  writeByte(sim.sram(), 0x200, 100);
  writeByte(sim.sram(), 0x201, static_cast<std::uint8_t>(-100));
  writeByte(sim.sram(), 0x210, 40);
  writeByte(sim.sram(), 0x211, static_cast<std::uint8_t>(-40));
  putDescriptor(sim.sram(), 0x100, descriptor(0x200, 0x210, 0x220, 2, 0, 0));
  EXPECT_EQ(run(sim, 0x100, 2), loongrisc::EngineState::Done);
  EXPECT_EQ(readByte(sim.sram(), 0x220), 127);
  EXPECT_EQ(readByte(sim.sram(), 0x221), static_cast<std::uint8_t>(-128));

  writeWord(sim.sram(), 0x300, 0xFFFFFFFFU);
  writeWord(sim.sram(), 0x310, 2U);
  putDescriptor(sim.sram(), 0x180, descriptor(0x300, 0x310, 0x320, 1, 1, 0));
  EXPECT_EQ(run(sim, 0x180, 1), loongrisc::EngineState::Done);
  EXPECT_EQ(readWord(sim.sram(), 0x320), 1U);

  writeByte(sim.sram(), 0x230, static_cast<std::uint8_t>(-3));
  writeByte(sim.sram(), 0x240, 9);
  putDescriptor(sim.sram(), 0x140, descriptor(0x230, 0x240, 0x250, 1, 0, 2));
  EXPECT_EQ(run(sim, 0x140, 1), loongrisc::EngineState::Done);
  EXPECT_EQ(readByte(sim.sram(), 0x250), 9);

  writeByte(sim.sram(), 0x260, 20);
  writeByte(sim.sram(), 0x270, 10);
  putDescriptor(sim.sram(), 0x160, descriptor(0x260, 0x270, 0x280, 1, 0, 1));
  EXPECT_EQ(run(sim, 0x160, 1), loongrisc::EngineState::Done);
  EXPECT_EQ(readByte(sim.sram(), 0x280), 127);
}

TEST(VectorEngine, RequantUsesInt64AndClamps) {
  loongrisc::Simulator sim(64 * 1024);
  writeWord(sim.sram(), 0x300, 5U);
  writeWord(sim.sram(), 0x304, 200U);
  writeWord(sim.sram(), 0x308, static_cast<std::uint32_t>(-3));
  putDescriptor(sim.sram(), 0x100,
                descriptor(0x300, 0, 0x400, 3, 1, 4, 1, 1, 0));
  EXPECT_EQ(run(sim, 0x100, 3), loongrisc::EngineState::Done);
  EXPECT_EQ(readByte(sim.sram(), 0x400), 3); // round(5/2)
  EXPECT_EQ(readByte(sim.sram(), 0x401), 100);
  EXPECT_EQ(readByte(sim.sram(), 0x402), static_cast<std::uint8_t>(-2));
  writeWord(sim.sram(), 0x310, 300U);
  writeWord(sim.sram(), 0x314, static_cast<std::uint32_t>(-300));
  putDescriptor(sim.sram(), 0x140,
                descriptor(0x310, 0, 0x410, 2, 1, 4, 1, 0, 0));
  EXPECT_EQ(run(sim, 0x140, 2), loongrisc::EngineState::Done);
  EXPECT_EQ(readByte(sim.sram(), 0x410), 127);
  EXPECT_EQ(readByte(sim.sram(), 0x411), static_cast<std::uint8_t>(-128));
}

TEST(VectorEngine, RejectsRangeAndOverlapBeforeWriting) {
  loongrisc::Simulator sim(64 * 1024);
  writeByte(sim.sram(), 0x200, 7);
  writeByte(sim.sram(), 0x220, 9);
  putDescriptor(sim.sram(), 0x100, descriptor(0x200, 0x210, 0x204, 8, 0, 0));
  EXPECT_EQ(run(sim, 0x100, 0), loongrisc::EngineState::Error);
  EXPECT_EQ(error(sim),
            static_cast<std::uint32_t>(loongrisc::EngineError::Overlap));
  EXPECT_EQ(readByte(sim.sram(), 0x204), 0);
  sim.bus().access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                         0xFFFF30F0U, loongrisc::BusSize::Word,
                                         true, 2U});

  putDescriptor(sim.sram(), 0x180, descriptor(65532, 0, 0x300, 2, 1, 3));
  EXPECT_EQ(run(sim, 0x180, 0), loongrisc::EngineState::Error);
  EXPECT_EQ(error(sim), static_cast<std::uint32_t>(
                            loongrisc::EngineError::SramOutOfBounds));
  EXPECT_EQ(readByte(sim.sram(), 0x300), 0);
}
} // namespace vector

namespace matrix {
namespace {
void writeWord(loongrisc::DeviceSram& sram, std::uint32_t addr,
               std::uint32_t value) {
  ASSERT_EQ(sram.writeWord(addr, value), loongrisc::SramStatus::Ok);
}

void writeByte(loongrisc::DeviceSram& sram, std::uint32_t addr,
               std::uint8_t value) {
  ASSERT_EQ(sram.writeByte(addr, value), loongrisc::SramStatus::Ok);
}

std::uint32_t readWord(loongrisc::DeviceSram& sram, std::uint32_t addr) {
  std::uint32_t value = 0;
  EXPECT_EQ(sram.readWord(addr, &value), loongrisc::SramStatus::Ok);
  return value;
}

std::uint8_t readByte(loongrisc::DeviceSram& sram, std::uint32_t addr) {
  std::uint8_t value = 0;
  EXPECT_EQ(sram.readByte(addr, &value), loongrisc::SramStatus::Ok);
  return value;
}

void putDescriptor(loongrisc::DeviceSram& sram, std::uint32_t addr,
                   const std::array<std::uint32_t, 20>& words) {
  for (std::uint32_t index = 0; index < words.size(); ++index) {
    writeWord(sram, addr + index * 4U, words[index]);
  }
}

std::array<std::uint32_t, 20>
descriptor(std::uint32_t a, std::uint32_t b, std::uint32_t c,
           std::uint32_t batch, std::uint32_t m, std::uint32_t n,
           std::uint32_t k, std::uint32_t output, std::uint32_t aStride = 0,
           std::uint32_t bStride = 0, std::uint32_t cStride = 0,
           std::uint32_t aZp = 0, std::uint32_t multiplier = 1,
           std::uint32_t shift = 0) {
  return {0x4C524453U, 1U,  1U, 20U, a,          b,       c,
          batch,       m,   n,  k,   aStride,    bStride, cStride,
          output,      aZp, 0U, 0U,  multiplier, shift};
}

loongrisc::EngineState run(loongrisc::Simulator& sim, std::uint32_t desc,
                           std::uint32_t ticks) {
  auto response = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF2000U,
                            loongrisc::BusSize::Word, true, desc});
  EXPECT_EQ(response.status, loongrisc::BusStatus::Ok);
  response = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF20F0U,
                            loongrisc::BusSize::Word, true, 1U});
  EXPECT_EQ(response.status, loongrisc::BusStatus::Ok);
  for (std::uint32_t index = 0; index < ticks; ++index) {
    sim.device().tick();
  }
  response = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF20F4U,
                            loongrisc::BusSize::Word, false, 0});
  return static_cast<loongrisc::EngineState>(response.data);
}

std::uint32_t error(loongrisc::Simulator& sim) {
  return sim.bus()
      .access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                    0xFFFF20F8U, loongrisc::BusSize::Word,
                                    false, 0})
      .data;
}
} // namespace

TEST(MatrixEngine, Int32BmmMatchesReferenceOneMacPerTick) {
  loongrisc::Simulator sim(64 * 1024);
  const std::uint8_t a[] = {1, 2, 3, 4};
  const std::uint8_t b[] = {5, 6, 7, 8};
  for (std::uint32_t index = 0; index < 4U; ++index) {
    writeByte(sim.sram(), 0x200 + index, a[index]);
    writeByte(sim.sram(), 0x220 + index, b[index]);
  }
  putDescriptor(sim.sram(), 0x100,
                descriptor(0x200, 0x220, 0x300, 1, 2, 2, 2, 0));
  EXPECT_EQ(run(sim, 0x100, 7), loongrisc::EngineState::Busy);
  EXPECT_EQ(readWord(sim.sram(), 0x30C), 0U);
  sim.device().tick();
  const auto status = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0xFFFF20F4U,
                            loongrisc::BusSize::Word, false, 0});
  EXPECT_EQ(status.data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(readWord(sim.sram(), 0x300), 19U);
  EXPECT_EQ(readWord(sim.sram(), 0x304), 22U);
  EXPECT_EQ(readWord(sim.sram(), 0x308), 43U);
  EXPECT_EQ(readWord(sim.sram(), 0x30C), 50U);
}

TEST(MatrixEngine, SupportsZeroPointBatchStrideAndRequant) {
  loongrisc::Simulator sim(64 * 1024);
  writeByte(sim.sram(), 0x200, 2);
  writeByte(sim.sram(), 0x210, 4);
  writeByte(sim.sram(), 0x220, 3);
  writeByte(sim.sram(), 0x230, 5);
  putDescriptor(
      sim.sram(), 0x100,
      descriptor(0x200, 0x220, 0x300, 2, 1, 1, 1, 1, 16, 16, 8, 1, 1, 0));
  EXPECT_EQ(run(sim, 0x100, 2), loongrisc::EngineState::Done);
  EXPECT_EQ(readByte(sim.sram(), 0x300), 3);  // (2-1)*3
  EXPECT_EQ(readByte(sim.sram(), 0x308), 15); // (4-1)*5
}

TEST(MatrixEngine, RejectsOverlapBeforeWriting) {
  loongrisc::Simulator sim(64 * 1024);
  writeByte(sim.sram(), 0x200, 9);
  putDescriptor(sim.sram(), 0x100,
                descriptor(0x200, 0x220, 0x200, 1, 1, 1, 1, 0));
  EXPECT_EQ(run(sim, 0x100, 0), loongrisc::EngineState::Error);
  EXPECT_EQ(error(sim),
            static_cast<std::uint32_t>(loongrisc::EngineError::Overlap));
  EXPECT_EQ(readByte(sim.sram(), 0x200), 9);
}
} // namespace matrix
