#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "capi/loongrisc_sim.h"
#include "cmodel/cmodel.h"
#include "functional/device.h"
#include "functional/device_sram.h"
#include "functional/functional_model.h"
#include "functional/host_memory.h"
#include "functional/system_bus.h"
#include "image/program_image.h"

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

loongrisc::FunctionalModel makeSim(const std::vector<std::uint32_t>& program) {
  loongrisc::FunctionalModel sim(64 * 1024);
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

TEST(CoreIsa, SignedUnsignedBranchesAndShiftEdges) {
  auto sim = makeSim({
      encodeI(0x01, 0, 1, 0xFFFE),
      encodeI(0x01, 0, 2, 1),
      encodeR(0x00, 1, 2, 3, 0x08), // slt r3, -2, 1
      encodeR(0x00, 1, 2, 4, 0x09), // sltu r4, -2, 1
      encodeR(0x00, 1, 2, 5, 0x07), // sra r5, r1, r2
      encodeR(0x00, 1, 2, 6, 0x06), // srl r6, r1, r2
      encodeI(0x09, 1, 1, 1),       // beq skip
      encodeI(0x01, 0, 7, 99),
      encodeI(0x0A, 1, 2, 1), // bne skip
      encodeI(0x01, 0, 8, 99),
      encodeI(0x0B, 1, 2, 1), // blt skip
      encodeI(0x01, 0, 8, 99),
      encodeI(0x0C, 1, 1, 1), // ble equal skip
      encodeI(0x01, 0, 8, 99),
      encodeI(0x2C, 1, 2, 1), // bltu not taken
      encodeI(0x01, 0, 8, 99),
      encodeI(0x2D, 2, 1, 1), // bleu skip
      encodeI(0x01, 0, 8, 55),
      encodeI(0x01, 0, 9, 7),
      halt(),
  });
  sim.run(32);
  EXPECT_EQ(sim.state().readReg(3), 1U);
  EXPECT_EQ(sim.state().readReg(4), 0U);
  EXPECT_EQ(sim.state().readReg(5), 0xFFFFFFFFU);
  EXPECT_EQ(sim.state().readReg(6), 0x7FFFFFFFU);
  EXPECT_EQ(sim.state().readReg(7), 0U);
  EXPECT_EQ(sim.state().readReg(8), 99U);
  EXPECT_EQ(sim.state().readReg(9), 7U);
}

TEST(CoreIsa, ReportsEachFaultCause) {
  auto storeMisaligned =
      makeSim({encodeI(0x01, 0, 1, 2), encodeI(0x01, 0, 2, 5),
               encodeI(0x07, 1, 2, 0), halt()});
  storeMisaligned.run(4);
  EXPECT_EQ(storeMisaligned.state().faultCause,
            loongrisc::FaultCause::StoreMisaligned);
  EXPECT_EQ(storeMisaligned.state().faultAddress, 2U);

  auto storeAccess = makeSim({encodeI(0x01, 0, 1, 256), encodeI(0x05, 0, 2, 1),
                              encodeI(0x07, 2, 1, 0), halt()});
  storeAccess.run(4);
  EXPECT_EQ(storeAccess.state().faultCause,
            loongrisc::FaultCause::StoreAccessFault);

  auto ecall = makeSim({encodeR(0x0F, 0, 0, 0, 0x01)});
  ecall.step();
  EXPECT_EQ(ecall.state().faultCause, loongrisc::FaultCause::EnvCall);

  auto ebreak = makeSim({encodeR(0x0F, 0, 0, 0, 0x02)});
  ebreak.step();
  EXPECT_EQ(ebreak.state().faultCause, loongrisc::FaultCause::Breakpoint);

  auto jumpMisaligned =
      makeSim({encodeI(0x01, 0, 1, 3), encodeR(0x08, 1, 0, 0, 0x01)});
  jumpMisaligned.run(4);
  EXPECT_EQ(jumpMisaligned.state().faultCause,
            loongrisc::FaultCause::InstructionMisaligned);
  EXPECT_EQ(jumpMisaligned.state().faultAddress, 3U);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::Device device(sram, dram);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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

TEST(DmaEngine, RejectsBadConfigAndBounds) {
  loongrisc::FunctionalModel sim(64 * 1024);
  auto clear = [&] { writeWord(sim.bus(), 0xFFFF10F0U, 2U); };
  auto status = [&] { return readWord(sim.bus(), 0xFFFF10F4U).data; };
  auto lastError = [&] { return readWord(sim.bus(), 0xFFFF0010U).data; };
  auto engineError = [&] { return readWord(sim.bus(), 0xFFFF10F8U).data; };
  auto expectError = [&](std::uint32_t host, std::uint32_t sramAddr,
                         std::uint32_t count, std::uint32_t direction,
                         loongrisc::EngineError error) {
    clear();
    configureDma(sim.bus(), host, sramAddr, count, direction, 0U);
    EXPECT_EQ(status(),
              static_cast<std::uint32_t>(loongrisc::EngineState::Error));
    EXPECT_EQ(engineError(), static_cast<std::uint32_t>(error));
  };
  expectError(0, 0, 0, 0, loongrisc::EngineError::BadConfig);
  expectError(0, 0, 4, 3, loongrisc::EngineError::BadConfig);
  expectError(64 * 1024 - 4, 0, 8, 0, loongrisc::EngineError::HostOutOfBounds);
  expectError(0, 64 * 1024 - 4, 8, 0, loongrisc::EngineError::SramOutOfBounds);
  expectError(0, 0x12, 8, 0, loongrisc::EngineError::Misaligned);
  EXPECT_EQ(lastError(), 4U | (1U << 8U));
}
} // namespace dma

namespace scalar {
namespace {
std::uint32_t encodeI(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint16_t imm) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm;
}
std::uint32_t encodeR(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint8_t rd, std::uint8_t funct) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) |
         (static_cast<std::uint32_t>(rd) << 11U) | funct;
}
std::uint32_t addi(std::uint8_t rt, std::uint8_t rs, std::uint16_t imm) {
  return encodeI(0x01, rs, rt, imm);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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

void launchScalar(loongrisc::FunctionalModel& sim,
                  const std::vector<std::uint32_t>& program) {
  for (std::uint32_t index = 0; index < program.size(); ++index) {
    ASSERT_EQ(sim.sram().writeWord(index * 4U, program[index]),
              loongrisc::SramStatus::Ok);
  }
  writeWord(sim.bus(), 0xFFFF4000U, 0);
  writeWord(sim.bus(), 0xFFFF4004U, 0x200);
  writeWord(sim.bus(), 0xFFFF4018U, 0);
  writeWord(sim.bus(), 0xFFFF401CU,
            static_cast<std::uint32_t>(program.size() * 4U));
  writeWord(sim.bus(), 0xFFFF40F0U, 1);
  for (std::size_t step = 0; step < 64; ++step) {
    sim.device().tick();
  }
}

TEST(ScalarCore, CompareBranchHalfAndBreakpoint) {
  loongrisc::FunctionalModel sim(64 * 1024);
  const std::vector<std::uint32_t> program = {
      addi(1, 0, 0xFFFE),          // r1 = -2
      encodeI(0x27, 1, 2, 0xFFFF), // slti r2, r1, -1
      encodeI(0x28, 1, 3, 0xFFFF), // sltiu r3, r1, -1
      encodeR(0x00, 2, 3, 1, 0x00),
      encodeI(0x2E, 0, 4, 0), // auipc r4, 0 at pc 16
      addi(5, 0, 16),
      encodeR(0x00, 4, 5, 4, 0x04),
      encodeR(0x00, 1, 4, 1, 0x03),
      addi(6, 0, 0xAB),
      encodeI(0x26, 0, 6, 0x100), // sh
      encodeI(0x23, 0, 7, 0x100), // lh
      encodeI(0x24, 0, 8, 0x100), // lhu
      encodeR(0x00, 8, 7, 8, 0x04),
      encodeR(0x00, 1, 8, 1, 0x03),
      encodeI(0x0B, 0, 2, 1), // blt r0, r2, +1
      addi(1, 0, 0),
      encodeI(0x0C, 2, 3, 1), // ble
      addi(1, 0, 0),
      encodeI(0x2C, 0, 2, 1), // bltu
      addi(1, 0, 0),
      encodeI(0x2D, 2, 3, 1), // bleu
      addi(1, 0, 0),
      halt(),
  };
  launchScalar(sim, program);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF40F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF4020U).data, 2U);
  std::uint32_t stored = 0;
  EXPECT_EQ(sim.sram().readWord(0x100, &stored), loongrisc::SramStatus::Ok);
  EXPECT_EQ(stored & 0xFFFFU, 0xABU);

  loongrisc::FunctionalModel breakpoint(64 * 1024);
  launchScalar(breakpoint, {(0x0FU << 26U) | 0x02U});
  EXPECT_EQ(readWord(breakpoint.bus(), 0xFFFF40F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(breakpoint.bus(), 0xFFFF40F8U).data, 9U);
  EXPECT_EQ(readWord(breakpoint.bus(), 0xFFFF4024U).data, 0U);
  EXPECT_EQ(readWord(breakpoint.bus(), 0xFFFF4028U).data, 9U);
  EXPECT_EQ(readWord(breakpoint.bus(), 0xFFFF402CU).data, 0U);
  EXPECT_EQ(readWord(breakpoint.bus(), 0xFFFF0010U).data, 9U | (4U << 8U));
}

TEST(ScalarCore, FaultDiagnosticsMapEngineErrors) {
  loongrisc::FunctionalModel mmio(64 * 1024);
  launchScalar(mmio,
               {encodeI(0x05, 0, 2, 0xFFFF), encodeI(0x06, 2, 1, 0), halt()});
  EXPECT_EQ(readWord(mmio.bus(), 0xFFFF40F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(mmio.bus(), 0xFFFF40F8U).data, 10U);
  EXPECT_EQ(readWord(mmio.bus(), 0xFFFF4024U).data, 4U);
  EXPECT_EQ(readWord(mmio.bus(), 0xFFFF4028U).data, 5U);
  EXPECT_EQ(readWord(mmio.bus(), 0xFFFF402CU).data, 0xFFFF0000U);
  EXPECT_EQ(readWord(mmio.bus(), 0xFFFF0010U).data, 10U | (4U << 8U));

  loongrisc::FunctionalModel misaligned(64 * 1024);
  launchScalar(misaligned, {addi(2, 0, 2), encodeI(0x06, 2, 1, 0), halt()});
  EXPECT_EQ(readWord(misaligned.bus(), 0xFFFF40F8U).data, 4U);
  EXPECT_EQ(readWord(misaligned.bus(), 0xFFFF4024U).data, 4U);
  EXPECT_EQ(readWord(misaligned.bus(), 0xFFFF4028U).data, 4U);
  EXPECT_EQ(readWord(misaligned.bus(), 0xFFFF402CU).data, 2U);

  loongrisc::FunctionalModel highReg(64 * 1024);
  launchScalar(highReg, {encodeI(0x01, 0, 16, 1), halt()});
  EXPECT_EQ(readWord(highReg.bus(), 0xFFFF40F8U).data, 5U);
  EXPECT_EQ(readWord(highReg.bus(), 0xFFFF4024U).data, 0U);
  EXPECT_EQ(readWord(highReg.bus(), 0xFFFF4028U).data, 1U);
}

TEST(ScalarCore, HostConfigurationRejectedWhileScalarBusy) {
  loongrisc::FunctionalModel sim(64 * 1024);
  const std::vector<std::uint32_t> program = {
      addi(1, 0, 1), addi(1, 1, 1), addi(1, 1, 1), addi(1, 1, 1),
      addi(1, 1, 1), addi(1, 1, 1), addi(1, 1, 1), halt()};
  for (std::uint32_t index = 0; index < program.size(); ++index) {
    ASSERT_EQ(sim.sram().writeWord(index * 4U, program[index]),
              loongrisc::SramStatus::Ok);
  }
  writeWord(sim.bus(), 0xFFFF4000U, 0);
  writeWord(sim.bus(), 0xFFFF4004U, 0x200);
  writeWord(sim.bus(), 0xFFFF4018U, 0);
  writeWord(sim.bus(), 0xFFFF401CU,
            static_cast<std::uint32_t>(program.size() * 4U));
  writeWord(sim.bus(), 0xFFFF40F0U, 1);

  writeWord(sim.bus(), 0xFFFF2000U, 0x400); // matrix DESC_ADDR rejected
  writeWord(sim.bus(), 0xFFFF3000U, 0x500); // vector DESC_ADDR rejected
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF2000U).data, 0U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF3000U).data, 0U);
  writeWord(sim.bus(), 0xFFFF20F0U, 1);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF20F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF20F8U).data,
            static_cast<std::uint32_t>(loongrisc::EngineError::Ownership));
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF0010U).data, 8U | (2U << 8U));
  for (std::size_t step = 0; step < 32; ++step) {
    sim.device().tick();
  }
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF40F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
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

loongrisc::EngineState run(loongrisc::FunctionalModel& sim, std::uint32_t desc,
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

std::uint32_t error(loongrisc::FunctionalModel& sim) {
  return sim.bus()
      .access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                    0xFFFF30F8U, loongrisc::BusSize::Word,
                                    false, 0})
      .data;
}
} // namespace

TEST(VectorEngine, ReluInt8AdvancesOneElementAndAllowsInPlace) {
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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

TEST(VectorEngine, RejectsBadDescriptorFieldsAndMisaligned) {
  loongrisc::FunctionalModel sim(64 * 1024);
  writeByte(sim.sram(), 0x200, 7);
  auto clear = [&] {
    sim.bus().access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                           0xFFFF30F0U,
                                           loongrisc::BusSize::Word, true, 2U});
  };
  auto expectError = [&](std::uint32_t descAddr,
                         const std::array<std::uint32_t, 16>& words,
                         loongrisc::EngineError expected) {
    clear();
    putDescriptor(sim.sram(), descAddr, words);
    EXPECT_EQ(run(sim, descAddr, 0), loongrisc::EngineState::Error);
    EXPECT_EQ(error(sim), static_cast<std::uint32_t>(expected));
  };
  const auto good = descriptor(0x200, 0, 0x300, 1, 0, 0);
  auto bad = good;
  bad[0] = 0;
  expectError(0x100, bad, loongrisc::EngineError::BadDescriptor);
  bad = good;
  bad[2] = 1;
  expectError(0x100, bad, loongrisc::EngineError::BadDescriptor);
  bad = good;
  bad[13] = 1;
  expectError(0x100, bad, loongrisc::EngineError::BadDescriptor);
  bad = good;
  bad[7] = 0;
  expectError(0x100, bad, loongrisc::EngineError::BadConfig);
  bad = good;
  bad[9] = 5;
  expectError(0x100, bad, loongrisc::EngineError::BadConfig);
  bad = good;
  bad[9] = 4;
  expectError(0x100, bad, loongrisc::EngineError::Unsupported);
  clear();
  putDescriptor(sim.sram(), 0x104, good);
  EXPECT_EQ(run(sim, 0x104, 0), loongrisc::EngineState::Error);
  EXPECT_EQ(error(sim),
            static_cast<std::uint32_t>(loongrisc::EngineError::Misaligned));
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

loongrisc::EngineState run(loongrisc::FunctionalModel& sim, std::uint32_t desc,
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

std::uint32_t error(loongrisc::FunctionalModel& sim) {
  return sim.bus()
      .access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                    0xFFFF20F8U, loongrisc::BusSize::Word,
                                    false, 0})
      .data;
}
} // namespace

TEST(MatrixEngine, Int32BmmMatchesReferenceOneMacPerTick) {
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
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
  loongrisc::FunctionalModel sim(64 * 1024);
  writeByte(sim.sram(), 0x200, 9);
  putDescriptor(sim.sram(), 0x100,
                descriptor(0x200, 0x220, 0x200, 1, 1, 1, 1, 0));
  EXPECT_EQ(run(sim, 0x100, 0), loongrisc::EngineState::Error);
  EXPECT_EQ(error(sim),
            static_cast<std::uint32_t>(loongrisc::EngineError::Overlap));
  EXPECT_EQ(readByte(sim.sram(), 0x200), 9);
}

TEST(MatrixEngine, RejectsBadDescriptorFieldsAndMisaligned) {
  loongrisc::FunctionalModel sim(64 * 1024);
  auto clear = [&] {
    sim.bus().access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                           0xFFFF20F0U,
                                           loongrisc::BusSize::Word, true, 2U});
  };
  auto expectError = [&](std::uint32_t descAddr,
                         const std::array<std::uint32_t, 20>& words,
                         loongrisc::EngineError expected) {
    clear();
    putDescriptor(sim.sram(), descAddr, words);
    EXPECT_EQ(run(sim, descAddr, 0), loongrisc::EngineState::Error);
    EXPECT_EQ(error(sim), static_cast<std::uint32_t>(expected));
  };
  const auto good = descriptor(0x200, 0x210, 0x300, 1, 1, 1, 1, 0);
  auto bad = good;
  bad[0] = 0;
  expectError(0x100, bad, loongrisc::EngineError::BadDescriptor);
  bad = good;
  bad[2] = 2;
  expectError(0x100, bad, loongrisc::EngineError::BadDescriptor);
  bad = good;
  bad[3] = 16;
  expectError(0x100, bad, loongrisc::EngineError::BadDescriptor);
  bad = good;
  bad[8] = 0;
  expectError(0x100, bad, loongrisc::EngineError::BadConfig);
  bad = good;
  bad[14] = 2;
  expectError(0x100, bad, loongrisc::EngineError::BadConfig);
  clear();
  putDescriptor(sim.sram(), 0x104, good);
  EXPECT_EQ(run(sim, 0x104, 0), loongrisc::EngineState::Error);
  EXPECT_EQ(error(sim),
            static_cast<std::uint32_t>(loongrisc::EngineError::Misaligned));
}
} // namespace matrix

namespace image {
namespace {
void append16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
}
void append32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
  bytes.push_back(static_cast<std::uint8_t>(value >> 16U));
  bytes.push_back(static_cast<std::uint8_t>(value >> 24U));
}
std::vector<std::uint8_t>
wordsToBytes(const std::vector<std::uint32_t>& words) {
  std::vector<std::uint8_t> bytes;
  for (std::uint32_t word : words) {
    append32(bytes, word);
  }
  return bytes;
}
std::vector<std::uint8_t> elf32(std::uint32_t vaddr,
                                const std::vector<std::uint8_t>& payload,
                                std::uint32_t memsz, std::uint32_t entry) {
  std::vector<std::uint8_t> file(16, 0);
  file[0] = 0x7F;
  file[1] = 'E';
  file[2] = 'L';
  file[3] = 'F';
  file[4] = 1;
  file[5] = 1;
  file[6] = 1;
  append16(file, 2);
  append16(file, 0);
  append32(file, 1);
  append32(file, entry);
  append32(file, 52);
  append32(file, 0);
  append32(file, 0);
  append16(file, 52);
  append16(file, 32);
  append16(file, 1);
  append16(file, 0);
  append16(file, 0);
  append16(file, 0);
  append32(file, 1);
  append32(file, 84);
  append32(file, vaddr);
  append32(file, vaddr);
  append32(file, static_cast<std::uint32_t>(payload.size()));
  append32(file, memsz);
  append32(file, 5);
  append32(file, 4);
  file.insert(file.end(), payload.begin(), payload.end());
  return file;
}
const std::uint32_t kAddi7 = (0x01U << 26U) | (1U << 16U) | 7U;
const std::uint32_t kHalt = (0x0FU << 26U) | 0x03U;
} // namespace

TEST(ProgramImage, RawBinLoadsAtRequestedEntry) {
  loongrisc::ImageLoadOptions options;
  options.rawBase = 0x20;
  options.baseSet = true;
  const auto image =
      loongrisc::decodeProgramImage(wordsToBytes({kAddi7, kHalt}), options);
  loongrisc::FunctionalModel sim(64 * 1024);
  ASSERT_TRUE(sim.loadImage(image));
  sim.run(4);
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  EXPECT_EQ(sim.state().pc, 0x28U);
  EXPECT_EQ(sim.state().readReg(1), 7U);
}

TEST(ProgramImage, Elf32LoadsSegmentAndZerosBss) {
  const std::vector<std::uint8_t> payload = wordsToBytes({kAddi7, kHalt});
  const auto file = elf32(
      0x100, payload, static_cast<std::uint32_t>(payload.size() + 4U), 0x100);
  const auto image =
      loongrisc::decodeProgramImage(file, loongrisc::ImageLoadOptions{});
  loongrisc::FunctionalModel sim(64 * 1024);
  ASSERT_TRUE(sim.loadImage(image));
  sim.run(4);
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  EXPECT_EQ(sim.state().readReg(1), 7U);
  const loongrisc::BusResponse tail = sim.bus().access(
      loongrisc::BusRequest{loongrisc::SystemBus::kCoreData, 0x108,
                            loongrisc::BusSize::Word, false, 0});
  EXPECT_EQ(tail.status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(tail.data, 0U);
}

TEST(ProgramImage, RejectsElf64AndRelocation) {
  std::vector<std::uint8_t> elf64 = {0x7F, 'E', 'L', 'F', 2, 1, 1};
  EXPECT_THROW(loongrisc::decodeProgramImage(elf64, {}), std::invalid_argument);
  loongrisc::ImageLoadOptions moved;
  moved.baseSet = true;
  moved.rawBase = 0x1000;
  const auto elf = elf32(0x100, wordsToBytes({kHalt}), 4, 0x100);
  EXPECT_THROW(loongrisc::decodeProgramImage(elf, moved),
               std::invalid_argument);
}
} // namespace image

namespace cli {
TEST(Cli, RunsRawBinAndRejectsMissingImage) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "loongrisc_sim_cli_ut.bin";
  {
    std::ofstream out(path, std::ios::binary);
    const std::uint32_t words[] = {(0x01U << 26U) | (1U << 16U) | 7U,
                                   (0x0FU << 26U) | 0x03U};
    out.write(reinterpret_cast<const char*>(words), sizeof(words));
  }
  const std::string prefix = std::string("\"") + LOONGRISC_SIM_PATH + "\" ";
  const std::string mute = " > /dev/null 2>&1";
  EXPECT_EQ(
      std::system(
          (prefix + "\"" + path.string() + "\" --steps 100" + mute).c_str()),
      0);
  EXPECT_NE(std::system((prefix + "\"" + path.string() +
                         "_missing.bin\" --steps 100" + mute)
                            .c_str()),
            0);
  std::filesystem::remove(path);
}
} // namespace cli

namespace capi {
TEST(Capi, RunsHostProgramAndReportsState) {
  lrSim* sim = lrSimCreate(nullptr);
  ASSERT_NE(sim, nullptr);
  EXPECT_EQ(lrSimDramBytes(sim), 16U * 1024U * 1024U);
  EXPECT_EQ(lrSimSramBytes(sim), 64U * 1024U);

  const std::uint32_t program[] = {(0x01U << 26U) | (1U << 16U) | 7U,
                                   (0x0FU << 26U) | 0x03U};
  ASSERT_EQ(lrSimLoadWords(sim, program, 2U, 0U), LR_SIM_OK);
  EXPECT_EQ(lrSimRun(sim, 16U, 0), LR_SIM_OK);

  lrSimState state{};
  ASSERT_EQ(lrSimGetState(sim, &state), LR_SIM_OK);
  EXPECT_EQ(state.status, LR_SIM_CORE_HALTED);
  EXPECT_EQ(state.pc, 8U);
  EXPECT_EQ(state.registers[1], 7U);
  EXPECT_EQ(state.fault_cause, LR_SIM_FAULT_NONE);
  EXPECT_EQ(lrSimRun(sim, 1U, 0), LR_SIM_OK);
  lrSimDestroy(sim);
}

TEST(Capi, LoadsRawImageWithEntryOption) {
  const std::uint32_t words[] = {(0x01U << 26U) | (1U << 16U) | 9U,
                                 (0x0FU << 26U) | 0x03U};
  lrSim* sim = lrSimCreate(nullptr);
  ASSERT_NE(sim, nullptr);
  lrSimImageOptions options{};
  options.raw_base = 0x40U;
  options.flags = LR_SIM_IMAGE_RAW_BASE;
  ASSERT_EQ(lrSimLoadImage(sim, words,
                           static_cast<std::uint32_t>(sizeof(words)), &options),
            LR_SIM_OK);
  EXPECT_EQ(lrSimRun(sim, 16U, 0), LR_SIM_OK);
  std::uint32_t value = 0;
  ASSERT_EQ(lrSimGetRegister(sim, 1U, &value), LR_SIM_OK);
  EXPECT_EQ(value, 9U);
  lrSimDestroy(sim);
}

TEST(Capi, DrivesDeviceThroughMmioAndDmaHelpers) {
  lrSim* sim = lrSimCreate(nullptr);
  ASSERT_NE(sim, nullptr);
  std::uint32_t id = 0;
  ASSERT_EQ(lrSimMmioRead32(sim, 0xFFFF0000U, &id), LR_SIM_OK);
  EXPECT_EQ(id, 0x4C524143U);

  const std::uint32_t words[] = {0x11223344U, 0x55667788U};
  ASSERT_EQ(lrSimWriteDram(sim, 0x200U, words, sizeof(words)), LR_SIM_OK);
  ASSERT_EQ(lrSimDmaCopyToSram(sim, 0x200U, 0x40U, 8U), LR_SIM_OK);
  std::uint32_t copied = 0;
  ASSERT_EQ(lrSimReadSram32(sim, 0x44U, &copied), LR_SIM_OK);
  EXPECT_EQ(copied, 0x55667788U);

  ASSERT_EQ(lrSimDmaCopyFromSram(sim, 0x40U, 0x300U, 4U), LR_SIM_OK);
  ASSERT_EQ(lrSimReadDram32(sim, 0x300U, &copied), LR_SIM_OK);
  EXPECT_EQ(copied, 0x11223344U);

  ASSERT_EQ(lrSimDmaFillSram(sim, 0x80U, 0xAABBCCDDU, 4U), LR_SIM_OK);
  ASSERT_EQ(lrSimReadSram32(sim, 0x80U, &copied), LR_SIM_OK);
  EXPECT_EQ(copied, 0xAABBCCDDU);
  EXPECT_EQ(lrSimDmaCopyToSram(sim, 0x200U, 0x40U, 2U),
            LR_SIM_ERROR_INVALID_ARGUMENT);
  EXPECT_EQ(lrSimReadSram32(sim, 0x42U, &copied), LR_SIM_ERROR_MISALIGNED);
  lrSimDestroy(sim);
}

TEST(Capi, LaunchesScalarKernelFromTestHarness) {
  lrSim* sim = lrSimCreate(nullptr);
  ASSERT_NE(sim, nullptr);
  const std::uint32_t kernel[] = {(0x01U << 26U) | (1U << 16U) | 7U,
                                  (0x0FU << 26U) | 0x03U};
  ASSERT_EQ(lrSimWriteSram(sim, 0U, kernel, sizeof(kernel)), LR_SIM_OK);
  ASSERT_EQ(lrSimMmioWrite32(sim, 0xFFFF4000U, 0U), LR_SIM_OK);
  ASSERT_EQ(lrSimMmioWrite32(sim, 0xFFFF4004U, 0x100U), LR_SIM_OK);
  ASSERT_EQ(lrSimMmioWrite32(sim, 0xFFFF4018U, 0U), LR_SIM_OK);
  ASSERT_EQ(lrSimMmioWrite32(sim, 0xFFFF401CU, 8U), LR_SIM_OK);
  ASSERT_EQ(lrSimMmioWrite32(sim, 0xFFFF40F0U, 1U), LR_SIM_OK);
  std::uint32_t owner = 0;
  ASSERT_EQ(lrSimMmioRead32(sim, 0xFFFF0018U, &owner), LR_SIM_OK);
  EXPECT_EQ(owner, 1U);
  ASSERT_EQ(lrSimTick(sim, 2U), LR_SIM_OK);
  std::uint32_t status = 0;
  ASSERT_EQ(lrSimMmioRead32(sim, 0xFFFF40F4U, &status), LR_SIM_OK);
  EXPECT_EQ(status, static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  std::uint32_t exitCode = 0;
  ASSERT_EQ(lrSimMmioRead32(sim, 0xFFFF4020U, &exitCode), LR_SIM_OK);
  EXPECT_EQ(exitCode, 7U);
  lrSimDestroy(sim);
}

TEST(Capi, ReportsFaultAndValidatesArguments) {
  lrSim* sim = lrSimCreate(nullptr);
  ASSERT_NE(sim, nullptr);
  const std::uint32_t illegal = 0xFFFFFFFFU;
  ASSERT_EQ(lrSimLoadWords(sim, &illegal, 1U, 0U), LR_SIM_OK);
  EXPECT_EQ(lrSimRun(sim, 16U, 0), LR_SIM_ERROR_CORE_FAULT);
  lrSimState state{};
  ASSERT_EQ(lrSimGetState(sim, &state), LR_SIM_OK);
  EXPECT_EQ(state.status, LR_SIM_CORE_FAULT);
  EXPECT_EQ(state.fault_cause, LR_SIM_FAULT_ILLEGAL_INSTRUCTION);
  EXPECT_EQ(state.fault_pc, 0U);

  std::uint32_t value = 0;
  EXPECT_EQ(lrSimReadDram32(sim, 1U, &value), LR_SIM_ERROR_MISALIGNED);
  EXPECT_EQ(lrSimReadDram32(sim, 0xFFFFFFFCU, &value),
            LR_SIM_ERROR_OUT_OF_RANGE);
  EXPECT_EQ(lrSimReadSram32(sim, 64U * 1024U, &value),
            LR_SIM_ERROR_OUT_OF_RANGE);
  EXPECT_EQ(lrSimGetRegister(sim, 32U, &value), LR_SIM_ERROR_INVALID_ARGUMENT);
  EXPECT_EQ(lrSimGetState(nullptr, &state), LR_SIM_ERROR_INVALID_ARGUMENT);
  lrSimDestroy(sim);
  lrSimDestroy(nullptr);
}

TEST(Capi, CreatesCustomSizesAndRejectsInvalidConfig) {
  lrSimConfig config{};
  config.dram_bytes = 128U * 1024U;
  config.sram_bytes = 16U * 1024U;
  lrSim* sim = lrSimCreate(&config);
  ASSERT_NE(sim, nullptr);
  EXPECT_EQ(lrSimDramBytes(sim), 128U * 1024U);
  EXPECT_EQ(lrSimSramBytes(sim), 16U * 1024U);
  lrSimDestroy(sim);

  config.dram_bytes = 1024U;
  EXPECT_EQ(lrSimCreate(&config), nullptr);
  config.dram_bytes = 0U;
  config.sram_bytes = 1024U;
  EXPECT_EQ(lrSimCreate(&config), nullptr);
}

} // namespace capi

namespace cmodel {
namespace {
std::uint32_t encodeI(std::uint8_t opcode, std::uint8_t rs, std::uint8_t rt,
                      std::uint16_t imm) {
  return (static_cast<std::uint32_t>(opcode) << 26U) |
         (static_cast<std::uint32_t>(rs) << 21U) |
         (static_cast<std::uint32_t>(rt) << 16U) | imm;
}
std::uint32_t halt() {
  return (0x0FU << 26U) | 0x03U;
}
loongrisc::BusResponse writeBus(loongrisc::Simulator& sim, std::uint32_t addr,
                                std::uint32_t value) {
  return sim.bus().access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                                addr, loongrisc::BusSize::Word,
                                                true, value});
}
loongrisc::BusResponse readBus(loongrisc::Simulator& sim, std::uint32_t addr) {
  return sim.bus().access(loongrisc::BusRequest{loongrisc::SystemBus::kCoreData,
                                                addr, loongrisc::BusSize::Word,
                                                false, 0});
}
} // namespace

TEST(Simulator, HostPipelineCyclesFollowStageAndMemoryLatency) {
  loongrisc::Simulator sim(64 * 1024);
  loongrisc::SimulatorConfig config;
  config.executeCycles = 1;
  config.dramReadLatency = 4;
  config.dramWriteLatency = 2;
  config.mmioLatency = 2;
  sim.setConfig(config);
  ASSERT_TRUE(sim.dram().store(16U, 4U, 0x1234U));
  ASSERT_TRUE(
      sim.loadProgramWords({encodeI(0x01, 0, 1, 16), encodeI(0x06, 1, 2, 0),
                            encodeI(0x07, 1, 2, 4), halt()},
                           0U));
  ASSERT_TRUE(sim.runUntilHalt(1000U));
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  EXPECT_EQ(sim.state().pc, 16U);
  EXPECT_EQ(sim.state().readReg(1), 16U);
  EXPECT_EQ(sim.state().readReg(2), 0x1234U);
  std::uint32_t stored = 0;
  ASSERT_TRUE(sim.dram().load(20U, 4U, &stored));
  EXPECT_EQ(stored, 0x1234U);

  const loongrisc::SimulatorStats& stats = sim.stats();
  EXPECT_EQ(stats.cycles, 26U);
  EXPECT_EQ(stats.instructionsRetired, 4U);
  EXPECT_EQ(stats.hostFetchCycles, 16U);
  EXPECT_EQ(stats.hostExecuteCycles, 4U);
  EXPECT_EQ(stats.hostMemoryCycles, 6U);
  EXPECT_EQ(stats.hostMmioCycles, 0U);
  EXPECT_EQ(stats.hostStallCycles, 0U);
  EXPECT_EQ(stats.busContentionCycles, 0U);
}

TEST(Simulator, MmioUsesSeparateTargetLatency) {
  loongrisc::Simulator sim(64 * 1024);
  loongrisc::SimulatorConfig config;
  config.executeCycles = 1;
  config.dramReadLatency = 4;
  config.mmioLatency = 2;
  sim.setConfig(config);
  ASSERT_TRUE(sim.loadProgramWords(
      {encodeI(0x05, 0, 1, 0xFFFF), encodeI(0x06, 1, 2, 0), halt()}, 0U));
  ASSERT_TRUE(sim.runUntilHalt(1000U));
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  EXPECT_EQ(sim.state().readReg(2), 0x4C524143U);
  const loongrisc::SimulatorStats& stats = sim.stats();
  EXPECT_EQ(stats.cycles, 17U);
  EXPECT_EQ(stats.instructionsRetired, 3U);
  EXPECT_EQ(stats.hostFetchCycles, 12U);
  EXPECT_EQ(stats.hostExecuteCycles, 3U);
  EXPECT_EQ(stats.hostMemoryCycles, 0U);
  EXPECT_EQ(stats.hostMmioCycles, 2U);
  EXPECT_EQ(stats.hostStallCycles, 0U);
}

TEST(Simulator, DmaFsmUsesStartDramAndSramPhases) {
  loongrisc::Simulator fill(64 * 1024);
  loongrisc::SimulatorConfig config;
  config.engineStartCycles = 1;
  config.dmaBeatCycles = 2;
  config.dramReadLatency = 4;
  config.dramWriteLatency = 2;
  fill.setConfig(config);
  fill.state().status = loongrisc::CoreStatus::Halted;
  ASSERT_EQ(writeBus(fill, 0xFFFF1004U, 0x40U).status,
            loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(fill, 0xFFFF1008U, 8U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(fill, 0xFFFF100CU, 2U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(fill, 0xFFFF1010U, 0xAABBCCDDU).status,
            loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(fill, 0xFFFF10F0U, 1U).status, loongrisc::BusStatus::Ok);
  fill.runCycles(4U);
  EXPECT_EQ(readBus(fill, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Busy));
  fill.tick();
  EXPECT_EQ(readBus(fill, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(fill.stats().dmaBusyCycles, 5U);
  EXPECT_EQ(fill.stats().sramDmaCycles, 4U);
  EXPECT_EQ(fill.stats().sramPortCycles, 4U);
  std::uint32_t value = 0;
  ASSERT_EQ(fill.sram().readWord(0x44U, &value), loongrisc::SramStatus::Ok);
  EXPECT_EQ(value, 0xAABBCCDDU);

  loongrisc::Simulator h2d(64 * 1024);
  h2d.setConfig(config);
  h2d.state().status = loongrisc::CoreStatus::Halted;
  ASSERT_TRUE(h2d.dram().store(0x200U, 4U, 0x11223344U));
  ASSERT_EQ(writeBus(h2d, 0xFFFF1000U, 0x200U).status,
            loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(h2d, 0xFFFF1004U, 0x40U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(h2d, 0xFFFF1008U, 4U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(h2d, 0xFFFF100CU, 0U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(h2d, 0xFFFF10F0U, 1U).status, loongrisc::BusStatus::Ok);
  h2d.runCycles(6U);
  EXPECT_EQ(readBus(h2d, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Busy));
  h2d.tick();
  EXPECT_EQ(readBus(h2d, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(h2d.stats().dmaBusyCycles, 7U);
  EXPECT_EQ(h2d.stats().sramDmaCycles, 2U);
  ASSERT_EQ(h2d.sram().readWord(0x40U, &value), loongrisc::SramStatus::Ok);
  EXPECT_EQ(value, 0x11223344U);
}

TEST(Simulator, DmaH2dPaysDramLatencyPerWord) {
  loongrisc::Simulator sim(64 * 1024);
  loongrisc::SimulatorConfig config;
  config.engineStartCycles = 1;
  config.dmaBeatCycles = 2;
  config.dramReadLatency = 4;
  config.dramWriteLatency = 2;
  sim.setConfig(config);
  sim.state().status = loongrisc::CoreStatus::Halted;
  ASSERT_TRUE(sim.dram().store(0x200U, 4U, 0x11111111U));
  ASSERT_TRUE(sim.dram().store(0x204U, 4U, 0x22222222U));
  ASSERT_EQ(writeBus(sim, 0xFFFF1000U, 0x200U).status,
            loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF1004U, 0x40U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF1008U, 8U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF100CU, 0U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF10F0U, 1U).status, loongrisc::BusStatus::Ok);

  for (std::uint32_t i = 0; i < 32U; ++i) {
    sim.tick();
    if (readBus(sim, 0xFFFF10F4U).data ==
        static_cast<std::uint32_t>(loongrisc::EngineState::Done)) {
      break;
    }
  }
  EXPECT_EQ(readBus(sim, 0xFFFF10F4U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  // Start(1) + 每字 Dram(4) + Sram(2)，两个字 = 13。
  EXPECT_EQ(sim.stats().dmaBusyCycles, 13U);
  EXPECT_EQ(sim.stats().sramDmaCycles, 4U);
  std::uint32_t value = 0;
  ASSERT_EQ(sim.sram().readWord(0x40U, &value), loongrisc::SramStatus::Ok);
  EXPECT_EQ(value, 0x11111111U);
  ASSERT_EQ(sim.sram().readWord(0x44U, &value), loongrisc::SramStatus::Ok);
  EXPECT_EQ(value, 0x22222222U);
}

TEST(Simulator, DmaDramAccessStallsHostFetch) {
  loongrisc::Simulator sim(64 * 1024);
  loongrisc::SimulatorConfig config;
  config.executeCycles = 1;
  config.dramReadLatency = 4;
  config.dramWriteLatency = 2;
  config.engineStartCycles = 1;
  config.dmaBeatCycles = 100;
  sim.setConfig(config);
  ASSERT_TRUE(sim.dram().store(0x200U, 4U, 0x55667788U));
  ASSERT_EQ(writeBus(sim, 0xFFFF1000U, 0x200U).status,
            loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF1004U, 0x40U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF1008U, 4U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF100CU, 0U).status, loongrisc::BusStatus::Ok);
  ASSERT_EQ(writeBus(sim, 0xFFFF10F0U, 1U).status, loongrisc::BusStatus::Ok);
  // 先让 DMA 进入 DRAM 阶段，再开始 Host 取指。
  sim.runCycles(2U);
  sim.resetStats();
  ASSERT_TRUE(sim.loadProgramWords({encodeI(0x01, 0, 1, 7), halt()}, 0U));
  ASSERT_TRUE(sim.runUntilHalt(1000U));
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Halted);
  EXPECT_EQ(sim.state().readReg(1), 7U);

  const loongrisc::SimulatorStats& stats = sim.stats();
  EXPECT_EQ(stats.cycles, 13U);
  EXPECT_EQ(stats.instructionsRetired, 2U);
  EXPECT_EQ(stats.hostFetchCycles, 11U);
  EXPECT_EQ(stats.hostExecuteCycles, 2U);
  EXPECT_EQ(stats.hostStallCycles, 3U);
  EXPECT_EQ(stats.fetchStallCycles, 3U);
  EXPECT_EQ(stats.busContentionCycles, 3U);
  EXPECT_EQ(stats.dmaBusyCycles, 13U);
}

TEST(Simulator, FaultStopsAtExecuteStage) {
  loongrisc::Simulator sim(64 * 1024);
  loongrisc::SimulatorConfig config;
  config.executeCycles = 2;
  config.dramReadLatency = 3;
  sim.setConfig(config);
  ASSERT_TRUE(sim.loadProgramWords({0xFFFFFFFFU}, 0U));
  ASSERT_TRUE(sim.runUntilHalt(100U));
  EXPECT_EQ(sim.state().status, loongrisc::CoreStatus::Fault);
  EXPECT_EQ(sim.state().faultCause, loongrisc::FaultCause::IllegalInstruction);
  const loongrisc::SimulatorStats& stats = sim.stats();
  EXPECT_EQ(stats.cycles, 5U);
  EXPECT_EQ(stats.hostFetchCycles, 3U);
  EXPECT_EQ(stats.hostExecuteCycles, 2U);
  EXPECT_EQ(stats.instructionsRetired, 0U);
}
} // namespace cmodel
