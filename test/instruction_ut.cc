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
