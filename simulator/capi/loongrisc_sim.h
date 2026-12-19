#ifndef LOONGRISC_SIM_H
#define LOONGRISC_SIM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 不透明仿真器句柄。 */
typedef struct lrSim lrSim;

typedef enum {
  LR_SIM_OK = 0,
  LR_SIM_ERROR_INVALID_ARGUMENT = 1,
  LR_SIM_ERROR_OUT_OF_RANGE = 2,
  LR_SIM_ERROR_MISALIGNED = 3,
  LR_SIM_ERROR_BUS = 4,
  LR_SIM_ERROR_IMAGE = 5,
  LR_SIM_ERROR_IO = 6,
  LR_SIM_ERROR_DEVICE = 7,
  LR_SIM_ERROR_CORE_FAULT = 8,
  LR_SIM_ERROR_TIMEOUT = 9,
  LR_SIM_ERROR_BUSY = 10
} lrSimResult;

typedef enum {
  LR_SIM_CORE_RUNNING = 0,
  LR_SIM_CORE_HALTED = 1,
  LR_SIM_CORE_FAULT = 2
} lrSimCoreStatus;

typedef enum {
  LR_SIM_FAULT_NONE = 0,
  LR_SIM_FAULT_ILLEGAL_INSTRUCTION = 1,
  LR_SIM_FAULT_INSTRUCTION_MISALIGNED = 2,
  LR_SIM_FAULT_INSTRUCTION_ACCESS = 3,
  LR_SIM_FAULT_LOAD_MISALIGNED = 4,
  LR_SIM_FAULT_LOAD_ACCESS = 5,
  LR_SIM_FAULT_STORE_MISALIGNED = 6,
  LR_SIM_FAULT_STORE_ACCESS = 7,
  LR_SIM_FAULT_ECALL = 8,
  LR_SIM_FAULT_BREAKPOINT = 9,
  LR_SIM_FAULT_BUS = 10
} lrSimFaultCause;

typedef struct {
  /* 0 表示使用默认值：Host DRAM 16 MiB，Device SRAM 64 KiB。 */
  uint32_t dram_bytes;
  uint32_t sram_bytes;
} lrSimConfig;

enum { LR_SIM_IMAGE_RAW_BASE = 1U << 0, LR_SIM_IMAGE_ENTRY = 1U << 1 };

typedef struct {
  uint32_t raw_base;
  uint32_t entry;
  /* 位掩码：LR_SIM_IMAGE_RAW_BASE / LR_SIM_IMAGE_ENTRY。 */
  uint32_t flags;
} lrSimImageOptions;

typedef struct {
  lrSimCoreStatus status;
  lrSimFaultCause fault_cause;
  uint32_t pc;
  uint32_t fault_pc;
  uint32_t fault_address;
  uint32_t registers[32];
} lrSimState;

typedef struct {
  uint32_t enabled;
  uint32_t host_issue_cycles;
  uint32_t host_fetch_cycles;
  uint32_t host_load_store_cycles;
  uint32_t dram_latency_cycles;
  uint32_t mmio_latency_cycles;
  uint32_t bus_contention_cycles;
  uint32_t dma_word_cycles;
  uint32_t scalar_instruction_cycles;
  uint32_t matrix_mac_cycles;
  uint32_t vector_element_cycles;
  uint32_t engine_start_cycles;
} lrSimTimingConfig;

typedef struct {
  uint64_t cycles;
  uint64_t host_instructions;
  uint64_t host_instruction_cycles;
  uint64_t host_fetch_cycles;
  uint64_t host_memory_cycles;
  uint64_t host_mmio_cycles;
  uint64_t host_bus_contention_cycles;
  uint64_t dma_busy_cycles;
  uint64_t matrix_busy_cycles;
  uint64_t vector_busy_cycles;
  uint64_t scalar_busy_cycles;
} lrSimTimingStats;

/* 生命周期。config 可以为 NULL。失败返回 NULL。 */
lrSim* lrSimCreate(const lrSimConfig* config);
void lrSimDestroy(lrSim* sim);

/* 镜像装载。支持原始小端 bin 与 ELF32 little-endian。 */
lrSimResult lrSimLoadImage(lrSim* sim, const void* image, uint32_t bytes,
                           const lrSimImageOptions* options);
lrSimResult lrSimLoadImageFile(lrSim* sim, const char* path,
                               const lrSimImageOptions* options);
/* 把 count 个小端 32 位字写入 Host DRAM，并从 base 开始执行。 */
lrSimResult lrSimLoadWords(lrSim* sim, const uint32_t* words, uint32_t count,
                           uint32_t base);

/* Host Core 执行。run 最多执行 max_steps 条指令。 */
lrSimResult lrSimRun(lrSim* sim, uint32_t max_steps, int trace);
lrSimResult lrSimStep(lrSim* sim, int trace);

/* 性能时序模型。默认关闭；配置为 NULL 时关闭。 */
lrSimResult lrSimDefaultTimingConfig(lrSimTimingConfig* config);
lrSimResult lrSimSetTiming(lrSim* sim, const lrSimTimingConfig* config);
lrSimResult lrSimGetTiming(const lrSim* sim, lrSimTimingConfig* config);
lrSimResult lrSimGetTimingStats(const lrSim* sim, lrSimTimingStats* stats);
lrSimResult lrSimResetTimingStats(lrSim* sim);
/* 推进 Device 的周期计数；timing 关闭时等价于 ticks 次功能 tick。 */
lrSimResult lrSimAdvanceCycles(lrSim* sim, uint64_t cycles);

/* 查询 Host Core 状态。 */
lrSimResult lrSimGetState(const lrSim* sim, lrSimState* state);
lrSimResult lrSimGetRegister(const lrSim* sim, uint32_t index, uint32_t* value);
lrSimResult lrSimSetRegister(lrSim* sim, uint32_t index, uint32_t value);

/* 直接访问 Host DRAM，不经过 Host Core 指令流。 */
lrSimResult lrSimReadDram(lrSim* sim, uint32_t addr, void* data,
                          uint32_t bytes);
lrSimResult lrSimWriteDram(lrSim* sim, uint32_t addr, const void* data,
                           uint32_t bytes);
lrSimResult lrSimReadDram32(lrSim* sim, uint32_t addr, uint32_t* value);
lrSimResult lrSimWriteDram32(lrSim* sim, uint32_t addr, uint32_t value);

/* 通过 SystemBus 的 CoreData 主设备访问，可到达 DRAM 和 MMIO。 */
lrSimResult lrSimBusRead(lrSim* sim, uint32_t addr, uint32_t width,
                         uint32_t* value);
lrSimResult lrSimBusWrite(lrSim* sim, uint32_t addr, uint32_t width,
                          uint32_t value);
lrSimResult lrSimMmioRead32(lrSim* sim, uint32_t addr, uint32_t* value);
lrSimResult lrSimMmioWrite32(lrSim* sim, uint32_t addr, uint32_t value);

/* 直接访问 Device SRAM，用于测试平台预装 kernel/数据或检查结果。 */
lrSimResult lrSimReadSram(lrSim* sim, uint32_t addr, void* data,
                          uint32_t bytes);
lrSimResult lrSimWriteSram(lrSim* sim, uint32_t addr, const void* data,
                           uint32_t bytes);
lrSimResult lrSimReadSram32(lrSim* sim, uint32_t addr, uint32_t* value);
lrSimResult lrSimWriteSram32(lrSim* sim, uint32_t addr, uint32_t value);

/* 推进 Device 内部引擎（DMA/Matrix/Vector/Scalar）指定节拍。 */
lrSimResult lrSimTick(lrSim* sim, uint32_t ticks);

/* 写 Global RESET，复位 Scalar 和所有 Engine。不修改 SRAM/DRAM。 */
lrSimResult lrSimDeviceReset(lrSim* sim);

/* 阻塞式 DMA 辅助接口：配置 MMIO、启动并推进直到 DONE/ERROR。 */
lrSimResult lrSimDmaCopyToSram(lrSim* sim, uint32_t dram_addr,
                               uint32_t sram_addr, uint32_t bytes);
lrSimResult lrSimDmaCopyFromSram(lrSim* sim, uint32_t sram_addr,
                                 uint32_t dram_addr, uint32_t bytes);
lrSimResult lrSimDmaFillSram(lrSim* sim, uint32_t sram_addr, uint32_t value,
                             uint32_t bytes);

uint32_t lrSimDramBytes(const lrSim* sim);
uint32_t lrSimSramBytes(const lrSim* sim);

#ifdef __cplusplus
}
#endif

#endif
