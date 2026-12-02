# CUDA 风格编程模型实现能力规范

## 1. 目标模型

第一版只实现单线程 CUDA 风格接口：

```c
int8_t* aHost = hostMalloc(aBytes);
int8_t* bHost = hostMalloc(bBytes);
int8_t* cHost = hostMalloc(cBytes);

int8_t* aDev = malloc(aBytes);
int8_t* bDev = malloc(bBytes);
int8_t* cDev = malloc(cBytes);

memcpyH2D(aDev, aHost, aBytes);
memcpyH2D(bDev, bHost, bBytes);

reluBmm<<<1, 1>>>(aDev, bDev, cDev, 2, 2, 2);

memcpyD2H(cHost, cDev, cBytes);

free(aDev);
free(bDev);
free(cDev);
hostFree(aHost);
hostFree(bHost);
hostFree(cHost);
```

Device kernel 直接使用 `aDev/bDev/cDev` 这三个 SRAM 指针，不关心 Host 地址，也不手写 descriptor 或 MMIO。

固定限制：

- launch 只能是 `<<<1,1>>>`。
- 没有 `threadIdx`、`blockIdx`、共享内存层次、stream 或设备端 `malloc`。
- kernel 内不能调用 DMA。
- 同一时刻只能有一个 kernel。
- kernel 返回后 Host 才能再次 DMA。

## 2. 指针与内存

| API | 实际存储 | 指针含义 | 谁可解引用 |
| --- | --- | --- | --- |
| `hostMalloc/hostFree` | Host DRAM | Host 指针 | Host 程序 |
| `malloc/free` | Device SRAM 堆 | Device 指针 | Device kernel |
| `memcpyH2D/D2H` | 两端之间 | 按方向解释两个指针 | Runtime/DMA |

指针规则：

- Device 指针就是 SRAM 字节地址，范围 `0 ~ SRAM_BYTES-1`。
- Host 指针不得传给会在 kernel 内解引用的参数。
- Device 指针不得在 Host 代码中解引用。
- `malloc` 返回 16 字节对齐地址；失败返回空指针。
- `free(NULL)` 和 `hostFree(NULL)` 合法且无效果。
- 重复 `free` 是 Runtime 错误，第一版进入设备错误状态。

## 3. SRAM 分区

64 KiB SRAM 由 Host Runtime 管理，不交给 kernel 自行分配：

| 区域 | 用途 | 归属 |
| --- | --- | --- |
| Code | LR32S kernel 镜像 | Runtime 保留 |
| Stack | kernel 调用栈和临时 descriptor | Runtime 保留 |
| Param | 本次 launch 的参数块 | Runtime 保留 |
| Heap | `malloc/free` 可分配空间 | 用户数据 |

参考划分：

- Code 最大 16 KiB。
- Stack 固定 4 KiB。
- Param 最大 1 KiB。
- 剩余空间为 Heap。

`malloc` 只能使用 Heap。kernel、栈和参数块不能被 `free` 释放。

## 4. Runtime 必须实现的能力

### 4.1 生命周期

```c
lrResult lrInit(void);
void lrShutdown(void);
```

`lrInit` 读取 `SRAM_BYTES`、复位 DMA/Scalar/M/V，并建立 SRAM 分区和 Heap 空闲链表。

### 4.2 Host 内存

```c
void* hostMalloc(uint32_t bytes);
void hostFree(void* hostPtr);
```

要求：

- 从 Host DRAM 堆分配，8 字节对齐。
- 记录分配长度，用于 `memcpy` 的边界检查。
- 不要求钉住内存或 cache 维护；第一版 DRAM 无 cache。
- 可用首适应空闲链表实现。

### 4.3 Device 内存

```c
void* malloc(uint32_t bytes);
void free(void* devicePtr);
```

要求：

- 仅 Host 调用，kernel 内不可调用。
- 16 字节对齐，实际占用向上取整到 16 字节。
- 记录地址、长度和分配状态。
- 分配失败返回 `NULL`，不启动 DMA 或 kernel。
- `free` 合并相邻空闲块。
- kernel 运行期间禁止 `malloc/free`，避免 Heap 与 kernel 并发修改 SRAM。

### 4.4 DMA

```c
typedef enum {
    LR_MEMCPY_H2D = 0,
    LR_MEMCPY_D2H = 1,
} lrMemcpyKind;

lrResult memcpyH2D(void* deviceDst, const void* hostSrc, uint32_t bytes);
lrResult memcpyD2H(void* hostDst, const void* deviceSrc, uint32_t bytes);
```

要求：

- 字节数非 0 且为 4 的倍数。
- Host 区间必须落在某个未释放的 `hostMalloc` 块内。
- Device 区间必须落在某个未释放的 `malloc` 块内。
- 配置 DMA 寄存器，写 `START`，轮询到 `DONE/ERROR`。
- `ERROR` 时读取 DMA 错误并映射为 `LR_ERROR_DEVICE`。
- kernel BUSY 时拒绝 DMA，返回 `LR_ERROR_BUSY`。
- 不提供 Device-to-Device memcpy。

### 4.5 Kernel 装载与启动

```c
typedef struct {
    const void* image;
    uint32_t imageBytes;
    uint32_t entryOffset;
    uint32_t paramBytes;
} lrKernelImage;

lrResult lrLaunch(const lrKernelImage* kernel,
                  const void* param,
                  uint32_t paramBytes);
```

`<<<1,1>>>` 由编译器转成 `lrLaunch`。Runtime 必须：

1. 拒绝嵌套 launch 和并发 launch。
2. 检查 kernel 镜像不超过 Code 区，参数不超过 Param 区。
3. DMA H2D 上传 kernel 到 Code 区。
4. DMA H2D 上传参数块到 Param 区。
5. 写 Scalar `ENTRY_PC=codeBase+entryOffset`。
6. 写 `STACK_TOP` 为 Stack 区高地址按 16 字节对齐的位置。
7. 写 `ARG0=paramBase`，其余 ARG 置 0。
8. 写 `CODE_BASE/CODE_BYTES` 并 START。
9. 轮询 Scalar `STATUS`。
10. DONE 时读取 `EXIT_CODE`；非 0 返回 `LR_ERROR_KERNEL`。
11. ERROR 时返回 `LR_ERROR_DEVICE`。

参数块本身位于 SRAM，但其中保存的指针必须是用户通过 `malloc` 获得的 Device 指针。

### 4.6 同步与错误

```c
lrResult lrDeviceSynchronize(void);

typedef struct {
    uint32_t engineId;
    uint32_t errorCode;
    uint32_t exitCode;
} lrDeviceError;

lrResult lrGetLastError(lrDeviceError* error);
```

第一版 `lrLaunch` 已经阻塞到 kernel 结束，因此 `lrDeviceSynchronize` 返回最近一次 launch 的状态。

错误码：

| 值 | 名称 | 含义 |
| --- | --- | --- |
| 0 | `LR_OK` | 成功 |
| 1 | `LR_ERROR_INVALID_ARGUMENT` | 指针、长度或方向非法 |
| 2 | `LR_ERROR_OUT_OF_MEMORY` | Host DRAM 或 SRAM Heap 不足 |
| 3 | `LR_ERROR_BUSY` | kernel 运行中调用了 DMA 或内存管理 |
| 4 | `LR_ERROR_DEVICE` | DMA、Scalar 或 M/V 返回 ERROR |
| 5 | `LR_ERROR_KERNEL` | kernel 以非 0 exit code 结束 |

### 4.7 Runtime 明确不实现

- kernel 内 `malloc/free`。
- 多 stream、事件和异步拷贝。
- 统一虚拟地址。
- 自动把 Host 指针转换成 Device 指针。
- 垃圾回收或跨 kernel 的隐式 SRAM 重置。
- Device 侧 DMA Runtime。

## 5. 编译器必须实现的能力

### 5.1 双目标

| 目标 | ISA | 输入 | 输出 |
| --- | --- | --- | --- |
| Host | LR32I 1.1 | 普通程序和 launch | Host ELF/二进制 |
| Device | LR32S 1.0 | `__global__` kernel | kernel image |

一次构建产生 Host 程序和独立 kernel 镜像。Host 不直接调用 Device 函数，只持有 kernel image 的地址、长度和入口偏移。

### 5.2 语言属性

必须识别：

- `__global__`：Device kernel，只能从 Host launch。
- `__device__`：Device 内部函数，只能被 kernel 调用。
- `__host__`：默认 Host 函数。

检查规则：

- `__global__` 返回 `void`。
- kernel 参数只允许整数、枚举、Device 指针和由这些组成的 POD 结构。
- 不允许 Host 指针、引用、虚函数、异常和可变参数。
- `__device__` 函数不能调用 Host 函数、DMA 或 `malloc/free`。

### 5.3 Launch 降级

源码：

```c
reluBmm<<<1,1>>>(aDev, bDev, cDev, m, n, k);
```

编译器生成 Host 调用：

```c
struct Params {
    int8_t* a;
    int8_t* b;
    int8_t* c;
    uint32_t m;
    uint32_t n;
    uint32_t k;
};
Params params{aDev, bDev, cDev, m, n, k};
lrLaunch(&reluBmmImage, &params, sizeof(params));
```

除 `<<<1,1>>>` 外全部报错。

### 5.4 Device 参数 ABI

kernel 入口约定：

- `r1` 是 Param 区的 SRAM 地址。
- `r13` 是 Runtime 设置的栈顶。
- `r14` 是返回地址寄存器。
- prologue 从 `r1` 指向的参数块加载全部参数。
- kernel 返回时写 `r1=exitCode` 并执行 `HALT`。
- 第一版正常返回的 exit code 为 0。

参数块按 4 字节对齐，整体不超过 1024 字节。

### 5.5 Tensor 内建函数

编译器在 Device 目标提供并降级：

```c
void __lr_bmm(void* c, const void* a, const void* b,
              uint32_t batch, uint32_t m, uint32_t n, uint32_t k,
              int outputType, int aZp, int bZp, int outZp,
              int multiplier, uint32_t shift);

void __lr_vadd(void* dst, const void* src0, const void* src1,
               uint32_t length, uint32_t type);
void __lr_vmul(void* dst, const void* src0, const void* src1,
               uint32_t length, uint32_t type);
void __lr_vmax(void* dst, const void* src0, const void* src1,
               uint32_t length, uint32_t type);
void __lr_relu(void* dst, const void* src, uint32_t length, uint32_t type);
void __lr_requant(void* dst, const void* src, uint32_t length,
                  int multiplier, uint32_t shift, int outZp);
```

每个内建函数降级为：

1. 在 kernel 栈上构造对应 descriptor。
2. 执行 `FENCE`。
3. 写 Matrix 或 Vector 的 `DESC_ADDR`。
4. 写 `CONTROL.START`。
5. 轮询 `STATUS`。
6. ERROR 时执行 `lrDeviceExit(errorCode)`。

用户不能直接写 descriptor。Host 编译器拒绝这些 Device 内建函数。

### 5.6 地址空间检查

编译器至少做这些静态检查：

- kernel 内解引用的指针参数标记为 Device 指针。
- Host 函数中解引用 Device 指针时报错。
- 把 `hostMalloc` 的结果直接传给 kernel 时报错。
- 把 `malloc` 的结果传给普通 Host 解引用时报错。
- kernel 调用 `memcpyH2D/D2H`、`malloc` 或 `free` 时报错。

无法静态判断时允许通过显式转换，但转换必须使用：

```c
void* lrDevicePointer(void* p);
void* lrHostPointer(void* p);
```

转换不生成访问或 DMA，只改变编译器地址空间属性。

### 5.7 代码生成限制

Device 后端必须：

- 只分配 `r0`~`r15`。
- 不生成 `ECALL`、除法指令和 Host MMIO 地址。
- 生成可重定位到 Runtime Code 区的位置无关代码，或生成链接期确定 SRAM 地址的镜像。
- 在 descriptor 写完后保留 `FENCE`。
- 把 MMIO 访问标记为 volatile 和外部副作用。

Host 后端必须：

- 使用 LR32I ABI。
- 把 launch 变成普通 Runtime 调用。
- 不把 kernel 函数内联进 Host 程序。

## 6. 编译与运行流程

```text
kernel.cl
  └─ Device Compiler → kernel image

host.c + kernel image
  └─ Host Compiler → host program

host program
  ├─ hostMalloc
  ├─ malloc
  ├─ memcpyH2D
  ├─ lrLaunch
  │    ├─ DMA kernel/params
  │    ├─ START Scalar Core
  │    └─ kernel 使用 Device 指针和 __lr_* 内建
  └─ memcpyD2H
```

## 7. 最小验收

Runtime：

- Host/Device 分配与释放正确，重复释放和越界拷贝被拒绝。
- Heap 碎片经过 `free` 后可再次分配。
- kernel 运行中 DMA 和 `malloc/free` 返回 `BUSY`。
- H2D、kernel、D2H 的最终 Host 数据与 CPU 参考结果一致。

编译器：

- `<<<1,1>>>` 生成正确的参数块和 `lrLaunch`。
- kernel prologue 从 `r1` 读取全部参数。
- 一个 `__lr_bmm` 只生成一个 descriptor、一次 START 和一段轮询。
- Host 指针传入 kernel、kernel 内 DMA 和非法 launch 维度都能编译失败。

## 8. 暂不实现

- `cudaMallocManaged` 风格的自动迁移。
- kernel 内动态申请 SRAM。
- 多维 grid/block 和线程原语。
- 多个 kernel 同时驻留并互相调用。
- 图优化、算子融合和自动 DMA 插入。
