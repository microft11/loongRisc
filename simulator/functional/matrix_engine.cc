#include "functional/matrix_engine.h"

#include "functional/trace.h"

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

void MatrixEngine::reset() {
  descAddr_ = 0;
  desc_.fill(0);
  batchIndex_ = 0;
  row_ = 0;
  col_ = 0;
  kIndex_ = 0;
  acc_ = 0;
  state_ = EngineState::Idle;
  error_ = 0;
}

void MatrixEngine::fail(EngineError error) {
  state_ = EngineState::Error;
  error_ = static_cast<std::uint32_t>(error);
}

std::uint32_t MatrixEngine::span(std::uint32_t batch, std::uint32_t stride,
                                 std::uint32_t packed) const {
  if (batch == 1U) {
    return packed;
  }
  return (batch - 1U) * stride + packed;
}

EngineError MatrixEngine::loadAndCheck(DeviceSram& sram) {
  if ((descAddr_ & 0xFU) != 0U) {
    return EngineError::Misaligned;
  }
  for (std::uint32_t index = 0; index < desc_.size(); ++index) {
    if (sram.readWord(descAddr_ + index * 4U, &desc_[index]) !=
        SramStatus::Ok) {
      return EngineError::SramOutOfBounds;
    }
  }
  if (desc_[0] != kMagic || desc_[1] != 1U || desc_[2] != 1U ||
      desc_[3] != 20U) {
    return EngineError::BadDescriptor;
  }
  const std::uint32_t batch = desc_[7];
  const std::uint32_t m = desc_[8];
  const std::uint32_t n = desc_[9];
  const std::uint32_t k = desc_[10];
  const std::uint32_t output = desc_[14];
  if (batch == 0U || m == 0U || n == 0U || k == 0U || batch > 255U ||
      m > 255U || n > 255U || k > 255U || output > 1U || desc_[19] > 31U) {
    return EngineError::BadConfig;
  }
  const std::uint32_t aPacked = m * k;
  const std::uint32_t bPacked = k * n;
  const std::uint32_t cPacked = m * n * (output == 0U ? 4U : 1U);
  const std::uint32_t aStride = desc_[11] == 0U ? aPacked : desc_[11];
  const std::uint32_t bStride = desc_[12] == 0U ? bPacked : desc_[12];
  const std::uint32_t cStride = desc_[13] == 0U ? cPacked : desc_[13];
  if (aStride < aPacked || bStride < bPacked || cStride < cPacked ||
      (output == 0U && (((desc_[6] | cStride) & 3U) != 0U))) {
    return EngineError::BadConfig;
  }
  const std::uint32_t aBytes = span(batch, aStride, aPacked);
  const std::uint32_t bBytes = span(batch, bStride, bPacked);
  const std::uint32_t cBytes = span(batch, cStride, cPacked);
  auto outOfBounds = [&](std::uint32_t base, std::uint32_t bytes) {
    return static_cast<std::uint64_t>(base) + bytes > sram.size();
  };
  if (outOfBounds(desc_[4], aBytes) || outOfBounds(desc_[5], bBytes) ||
      outOfBounds(desc_[6], cBytes)) {
    return EngineError::SramOutOfBounds;
  }
  if (overlaps(desc_[4], aBytes, desc_[5], bBytes) ||
      overlaps(desc_[4], aBytes, desc_[6], cBytes) ||
      overlaps(desc_[5], bBytes, desc_[6], cBytes)) {
    return EngineError::Overlap;
  }
  desc_[11] = aStride;
  desc_[12] = bStride;
  desc_[13] = cStride;
  return EngineError::None;
}

MmioResponse MatrixEngine::access(std::uint32_t offset, bool write,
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
    tracef("DESC matrix addr=0x%08x magic=0x%08x type=%u words=%u "
           "A=0x%08x B=0x%08x C=0x%08x batch=%u M=%u N=%u K=%u\n",
           descAddr_, desc_[0], desc_[2], desc_[3], desc_[4], desc_[5],
           desc_[6], desc_[7], desc_[8], desc_[9], desc_[10]);
  }
  if (checked != EngineError::None) {
    fail(checked);
    if (trace) {
      tracef("ENGINE matrix ERROR code=%u\n", error_);
    }
    return response;
  }
  batchIndex_ = 0;
  row_ = 0;
  col_ = 0;
  kIndex_ = 0;
  acc_ = 0;
  state_ = EngineState::Busy;
  if (trace) {
    tracef("ENGINE matrix BUSY\n");
  }
  return response;
}

void MatrixEngine::tick(DeviceSram& sram, bool trace) {
  if (state_ != EngineState::Busy) {
    return;
  }
  const std::uint32_t m = desc_[8];
  const std::uint32_t n = desc_[9];
  const std::uint32_t k = desc_[10];
  const std::uint32_t output = desc_[14];
  std::uint8_t a = 0;
  std::uint8_t b = 0;
  const std::uint32_t aAddr =
      desc_[4] + batchIndex_ * desc_[11] + row_ * k + kIndex_;
  const std::uint32_t bAddr =
      desc_[5] + batchIndex_ * desc_[12] + kIndex_ * n + col_;
  if (sram.readByte(aAddr, &a) != SramStatus::Ok ||
      sram.readByte(bAddr, &b) != SramStatus::Ok) {
    fail(EngineError::SramOutOfBounds);
    if (trace) {
      tracef("ENGINE matrix ERROR code=%u\n", error_);
    }
    return;
  }
  acc_ += (static_cast<std::int32_t>(static_cast<std::int8_t>(a)) -
           static_cast<std::int8_t>(desc_[15])) *
          (static_cast<std::int32_t>(static_cast<std::int8_t>(b)) -
           static_cast<std::int8_t>(desc_[16]));
  kIndex_ += 1U;
  if (kIndex_ != k) {
    return;
  }
  const std::uint32_t element = output == 0U ? 4U : 1U;
  const std::uint32_t cAddr =
      desc_[6] + batchIndex_ * desc_[13] + (row_ * n + col_) * element;
  bool stored = false;
  if (output == 0U) {
    stored = sram.writeWord(cAddr, static_cast<std::uint32_t>(acc_)) ==
             SramStatus::Ok;
  } else {
    const std::int64_t scaled =
        roundDivPow2(static_cast<std::int64_t>(acc_) *
                         static_cast<std::int32_t>(desc_[18]),
                     desc_[19]) +
        static_cast<std::int8_t>(desc_[17]);
    stored = sram.writeByte(cAddr, static_cast<std::uint8_t>(clampInt8(
                                       static_cast<std::int32_t>(scaled)))) ==
             SramStatus::Ok;
  }
  if (!stored) {
    fail(EngineError::SramOutOfBounds);
    if (trace) {
      tracef("ENGINE matrix ERROR code=%u\n", error_);
    }
    return;
  }
  acc_ = 0;
  kIndex_ = 0;
  col_ += 1U;
  if (col_ == n) {
    col_ = 0;
    row_ += 1U;
  }
  if (row_ == m) {
    row_ = 0;
    batchIndex_ += 1U;
  }
  if (batchIndex_ == desc_[7]) {
    state_ = EngineState::Done;
    if (trace) {
      tracef("ENGINE matrix DONE\n");
    }
  }
}

} // namespace loongrisc
