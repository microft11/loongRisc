#include <cstdint>
#include <vector>

#include "gtest/gtest.h"

#include "device/accelerator.h"
#include "engine/executor.h"
#include "memory/device_sram.h"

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
  EXPECT_EQ(writeWord(bus, 0xFFFF1014U, 1U).status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(readWord(bus, 0xFFFF1018U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Busy));
  EXPECT_EQ(writeWord(bus, 0xFFFF1000U, 99U).status, loongrisc::BusStatus::Ok);
  EXPECT_EQ(readWord(bus, 0xFFFF1000U).data, 0U);

  device.tick();
  EXPECT_EQ(readWord(bus, 0xFFFF1018U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  EXPECT_EQ(readWord(bus, 0xFFFF000CU).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Done));
  writeWord(bus, 0xFFFF1014U, 2U);
  EXPECT_EQ(readWord(bus, 0xFFFF1018U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Idle));

  writeWord(bus, 0xFFFF2040U, 0x5U);
  EXPECT_EQ(readWord(bus, 0xFFFF2044U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));
  EXPECT_EQ(readWord(bus, 0xFFFF2048U).data,
            static_cast<std::uint32_t>(loongrisc::EngineError::BadConfig));
  EXPECT_EQ(readWord(bus, 0xFFFF0010U).data, 1U | (2U << 8U));
  writeWord(bus, 0xFFFF2040U, 1U);
  EXPECT_EQ(readWord(bus, 0xFFFF2044U).data,
            static_cast<std::uint32_t>(loongrisc::EngineState::Error));

  writeWord(bus, 0xFFFF0014U, 1U);
  EXPECT_EQ(readWord(bus, 0xFFFF2044U).data,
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
