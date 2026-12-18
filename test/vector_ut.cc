#include <array>
#include <cstdint>

#include "gtest/gtest.h"

#include "engine/executor.h"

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
