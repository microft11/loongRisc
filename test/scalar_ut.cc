#include <cstdint>
#include <vector>

#include "gtest/gtest.h"

#include "engine/executor.h"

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
