#include <cstdint>
#include <iostream>
#include <vector>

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
} // namespace

int main() {
  using namespace loongrisc;
  Simulator sim(64 * 1024);
  const std::vector<std::uint32_t> program = {
      encodeI(0x01, 0, 1, 5),       encodeI(0x01, 0, 2, 7),
      encodeR(0x00, 1, 2, 3, 0x00), encodeR(0x00, 3, 1, 4, 0x01),
      encodeR(0x0F, 0, 0, 0, 0x03),
  };
  sim.loadProgramWords(program);
  sim.run(32, true);
  std::cout << "r1=" << sim.state().readReg(1)
            << " r2=" << sim.state().readReg(2)
            << " r3=" << sim.state().readReg(3)
            << " r4=" << sim.state().readReg(4) << "\n";
  return sim.state().status == CoreStatus::Halted ? 0 : 1;
}
