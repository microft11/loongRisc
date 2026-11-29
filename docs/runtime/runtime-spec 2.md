# LoongRisc 异构 Runtime 规范

## 1. 目标与边界

Runtime 位于应用/编译器与 Host 控制 ISA 之间，负责：

- 查询设备能力
- 管理 Device SRAM 地址
- 构造设备命令包和操作描述符
- 提供 DMA、Matrix、Vector 高层 API
- 提交、轮询、等待和报告错误
- 在真实硬件上处理 coherent/non-cacheable 内存或 cache 维护

Runtime 不负责：

- 自动图优化或算子融合
- 动态 shape 推导
- 多设备调度
- 多线程并发提交
- 通用内存分页或虚拟地址

第一版 Runtime 为单线程、单设备、单队列。

## 2. 基础类型

建议 C API：

```c
typedef struct lrDevice lrDevice;
typedef struct lrCommandBuffer lrCommandBuffer;

typedef struct {
    uint32_t addr;   // Device SRAM 字节地址
    uint32_t bytes;
} lrDeviceBuffer;

typedef uint32_t lrSubmission;

typedef enum {
    LR_OK = 0,
    LR_ERROR_INVALID_ARGUMENT,
    LR_ERROR_OUT_OF_SRAM,
    LR_ERROR_COMMAND_OVERFLOW,
    LR_ERROR_DEVICE,
    LR_ERROR_UNSUPPORTED,
} lrResult;
```

所有 Host 指针在提交完成前必须保持有效。

## 3. 设备生命周期

```c
lrResult lrOpen(lrDevice **device);
void lrClose(lrDevice *device);
uint32_t lrGetCapability(lrDevice *device, uint32_t index);
```

`lrOpen`：

1. 读取异构扩展版本。
2. 读取 SRAM 容量和最大命令数。
3. 检查 v2.0 必需命令是否存在。
4. 初始化 SRAM 分配器和 submission 状态。

不支持 v2.0 时返回 `LR_ERROR_UNSUPPORTED`。

## 4. Device SRAM 管理

第一版使用线性 bump allocator：

```c
void lrSramReset(lrDevice *device);
lrResult lrSramAlloc(lrDevice *device,
                     uint32_t bytes,
                     uint32_t alignment,
                     lrDeviceBuffer *buffer);
```

规则：

- `alignment` 必须为 4 的幂次倍数；推荐 16。
- 分配结果只在下一次 `lrSramReset` 前有效。
- 第一版不支持单个 buffer 释放；任务完成后统一 reset。
- Runtime 必须检查所有分配不超过 `ACC_CAP(1)`。
- 应避免 Matrix 输入输出重叠；仅 `V_RELU` 可显式原地。

该策略牺牲内存利用率，但实现简单、行为确定，适合作为第一版。

## 5. 命令缓冲

```c
lrResult lrCommandBufferCreate(lrDevice *device,
                               uint32_t maxCommands,
                               lrCommandBuffer **commands);
void lrCommandBufferReset(lrCommandBuffer *commands);
void lrCommandBufferDestroy(lrCommandBuffer *commands);
uint32_t lrCommandCount(const lrCommandBuffer *commands);
```

命令缓冲要求：

- 命令数组 16 字节对齐，每条 32 字节。
- 描述符至少 4 字节对齐。
- Runtime 为每条命令生成递增 `userTag`。
- 命令和描述符在 submission 完成前不可修改或释放。
- 超过设备最大命令数时返回 `LR_ERROR_COMMAND_OVERFLOW`。

推荐实现把命令包与描述符放在同一块 Host 分配区中，但两者不要求物理连续。

## 6. DMA API

```c
lrResult lrUpload(lrCommandBuffer *commands,
                  const void *hostSrc,
                  lrDeviceBuffer deviceDst,
                  uint32_t bytes);

lrResult lrDownload(lrCommandBuffer *commands,
                    lrDeviceBuffer deviceSrc,
                    void *hostDst,
                    uint32_t bytes);

lrResult lrFill(lrCommandBuffer *commands,
                lrDeviceBuffer deviceDst,
                uint32_t value,
                uint32_t bytes);
```

这些函数只追加命令，不立即执行。Runtime 检查：

- Host 指针非空。
- Device buffer 范围有效。
- 地址和 `bytes` 满足 4 字节对齐。
- 传输长度不超过 buffer 大小。

## 7. Matrix API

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

lrResult lrBmm(lrCommandBuffer *commands,
               lrDeviceBuffer a,
               lrDeviceBuffer b,
               lrDeviceBuffer c,
               const lrBmmConfig *config);
```

Runtime 负责：

- 按 row-major 计算 A/B/C 所需字节数。
- 计算默认 batch stride。
- 校验 `batch/m/n/k` 范围为 `1`~`255`。
- INT32 输出时忽略 requant 字段。
- INT8 输出时校验 `rightShift<=31`。
- 构造 ISA §7.6 的 16 字描述符与 `M_BMM` 命令。

Runtime 不自动上传或下载数据；调用者显式组合 `lrUpload -> lrBmm -> lrDownload`。

## 8. Vector API

```c
typedef enum {
    LR_INT8 = 0,
    LR_INT32 = 1,
} lrDataType;

lrResult lrVectorAdd(lrCommandBuffer *commands,
                     lrDeviceBuffer src0,
                     lrDeviceBuffer src1,
                     lrDeviceBuffer dst,
                     uint32_t length,
                     lrDataType type);

lrResult lrVectorMul(/* 参数同 Add */);
lrResult lrVectorMax(/* 参数同 Add */);

lrResult lrVectorRelu(lrCommandBuffer *commands,
                      lrDeviceBuffer src,
                      lrDeviceBuffer dst,
                      uint32_t length,
                      lrDataType type);

lrResult lrVectorRequant(lrCommandBuffer *commands,
                         lrDeviceBuffer srcInt32,
                         lrDeviceBuffer dstInt8,
                         uint32_t length,
                         int32_t multiplier,
                         uint32_t rightShift,
                         int8_t outZeroPoint);
```

Runtime 根据类型和长度检查 buffer 大小，生成 ISA §7.7 的 Vector 描述符。

## 9. 提交与同步

```c
lrResult lrSubmit(lrDevice *device,
                  lrCommandBuffer *commands,
                  lrSubmission *submission);

lrResult lrPoll(lrDevice *device,
                lrSubmission submission,
                uint32_t *statusWord);

lrResult lrWait(lrDevice *device, lrSubmission submission);
lrResult lrBarrier(lrDevice *device);
```

- `lrSubmit` 对应 `ACC_SUBMIT`，具有 release 语义。
- `lrPoll` 对应 `ACC_POLL`；返回 DONE 时具有 acquire 语义。
- `lrWait` 对应 `ACC_WAIT`，具有 acquire 语义。
- `lrBarrier` 对应 `ACC_BARRIER`。
- submission 未完成前，命令缓冲、描述符和 DMA Host buffer 都不得释放或修改。

真实硬件 Runtime 必须使用 coherent/non-cacheable Host 内存，或在提交/完成边界执行平台要求的 cache 维护。

## 10. 错误报告

当提交进入 ERROR：

- Runtime 读取错误码、命令索引与 `userTag`。
- 映射为 `LR_ERROR_DEVICE`。
- 提供可选诊断接口：

```c
typedef struct {
    uint32_t errorCode;
    uint32_t commandIndex;
    uint32_t userTag;
} lrDeviceError;

lrResult lrGetLastError(lrDevice *device, lrDeviceError *error);
```

Runtime 不回滚已完成 DMA 或计算结果。发生错误后，调用者应等待设备回到 IDLE，并决定是否执行 `lrSramReset`。

## 11. 编译器集成

编译器只直接暴露 Host 控制 builtin：

```c
uint32_t __builtin_lr_acc_submit(const void *commands, uint32_t count);
void __builtin_lr_acc_wait(uint32_t submission);
uint32_t __builtin_lr_acc_poll(uint32_t submission);
void __builtin_lr_acc_barrier(void);
uint32_t __builtin_lr_acc_cap(uint32_t index);
```

Matrix/Vector 操作默认通过 Runtime 构造 Device Command，不为每个算子增加 Host builtin。未来编译器图 lowering 可直接调用 Runtime builder API。

## 12. 编程范式与降级结果

最终用户写的是普通 Host C 函数。编译器和 Runtime 不把 Matrix/Vector 编译成设备机器码，而是生成 **Host DRAM 中的命令流**，再由两条 Host 控制指令提交和等待。

### 12.1 用户代码

以 `C = relu(A @ B)` 为例。`A/B/C` 都是 Host 内存中的 INT8 张量，`batch=1, M=2, N=2, K=2`。

```c
void reluBmm(const int8_t* aHost, const int8_t* bHost, int8_t* cHost) {
    lrDevice* device = NULL;
    lrCommandBuffer* commands = NULL;
    lrSubmission submission = 0;

    lrDeviceBuffer aDev = {0};
    lrDeviceBuffer bDev = {0};
    lrDeviceBuffer tmpDev = {0};
    lrDeviceBuffer outDev = {0};

    lrBmmConfig config = {
        .batch = 1, .m = 2, .n = 2, .k = 2,
        .aZeroPoint = 0, .bZeroPoint = 0, .outZeroPoint = 0,
        .multiplier = 1, .rightShift = 0,
        .outputType = LR_MATRIX_OUT_INT32,
    };

    lrOpen(&device);
    lrSramAlloc(device, 4, 16, &aDev);      // SRAM 0x0000
    lrSramAlloc(device, 4, 16, &bDev);      // SRAM 0x0010
    lrSramAlloc(device, 16, 16, &tmpDev);   // SRAM 0x0020, INT32
    lrSramAlloc(device, 4, 16, &outDev);    // SRAM 0x0040, INT8

    lrCommandBufferCreate(device, 8, &commands);
    lrUpload(commands, aHost, aDev, 4);
    lrUpload(commands, bHost, bDev, 4);
    lrBmm(commands, aDev, bDev, tmpDev, &config);
    lrVectorRelu(commands, tmpDev, outDev, 4, LR_INT32);
    lrDownload(commands, outDev, cHost, 4);

    lrSubmit(device, commands, &submission);
    lrWait(device, submission);
}
```

`lrUpload`、`lrBmm`、`lrVectorRelu`、`lrDownload` 都只是往命令缓冲追加记录，调用当下不会计算。真正启动设备的是 `lrSubmit`。

### 12.2 Runtime 生成的命令流

上面的函数降级为 5 条设备命令。命令和描述符都放在 Host DRAM：

| 顺序 | 命令 | 数据流 |
| --- | --- | --- |
| 0 | `DMA_H2D` | Host `aHost` → SRAM `0x0000`，4 字节 |
| 1 | `DMA_H2D` | Host `bHost` → SRAM `0x0010`，4 字节 |
| 2 | `M_BMM` | SRAM A/B → SRAM `0x0020`，输出 INT32 |
| 3 | `V_RELU` | SRAM `0x0020` → SRAM `0x0040`，4 个 INT32 元素 |
| 4 | `DMA_D2H` | SRAM `0x0040` → Host `cHost`，4 字节 |

每条命令固定 8 个字：

```text
word0 = header        // opcode | version=1 | flags=0 | sizeWords=8
word1 = userTag       // Runtime 递增编号
word2 = descriptorAddr
word3 = descriptorWords
word4..7 = 0
```

描述符是命令指向的另一段 Host 内存。例如第一条 DMA：

```text
hostAddr  = aHost
sramAddr  = 0x0000
byteCount = 4
fillValue = 0
reserved  = 0, 0
```

`M_BMM` 描述符携带 `aAddr=0x0000`、`bAddr=0x0010`、`cAddr=0x0020` 以及 `batch/m/n/k=1/2/2/2`。`V_RELU` 描述符携带 `src0Addr=0x0020`、`dstAddr=0x0040`、`length=4`、`dataType=INT32`。

### 12.3 Host 侧最终机器码

Device 命令本身不是 CPU 指令。CPU 程序最终只需要把命令缓冲地址和命令数交给设备：

```asm
; r1 = commandBuffer
; r2 = 5
ACC_SUBMIT r3, r1, r2    ; r3 = submission_id
ACC_WAIT   r3
```

对应 builtin 是：

```c
uint32_t id = __builtin_lr_acc_submit(commandBuffer, 5);
__builtin_lr_acc_wait(id);
```

因此一次用户调用的完整产物是：

1. Host DRAM 中的输入数据 `A/B`。
2. Host DRAM 中的 5 个 32 字节命令包。
3. Host DRAM 中的 DMA/BMM/ReLU 描述符。
4. 预留的 Host 输出缓冲 `C`。
5. 两条 CPU 指令：`ACC_SUBMIT` 和 `ACC_WAIT`。

### 12.4 前期开发方式

前期不实现 C Runtime，也不实现编译器。开发时直接手写第 12.2 节的命令流和描述符，作为仿真器输入。

最小调试闭环：

1. 在测试里用结构体或字数组写出命令包、描述符、A、B。
2. 把它们装入 Host Memory 的固定地址。
3. 调用 `Device` 执行这 5 条命令，或通过 `ACC_SUBMIT/ACC_WAIT` 走完整 Host 路径。
4. 检查 SRAM 中间结果和 Host 输出 `C`。
5. 用同一份命令流作为后续 Runtime 的黄金参考。

这一阶段的“可编程命令流”指的是 **可手工编排的 DMA/Matrix/Vector 命令序列**，不是一段可在 Device Core 上取指执行的通用程序。

## 13. 后续扩展

- 可释放的 SRAM allocator
- 多线程与多队列
- 命令依赖事件
- 异步回调/中断
- 自动算子融合
- FP16 与逐通道量化
- DMA/计算双缓冲
