# LoongRisc 异构 Runtime 规范

## 1. 定位

Runtime 运行在 LoongRisc Host Core 上，是用户 API 与设备 MMIO 之间的薄封装。

职责：

- 管理 Device SRAM 地址分配。
- 校验 DMA、Matrix、Vector 参数。
- 调用编译器 builtin；编译器未完成时直接使用 volatile MMIO。
- 将设备 ERROR 映射为 Runtime 错误码。

v1 不包含 Command Buffer、submission、异步队列或设备端 kernel。所有 API 阻塞到对应 Engine 完成。

## 2. 系统对象

```c
typedef struct lrDevice lrDevice;

typedef struct {
    uint32_t addr;   // Device SRAM 字节地址
    uint32_t bytes;
} lrDeviceBuffer;

typedef enum {
    LR_OK = 0,
    LR_ERROR_INVALID_ARGUMENT,
    LR_ERROR_OUT_OF_SRAM,
    LR_ERROR_DEVICE,
    LR_ERROR_UNSUPPORTED,
} lrResult;
```

设备生命周期：

```c
lrResult lrOpen(lrDevice **device);
void lrClose(lrDevice *device);
uint32_t lrGetSramBytes(lrDevice *device);
```

`lrOpen` 读取全局 `VERSION/SRAM_BYTES`，检查 `LR-ACC-MMIO 1.0`。

## 3. Device SRAM 分配

第一版使用线性 bump allocator：

```c
void lrSramReset(lrDevice *device);
lrResult lrSramAlloc(lrDevice *device,
                     uint32_t bytes,
                     uint32_t alignment,
                     lrDeviceBuffer *buffer);
```

- 地址从 0 开始递增。
- 最低对齐为 4 字节，推荐 16 字节。
- 不支持单独释放；完成一组计算后统一 reset。
- Runtime 必须检查不超过 `SRAM_BYTES`。

## 4. DMA API

```c
lrResult lrDmaH2D(lrDevice *device,
                  const void *hostSrc,
                  lrDeviceBuffer deviceDst,
                  uint32_t bytes);

lrResult lrDmaD2H(lrDevice *device,
                  lrDeviceBuffer deviceSrc,
                  void *hostDst,
                  uint32_t bytes);

lrResult lrDmaFill(lrDevice *device,
                   lrDeviceBuffer deviceDst,
                   uint32_t value,
                   uint32_t bytes);
```

每次调用：

1. 检查 Host 指针、SRAM 范围和 4 字节对齐。
2. 写 DMA 配置寄存器。
3. 写 `CONTROL.START`。
4. 轮询 `STATUS`，直到 DONE/ERROR。
5. DONE 时 CLEAR 并返回；ERROR 时读取错误码。

## 5. Matrix API

```c
typedef enum {
    LR_MATRIX_OUT_INT32 = 0,
    LR_MATRIX_OUT_INT8 = 1,
} lrMatrixOutputType;

typedef struct {
    uint32_t batch;
    uint32_t m;
    uint32_t n;
    uint32_t k;
    int8_t aZeroPoint;
    int8_t bZeroPoint;
    int8_t outZeroPoint;
    int32_t multiplier;
    uint32_t rightShift;
    lrMatrixOutputType outputType;
} lrBmmConfig;

lrResult lrBmm(lrDevice *device,
               lrDeviceBuffer a,
               lrDeviceBuffer b,
               lrDeviceBuffer c,
               const lrBmmConfig *config);
```

`lrBmm` 校验 shape、buffer 大小、重叠和量化参数，然后调用 `__builtin_lr_bmm` 或 MMIO 实现。

第一版只支持：

- Row-major BMM。
- INT8 输入、INT32 累加。
- INT32 输出或逐张量 requant INT8 输出。

## 6. Vector API

```c
typedef enum {
    LR_INT8 = 0,
    LR_INT32 = 1,
} lrDataType;

lrResult lrVectorAdd(lrDevice *device,
                     lrDeviceBuffer src0,
                     lrDeviceBuffer src1,
                     lrDeviceBuffer dst,
                     uint32_t length,
                     lrDataType type);

lrResult lrVectorMul(/* 参数同 Add */);
lrResult lrVectorMax(/* 参数同 Add */);

lrResult lrVectorRelu(lrDevice *device,
                      lrDeviceBuffer src,
                      lrDeviceBuffer dst,
                      uint32_t length,
                      lrDataType type);

lrResult lrVectorRequant(lrDevice *device,
                         lrDeviceBuffer srcInt32,
                         lrDeviceBuffer dstInt8,
                         uint32_t length,
                         int32_t multiplier,
                         uint32_t rightShift,
                         int8_t outZeroPoint);
```

所有函数阻塞到 Vector Engine 完成。

## 7. 用户代码示例

计算 `C = relu(A @ B)`：

```c
lrResult reluBmm(lrDevice *device,
                 const int8_t *aHost,
                 const int8_t *bHost,
                 int8_t *cHost) {
    lrDeviceBuffer aDev;
    lrDeviceBuffer bDev;
    lrDeviceBuffer tmpDev;
    lrDeviceBuffer outDev;

    lrBmmConfig config = {
        .batch = 1, .m = 2, .n = 2, .k = 2,
        .aZeroPoint = 0, .bZeroPoint = 0,
        .outZeroPoint = 0,
        .multiplier = 1, .rightShift = 0,
        .outputType = LR_MATRIX_OUT_INT32,
    };

    lrSramReset(device);
    lrSramAlloc(device, 4, 16, &aDev);
    lrSramAlloc(device, 4, 16, &bDev);
    lrSramAlloc(device, 16, 16, &tmpDev);
    lrSramAlloc(device, 4, 16, &outDev);

    if (lrDmaH2D(device, aHost, aDev, 4) != LR_OK) return LR_ERROR_DEVICE;
    if (lrDmaH2D(device, bHost, bDev, 4) != LR_OK) return LR_ERROR_DEVICE;
    if (lrBmm(device, aDev, bDev, tmpDev, &config) != LR_OK) return LR_ERROR_DEVICE;
    if (lrVectorRequant(device, tmpDev, outDev, 4, 1, 0, 0) != LR_OK)
        return LR_ERROR_DEVICE;
    if (lrVectorRelu(device, outDev, outDev, 4, LR_INT8) != LR_OK)
        return LR_ERROR_DEVICE;
    return lrDmaD2H(device, outDev, cHost, 4);
}
```

该函数本身运行在 LoongRisc Core 上。每个 API 完成后下一个 API 才开始。

## 8. 编译结果示例

`lrBmm` 最终通过 builtin 降级为普通 LoongRisc 指令：

```asm
LUI   r12, 0xFFFF
ORI   r12, r12, 0x2000    # Matrix MMIO base

SW    rA,      0x00(r12)
SW    rB,      0x04(r12)
SW    rC,      0x08(r12)
SW    rBatch,  0x0C(r12)
SW    rM,      0x10(r12)
SW    rN,      0x14(r12)
SW    rK,      0x18(r12)
; 写 OUTPUT_TYPE 和量化寄存器

ADDI  r1, r0, 1
SW    r1, 0x40(r12)       # CONTROL.START

.wait_matrix:
LW    r2, 0x44(r12)       # STATUS
ADDI  r3, r0, 1           # BUSY
BEQ   r2, r3, .wait_matrix
```

仿真器不直接接收 `lrBmm`，而是执行这些 `SW/LW`：

- `SW` 到 Matrix MMIO 更新配置寄存器。
- 写 START 触发 Matrix Engine。
- `LW STATUS` 驱动/观察 Engine 进度。
- DONE 后 Host Core 继续执行。

## 9. 两阶段编译器接入

### 阶段 A：无自定义编译器

Runtime 用 volatile MMIO 实现：

```c
static inline void mmioWrite(uint32_t addr, uint32_t value) {
    *(volatile uint32_t *)addr = value;
}
```

这样普通 C 编译器即可产生 `LW/SW`。

### 阶段 B：Compiler builtin

- `lrBmm` 调用 `__builtin_lr_bmm`。
- Clang 创建目标 intrinsic。
- LoongRisc 后端展开为 MMIO 配置、START、polling。
- 编译器可增加参数检查并保证访存不被重排。

用户 API 不变，只替换 Runtime 内部实现。

## 10. 错误处理

每个 API 返回 `lrResult`。设备 ERROR 时 Runtime：

1. 读取对应 Engine `ERROR` 寄存器。
2. 写 `CONTROL.CLEAR`。
3. 映射为 `LR_ERROR_DEVICE`。

已写入的 Host DRAM 或 SRAM 数据不回滚。

## 11. 未来扩展

- 非阻塞 `Start/Wait` API。
- 中断替代 polling。
- Command Buffer 和 Command Processor（`LR-ACC-CMD 2.0`）。
- 多队列与 DMA/计算重叠。
- FP16、逐通道量化和更多 Matrix/Vector 算子。
