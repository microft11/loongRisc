#pragma once

#include <array>
#include <cstdint>

#include "memory/device_sram.h"
#include "memory/host_memory.h"

namespace loongrisc {

enum class MmioStatus : std::uint8_t { Ok, Unmapped, SlaveError };

struct MmioResponse {
  MmioStatus status = MmioStatus::Unmapped;
  std::uint32_t data = 0;
};

enum class EngineState : std::uint32_t {
  Idle = 0,
  Busy = 1,
  Done = 2,
  Error = 3
};

enum class EngineError : std::uint32_t {
  None = 0,
  BadConfig = 1,
  HostOutOfBounds = 2,
  SramOutOfBounds = 3,
  Misaligned = 4,
  Unsupported = 5,
  Overlap = 6,
  Internal = 255,
};

class AcceleratorDevice {
public:
  static constexpr std::uint32_t kGlobalBase = 0xFFFF0000U;
  static constexpr std::uint32_t kDmaBase = 0xFFFF1000U;
  static constexpr std::uint32_t kMatrixBase = 0xFFFF2000U;
  static constexpr std::uint32_t kVectorBase = 0xFFFF3000U;

  explicit AcceleratorDevice(DeviceSram& sram, HostMemory& dram);

  MmioResponse access(std::uint32_t addr, std::uint32_t width, bool write,
                      std::uint32_t data);
  void tick();
  DeviceSram& sram() {
    return sram_;
  }

private:
  struct Engine {
    std::uint32_t base = 0;
    std::uint32_t id = 0;
    std::uint32_t control = 0;
    std::uint32_t statusReg = 0;
    std::uint32_t errorReg = 0;
    EngineState state = EngineState::Idle;
    std::uint32_t error = 0;
    // 配置字槽。下标 = 本 Engine 窗口内的字节偏移 / 4，最多覆盖 0x00..0x3C。
    // CONTROL/STATUS/ERROR 不在这里。writable 为 false 的槽位读回
    // 0、写入被忽略。
    //
    // DMA     基址 0xFFFF1000
    // [0] 0x00 HOST_ADDR    [1] 0x04 SRAM_ADDR    [2] 0x08 BYTE_COUNT
    // [3] 0x0C DIRECTION    [4] 0x10 FILL_VALUE
    //
    // Matrix  基址 0xFFFF2000
    // [0] 0x00 A_ADDR       [1] 0x04 B_ADDR       [2] 0x08 C_ADDR
    // [3] 0x0C BATCH        [4] 0x10 M            [5] 0x14 N
    // [6] 0x18 K            [7] 0x1C A_BATCH_STRIDE
    // [8] 0x20 B_BATCH_STRIDE                    [9] 0x24 C_BATCH_STRIDE
    // [10] 0x28 OUTPUT_TYPE [11] 0x2C A_ZERO_POINT
    // [12] 0x30 B_ZERO_POINT                     [13] 0x34 OUT_ZERO_POINT
    // [14] 0x38 MULTIPLIER  [15] 0x3C RIGHT_SHIFT
    //
    // Vector  基址 0xFFFF3000
    // [0] 0x00 SRC0_ADDR    [1] 0x04 SRC1_ADDR    [2] 0x08 DST_ADDR
    // [3] 0x0C LENGTH       [4] 0x10 DATA_TYPE    [5] 0x14 OP
    // [6] 0x18 MULTIPLIER   [7] 0x1C RIGHT_SHIFT  [8] 0x20 OUT_ZERO_POINT
    std::array<std::uint32_t, 16>
        config{}; // 软件当前写入的配置，BUSY 期间拒绝修改。
    std::array<std::uint32_t, 16>
        latched{}; // START 成功时从 config 复制的快照，执行只读这份。
    std::array<bool, 16> writable{}; // 该 Engine 是否实现了这个配置槽。
    std::uint32_t cursor = 0;
  };

  Engine* engineAt(std::uint32_t addr, std::uint32_t* offset);
  const Engine* engineAt(std::uint32_t addr, std::uint32_t* offset) const;
  bool configOffset(const Engine& engine, std::uint32_t offset,
                    std::size_t* index) const;
  void enterError(Engine& engine, EngineError error);
  void resetEngines();
  std::uint32_t deviceStatus() const;
  std::uint32_t readEngine(const Engine& engine, std::uint32_t offset) const;
  void writeEngine(Engine& engine, std::uint32_t offset, std::uint32_t data);
  void start(Engine& engine);
  void clear(Engine& engine);
  EngineError checkDma(const Engine& engine) const;
  void tickDma(Engine& engine);

  DeviceSram& sram_;
  HostMemory& dram_;
  std::array<Engine, 3> engines_{};
  std::uint32_t lastError_ = 0;
};

} // namespace loongrisc
