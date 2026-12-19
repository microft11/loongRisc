#pragma once

#include <cstdint>
#include <vector>

namespace loongrisc {

struct MemorySegment {
  std::uint32_t address = 0;
  std::vector<std::uint8_t> bytes;
};

struct ProgramImage {
  std::uint32_t entry = 0;
  std::vector<MemorySegment> segments;
};

struct ImageLoadOptions {
  std::uint32_t rawBase = 0;
  bool baseSet = false;
  bool entrySet = false;
  std::uint32_t entry = 0;
};

// ELF32 little-endian images use their program headers. Anything else is a
// raw little-endian bin placed at rawBase.
ProgramImage decodeProgramImage(const std::vector<std::uint8_t>& file,
                                const ImageLoadOptions& options);

} // namespace loongrisc
