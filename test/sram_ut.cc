#include "gtest/gtest.h"

#include "bus/system_bus.h"
#include "memory/device_sram.h"
#include "memory/host_memory.h"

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
