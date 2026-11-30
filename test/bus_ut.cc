#include "gtest/gtest.h"

#include "bus/system_bus.h"
#include "memory/host_memory.h"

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
