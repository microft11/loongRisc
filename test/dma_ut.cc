#include <cstdint>
#include <vector>

#include "gtest/gtest.h"

#include "engine/executor.h"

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
  writeWord(bus, 0xFFFF1014U, 1U);
}
} // namespace

TEST(DmaEngine, FillThenRoundTripOneWordPerTick) {
  loongrisc::Simulator sim(64 * 1024);
  ASSERT_EQ(writeWord(sim.bus(), 0x200, 0x89ABCDEFU).status,
            loongrisc::BusStatus::Ok);
  configureDma(sim.bus(), 0, 0x40, 8U, 2U, 0x11223344U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF1018U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Busy));
  sim.device().tick();
  std::uint32_t first = 0;
  std::uint32_t second = 1;
  EXPECT_EQ(sim.sram().readWord(0x40, &first), loongrisc::SramStatus::Ok);
  EXPECT_EQ(sim.sram().readWord(0x44, &second), loongrisc::SramStatus::Ok);
  EXPECT_EQ(first, 0x11223344U);
  EXPECT_EQ(second, 0U);
  writeWord(sim.bus(), 0xFFFF1014U, 1U);
  sim.device().tick();
  EXPECT_EQ(sim.sram().readWord(0x44, &second), loongrisc::SramStatus::Ok);
  EXPECT_EQ(second, 0x11223344U);
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF1018U).data,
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
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF1018U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(sim.bus(), 0xFFFF101CU).data,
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
      encodeI(0x07, 12, 6, 0x14),
      encodeI(0x06, 12, 7, 0x18),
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
