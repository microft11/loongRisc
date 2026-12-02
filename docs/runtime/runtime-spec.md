# LoongRisc Host Runtime 与 Device Kernel 规范

> 编程接口以 `docs/programming/cuda-style-impl-spec.md` 为准。本文件保留底层启动流程；用户接口不再使用 `lrDeviceBuffer` 和四个整数参数。

## 1. 分层

系统有两套软件：

- **Host Runtime**：运行在 Host Core，负责 SRAM 分配、DMA、kernel 上传/启动和结果下载。
- **Device Kernel Runtime**：运行在 Scalar Core，负责构造 descriptor、启动 Matrix/Vector 并处理错误。

Host 不直接配置 M/V；Scalar Core 不访问 DMA/Host DRAM。

## 2. Host API

```c
typedef struct lrDevice lrDevice;

typedef struct {
    uint32_t addr;
    uint32_t bytes;
} lrDeviceBuffer;

typedef struct {
    lrDeviceBuffer image;
    uint32_t entryOffset;
} lrKernel;

typedef enum {
    LR_OK = 0,
    LR_ERROR_INVALID_ARGUMENT,
    LR_ERROR_OUT_OF_SRAM,
    LR_ERROR_DEVICE,
    LR_ERROR_UNSUPPORTED,
} lrResult;
```

### 2.1 设备与 SRAM

```c
lrResult lrOpen(lrDevice **device);
void lrSramReset(lrDevice *device);
lrResult lrSramAlloc(lrDevice *device, uint32_t bytes,
                     uint32_t alignment, lrDeviceBuffer *buffer);
```

Runtime 使用 bump allocator，并保证代码、栈、数据和 descriptor 区间不重叠。

### 2.2 DMA

```c
lrResult lrDmaH2D(lrDevice *device, const void *hostSrc,
                  lrDeviceBuffer dst, uint32_t bytes);
lrResult lrDmaD2H(lrDevice *device, lrDeviceBuffer src,
                  void *hostDst, uint32_t bytes);
lrResult lrDmaFill(lrDevice *device, lrDeviceBuffer dst,
                   uint32_t value, uint32_t bytes);
```

调用阻塞到 DMA DONE/ERROR。

### 2.3 Kernel

```c
lrResult lrLoadKernel(lrDevice *device,
                      const void *image,
                      uint32_t imageBytes,
                      uint32_t entryOffset,
                      lrKernel *kernel);

lrResult lrLaunchKernel(lrDevice *device,
                        const lrKernel *kernel,
                        lrDeviceBuffer stack,
                        const uint32_t args[4],
                        uint32_t *exitCode);
```

`lrLoadKernel`：

1. 分配 16 字节对齐代码区。
2. DMA H2D 上传 LR32S binary。
3. 记录 entryOffset。

`lrLaunchKernel`：

1. 确认 DMA/M/V/Scalar 都不为 BUSY。
2. 写 ENTRY_PC、STACK_TOP、ARG0~ARG3、CODE_BASE/CODE_BYTES。
3. 启动 Scalar Core。
4. 轮询 Scalar STATUS。
5. DONE 时返回 EXIT_CODE；ERROR 时返回设备错误。

第一版是同步调用。

## 3. Device Kernel ABI

Scalar kernel 使用 LR32S ABI：

- `r1`~`r4` 接收四个 32 位参数。
- `r13` 为栈指针。
- `r14` 为链接寄存器。
- kernel 用 `r1` 返回 exit code。
- kernel 必须以 `HALT` 结束。

参数通常是 Device SRAM 地址或小整数，不能是 Host 指针。

## 4. Device Descriptor API

```c
typedef struct __attribute__((aligned(16))) {
    uint32_t words[20];
} lrMatrixDesc;

typedef struct __attribute__((aligned(16))) {
    uint32_t words[16];
} lrVectorDesc;

lrResult lrDeviceBmm(const lrMatrixDesc *desc);
lrResult lrDeviceVector(const lrVectorDesc *desc);
```

Device Runtime：

1. 校验 descriptor 地址 16 字节对齐。
2. 执行 `FENCE`。
3. 写 M/V `DESC_ADDR`。
4. 写 `CONTROL.START`。
5. 轮询 STATUS。
6. ERROR 时读取错误，DONE 时返回。

这两个 API 可以先用 volatile Device MMIO 实现，之后变成 LR32S compiler builtin。

## 5. 用户代码示例

### 5.1 Device kernel

```c
void reluBmmKernel(uint32_t aAddr,
                   uint32_t bAddr,
                   uint32_t tmpAddr,
                   uint32_t outAddr) {
    lrMatrixDesc matrix __attribute__((aligned(16)));
    lrVectorDesc requant __attribute__((aligned(16)));
    lrVectorDesc relu __attribute__((aligned(16)));

    lrInitBmmDesc(&matrix, aAddr, bAddr, tmpAddr,
                  1, 2, 2, 2, LR_MATRIX_OUT_INT32);
    if (lrDeviceBmm(&matrix) != LR_OK) {
        lrDeviceExit(1);
    }

    lrInitRequantDesc(&requant, tmpAddr, outAddr, 4, 1, 0, 0);
    if (lrDeviceVector(&requant) != LR_OK) {
        lrDeviceExit(2);
    }

    lrInitReluDesc(&relu, outAddr, outAddr, 4, LR_INT8);
    if (lrDeviceVector(&relu) != LR_OK) {
        lrDeviceExit(3);
    }

    lrDeviceExit(0); // r1=0; HALT
}
```

### 5.2 Host 程序

```c
lrSramReset(device);
lrLoadKernel(device, kernelImage, kernelBytes, entryOffset, &kernel);

lrSramAlloc(device, stackBytes, 16, &stack);
lrSramAlloc(device, aBytes, 16, &aDev);
lrSramAlloc(device, bBytes, 16, &bDev);
lrSramAlloc(device, tmpBytes, 16, &tmpDev);
lrSramAlloc(device, outBytes, 16, &outDev);

lrDmaH2D(device, aHost, aDev, aBytes);
lrDmaH2D(device, bHost, bDev, bBytes);

uint32_t args[4] = {aDev.addr, bDev.addr, tmpDev.addr, outDev.addr};
lrLaunchKernel(device, &kernel, stack, args, &exitCode);

lrDmaD2H(device, outDev, outHost, outBytes);
```

## 6. 编译器产物

- Host 程序编译为 LR32I 1.1。
- Device kernel 单独编译为 LR32S 1.0 binary。
- Host binary 不链接 Device kernel 的函数调用；kernel image 作为数据资产由 Runtime 上传。
- Host 与 Device 通过四个 32 位参数和共享 SRAM 布局约定通信。

## 7. 所有权与生命周期

- Scalar BUSY 前，Host 必须完成 kernel/输入 H2D。
- Scalar BUSY 期间，Host 不得 DMA 或配置 M/V。
- Descriptor 必须一直有效到对应 Engine DONE。
- Scalar DONE/ERROR 后，Host 才可 D2H 或重用 SRAM。

## 8. 未来扩展

- 异步 `lrLaunchKernel`
- 中断完成通知
- 多参数块而不是固定四参数
- 独立 Scalar IMEM
- Command Buffer / Command Processor
