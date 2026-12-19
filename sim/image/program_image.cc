#include "image/program_image.h"

#include <stdexcept>

namespace loongrisc {
namespace {
constexpr std::uint32_t kMmioBase = 0xFFFF0000U;
constexpr std::uint32_t kPtLoad = 1U;
constexpr std::uint16_t kEtExec = 2U;
constexpr std::uint16_t kEtDyn = 3U;

std::uint16_t read16(const std::vector<std::uint8_t>& file,
                     std::size_t offset) {
  return static_cast<std::uint16_t>(file[offset]) |
         (static_cast<std::uint16_t>(file[offset + 1U]) << 8U);
}

std::uint32_t read32(const std::vector<std::uint8_t>& file,
                     std::size_t offset) {
  return static_cast<std::uint32_t>(file[offset]) |
         (static_cast<std::uint32_t>(file[offset + 1U]) << 8U) |
         (static_cast<std::uint32_t>(file[offset + 2U]) << 16U) |
         (static_cast<std::uint32_t>(file[offset + 3U]) << 24U);
}

bool isElf(const std::vector<std::uint8_t>& file) {
  return file.size() >= 4U && file[0] == 0x7FU && file[1] == 'E' &&
         file[2] == 'L' && file[3] == 'F';
}

void rejectOutsideDram(std::uint32_t address, std::uint32_t size) {
  const std::uint64_t end =
      static_cast<std::uint64_t>(address) + static_cast<std::uint64_t>(size);
  if (address >= kMmioBase || end > kMmioBase) {
    throw std::invalid_argument("program segment extends outside Host DRAM");
  }
}

ProgramImage decodeElf(const std::vector<std::uint8_t>& file,
                       const ImageLoadOptions& options) {
  if (options.baseSet) {
    throw std::invalid_argument("ELF load addresses come from program headers");
  }
  if (file.size() < 52U) {
    throw std::invalid_argument("ELF header is truncated");
  }
  if (file[4] != 1U) {
    throw std::invalid_argument("only ELF32 is supported");
  }
  if (file[5] != 1U) {
    throw std::invalid_argument("only little-endian ELF is supported");
  }
  if (file[6] != 1U) {
    throw std::invalid_argument("unsupported ELF version");
  }
  const std::uint16_t type = read16(file, 16);
  if (type != kEtExec && type != kEtDyn) {
    throw std::invalid_argument("ELF must be an executable or shared object");
  }
  if (read32(file, 20) != 1U) {
    throw std::invalid_argument("unsupported ELF version");
  }
  const std::uint32_t entry = read32(file, 24);
  const std::uint32_t phoff = read32(file, 28);
  const std::uint16_t phentsize = read16(file, 42);
  const std::uint16_t phnum = read16(file, 44);
  if (phnum == 0U || phentsize < 32U) {
    throw std::invalid_argument("ELF has no loadable program header");
  }
  const std::uint64_t tableEnd = static_cast<std::uint64_t>(phoff) +
                                 static_cast<std::uint64_t>(phentsize) * phnum;
  if (tableEnd > file.size()) {
    throw std::invalid_argument("ELF program header table is truncated");
  }

  ProgramImage image;
  image.entry = options.entrySet ? options.entry : entry;
  for (std::uint16_t index = 0; index < phnum; ++index) {
    const std::size_t header = static_cast<std::size_t>(phoff) +
                               static_cast<std::size_t>(index) * phentsize;
    if (read32(file, header) != kPtLoad) {
      continue;
    }
    const std::uint32_t offset = read32(file, header + 4U);
    const std::uint32_t vaddr = read32(file, header + 8U);
    const std::uint32_t filesz = read32(file, header + 16U);
    const std::uint32_t memsz = read32(file, header + 20U);
    if (filesz > memsz) {
      throw std::invalid_argument("ELF file size exceeds memory size");
    }
    if (static_cast<std::uint64_t>(offset) + filesz > file.size()) {
      throw std::invalid_argument("ELF segment extends past the file");
    }
    rejectOutsideDram(vaddr, memsz);
    if (memsz == 0U) {
      continue;
    }
    MemorySegment segment;
    segment.address = vaddr;
    segment.bytes.assign(memsz, 0);
    for (std::uint32_t byte = 0; byte < filesz; ++byte) {
      segment.bytes[byte] = file[static_cast<std::size_t>(offset) + byte];
    }
    image.segments.push_back(std::move(segment));
  }
  if (image.segments.empty()) {
    throw std::invalid_argument("ELF has no loadable segment");
  }
  return image;
}

ProgramImage decodeRaw(const std::vector<std::uint8_t>& file,
                       const ImageLoadOptions& options) {
  if (file.empty()) {
    throw std::invalid_argument("image is empty");
  }
  if (file.size() > kMmioBase) {
    throw std::invalid_argument("raw image does not fit in Host DRAM");
  }
  rejectOutsideDram(options.rawBase, static_cast<std::uint32_t>(file.size()));
  ProgramImage image;
  image.entry = options.entrySet ? options.entry : options.rawBase;
  MemorySegment segment;
  segment.address = options.rawBase;
  segment.bytes = file;
  image.segments.push_back(std::move(segment));
  return image;
}
} // namespace

ProgramImage decodeProgramImage(const std::vector<std::uint8_t>& file,
                                const ImageLoadOptions& options) {
  if (isElf(file)) {
    return decodeElf(file, options);
  }
  return decodeRaw(file, options);
}

} // namespace loongrisc
