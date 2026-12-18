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
