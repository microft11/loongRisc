#include "functional/vector_engine.h"

#include "functional/trace.h"
#include <algorithm>

namespace loongrisc {
namespace {
constexpr std::uint32_t kMagic = 0x4C524453U;

bool overlaps(std::uint32_t lhs, std::uint32_t lhsBytes, std::uint32_t rhs,
              std::uint32_t rhsBytes) {
  const std::uint64_t lhsEnd = static_cast<std::uint64_t>(lhs) + lhsBytes;
  const std::uint64_t rhsEnd = static_cast<std::uint64_t>(rhs) + rhsBytes;
  return lhs < rhsEnd && rhs < lhsEnd;
}

std::uint32_t clampInt8(std::int32_t value) {
  if (value > 127) {
    return 127U;
  }
  if (value < -128) {
    return static_cast<std::uint32_t>(static_cast<std::int8_t>(-128));
  }
  return static_cast<std::uint32_t>(static_cast<std::int8_t>(value));
}

std::int64_t roundDivPow2(std::int64_t value, std::uint32_t shift) {
  if (shift == 0U) {
    return value;
  }
  const std::int64_t sign = value < 0 ? -1 : 1;
  std::uint64_t magnitude =
      static_cast<std::uint64_t>(value < 0 ? -value : value);
  magnitude = (magnitude + (1ULL << (shift - 1U))) >> shift;
  return sign * static_cast<std::int64_t>(magnitude);
}
} // namespace

void VectorEngine::reset() {
  descAddr_ = 0;
  desc_.fill(0);
  cursor_ = 0;
  state_ = EngineState::Idle;
  error_ = 0;
}

void VectorEngine::fail(EngineError error) {
  state_ = EngineState::Error;
  error_ = static_cast<std::uint32_t>(error);
}

EngineError VectorEngine::loadAndCheck(DeviceSram& sram) {
  if ((descAddr_ & 0xFU) != 0U) {
    return EngineError::Misaligned;
  }
  for (std::uint32_t index = 0; index < desc_.size(); ++index) {
    if (sram.readWord(descAddr_ + index * 4U, &desc_[index]) !=
        SramStatus::Ok) {
      return EngineError::SramOutOfBounds;
    }
  }
  if (desc_[0] != kMagic || desc_[1] != 1U || desc_[2] != 2U ||
      desc_[3] != 16U || desc_[13] != 0U || desc_[14] != 0U ||
      desc_[15] != 0U) {
    return EngineError::BadDescriptor;
  }
  const std::uint32_t src0 = desc_[4];
  const std::uint32_t src1 = desc_[5];
  const std::uint32_t dst = desc_[6];
  const std::uint32_t length = desc_[7];
  const std::uint32_t type = desc_[8];
  const std::uint32_t op = desc_[9];
  if (op > 4U || type > 1U || length == 0U || length > 65535U ||
      (op == 4U && desc_[11] > 31U)) {
    return EngineError::BadConfig;
  }
  if (op == 4U && type != 1U) {
    return EngineError::Unsupported;
  }
  const bool unary = op == 3U || op == 4U;
  const std::uint32_t srcWidth = type == 0U ? 1U : 4U;
  const std::uint32_t dstWidth = op == 4U ? 1U : srcWidth;
  if ((srcWidth == 4U && (src0 & 3U) != 0U) ||
      (!unary && srcWidth == 4U && (src1 & 3U) != 0U) ||
      (dstWidth == 4U && (dst & 3U) != 0U)) {
    return EngineError::Misaligned;
  }
  auto outOfBounds = [&](std::uint32_t base, std::uint32_t width) {
    return static_cast<std::uint64_t>(base) +
               static_cast<std::uint64_t>(length) * width >
           sram.size();
  };
  if (outOfBounds(src0, srcWidth) || (!unary && outOfBounds(src1, srcWidth)) ||
      outOfBounds(dst, dstWidth)) {
    return EngineError::SramOutOfBounds;
  }
  const std::uint32_t srcBytes = length * srcWidth;
  const std::uint32_t dstBytes = length * dstWidth;
  if (!(op == 3U && src0 == dst) &&
      (overlaps(src0, srcBytes, dst, dstBytes) ||
       (!unary && overlaps(src1, srcBytes, dst, dstBytes)))) {
    return EngineError::Overlap;
  }
  return EngineError::None;
}

MmioResponse VectorEngine::access(std::uint32_t offset, bool write,
                                  std::uint32_t data, DeviceSram& sram,
                                  bool fromScalar, bool scalarBusy,
                                  bool trace) {
  MmioResponse response;
  response.status = MmioStatus::Ok;
  if (!write) {
    if (offset == 0x00) {
      response.data = descAddr_;
    } else if (offset == 0xF4) {
      response.data = static_cast<std::uint32_t>(state_);
    } else if (offset == 0xF8) {
      response.data = error_;
    }
    return response;
  }
  if (state_ == EngineState::Busy) {
    return response;
  }
  if (offset == 0x00) {
    // 非当前所有者写配置寄存器被拒绝，不改变已锁存的配置和状态。
    if (scalarBusy == fromScalar) {
      descAddr_ = data;
    }
    return response;
  }
  if (offset != 0xF0) {
    return response;
  }
  if ((data & ~0x3U) != 0U || (data & 0x3U) == 0x3U) {
    fail(EngineError::BadConfig);
    return response;
  }
  if ((data & 2U) != 0U &&
      (state_ == EngineState::Done || state_ == EngineState::Error)) {
    state_ = EngineState::Idle;
    error_ = 0;
  }
  if ((data & 1U) == 0U || state_ == EngineState::Error) {
    return response;
  }
  if (scalarBusy != fromScalar) {
    fail(EngineError::Ownership);
    return response;
  }
  const EngineError checked = loadAndCheck(sram);
  if (trace) {
    tracef("DESC vector addr=0x%08x magic=0x%08x type=%u words=%u src0=0x%08x "
           "src1=0x%08x dst=0x%08x len=%u dtype=%u op=%u\n",
           descAddr_, desc_[0], desc_[2], desc_[3], desc_[4], desc_[5],
           desc_[6], desc_[7], desc_[8], desc_[9]);
  }
  if (checked != EngineError::None) {
    fail(checked);
    if (trace) {
      tracef("ENGINE vector ERROR code=%u\n", error_);
    }
    return response;
  }
  cursor_ = 0;
  state_ = EngineState::Busy;
  if (trace) {
    tracef("ENGINE vector BUSY\n");
  }
  return response;
}

void VectorEngine::tick(DeviceSram& sram, bool trace) {
  if (state_ != EngineState::Busy) {
    return;
  }
  const std::uint32_t src0 = desc_[4];
  const std::uint32_t src1 = desc_[5];
  const std::uint32_t dst = desc_[6];
  const std::uint32_t type = desc_[8];
  const std::uint32_t op = desc_[9];
  const std::uint32_t width = type == 0U ? 1U : 4U;
  const std::uint32_t index = cursor_;
  auto readAt = [&](std::uint32_t base, std::uint32_t* value) {
    const std::uint32_t addr = base + index * width;
    if (width == 4U) {
      return sram.readWord(addr, value) == SramStatus::Ok;
    }
    std::uint8_t byte = 0;
    if (sram.readByte(addr, &byte) != SramStatus::Ok) {
      return false;
    }
    *value = byte;
    return true;
  };
  std::uint32_t lhs = 0;
  std::uint32_t rhs = 0;
  if (!readAt(src0, &lhs) || (op < 3U && !readAt(src1, &rhs))) {
    fail(EngineError::SramOutOfBounds);
    if (trace) {
      tracef("ENGINE vector ERROR code=%u\n", error_);
    }
    return;
  }
  std::uint32_t result = 0;
  if (op == 4U) {
    const std::int64_t product =
        static_cast<std::int64_t>(static_cast<std::int32_t>(lhs)) *
        static_cast<std::int32_t>(desc_[10]);
    result =
        clampInt8(static_cast<std::int32_t>(roundDivPow2(product, desc_[11])) +
                  static_cast<std::int8_t>(desc_[12]));
  } else if (width == 1U && (op == 0U || op == 1U)) {
    const std::int32_t left = static_cast<std::int8_t>(lhs);
    const std::int32_t right = static_cast<std::int8_t>(rhs);
    result = clampInt8(op == 0U ? left + right : left * right);
  } else if (op == 0U) {
    result = lhs + rhs;
  } else if (op == 1U) {
    result = lhs * rhs;
  } else if (op == 2U) {
    result = width == 1U ? clampInt8(std::max(static_cast<std::int8_t>(lhs),
                                              static_cast<std::int8_t>(rhs)))
                         : static_cast<std::uint32_t>(
                               std::max(static_cast<std::int32_t>(lhs),
                                        static_cast<std::int32_t>(rhs)));
  } else if (width == 1U) {
    result = static_cast<std::int8_t>(lhs) < 0 ? 0U : lhs;
  } else {
    result = static_cast<std::int32_t>(lhs) < 0 ? 0U : lhs;
  }
  const bool asByte = op == 4U || width == 1U;
  const std::uint32_t out = dst + index * (asByte && op == 4U ? 1U : width);
  const bool stored =
      asByte ? sram.writeByte(out, static_cast<std::uint8_t>(result)) ==
                   SramStatus::Ok
             : sram.writeWord(out, result) == SramStatus::Ok;
  if (!stored) {
    fail(EngineError::SramOutOfBounds);
    if (trace) {
      tracef("ENGINE vector ERROR code=%u\n", error_);
    }
    return;
  }
  cursor_ += 1U;
  if (cursor_ == desc_[7]) {
    state_ = EngineState::Done;
    if (trace) {
      tracef("ENGINE vector DONE\n");
    }
  }
}

} // namespace loongrisc
