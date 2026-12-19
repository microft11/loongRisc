# LoongRisc 编译器规范

本文件定义 LoongRisc 的编译器侧约束。
ISA 语义以 `docs/isa/isa-spec.md` 为准。
LLVM 精简、builtin 前端/后端转换与分阶段里程碑见 `docs/compiler/llvm-plan.md`。

## 1. 适用范围

- C/C++ 整数程序代码生成
- 前端、后端与运行时之间的 ABI 约定
- 异构扩展 builtin/intrinsic 映射规则

## 2. ABI 约定

### 2.1 寄存器约定

| 寄存器 | 别名 | 角色 | 保存者 |
| --- | --- | --- | --- |
| `r0` | `zero` | 常量 0 | 无 |
| `r1-r4` | `a0-a3` | 参数；`a0` 返回值 | 调用者 |
| `r5-r7` | `t0-t2` | 临时 | 调用者 |
| `r8-r15` | `s0-s7` | 保存寄存器 | 被调用者 |
| `r16-r23` | `t3-t10` | 临时 | 调用者 |
| `r24-r27` | `s8-s11` | 保存寄存器 | 被调用者 |
| `r28` | `fp` | 帧指针/保存寄存器 | 被调用者 |
| `r29` | `gp` | 全局指针 | 固定 |
| `r30` | `sp` | 栈指针 | 固定 |
| `r31` | `lr` | 链接寄存器 | 调用序列 |

### 2.2 栈帧规则

- 栈向下增长（高地址到低地址）
- 栈在函数调用边界按 16 字节对齐
- 前 4 个整数参数通过 `r1-r4` 传递
- 额外参数由调用点压栈传递
- 32 位返回值放在 `r1`
- 需要时 64 位返回值放在 `r1/r2`
- 被调用者使用 `r8-r15`、`r24-r28` 时必须保存并恢复

### 2.3 标准调用序列

- 调用：`JAL target`（返回地址写入 `r31`）
- 返回：`JR r31`（伪指令 `RET`）
- 非叶子函数若会覆盖 `r31`，需显式保存恢复

## 3. 立即数与分支降级规则

- 算术立即数：`imm16` 符号扩展
- 逻辑立即数（`ANDI/ORI/XORI`）：`imm16` 零扩展
- 分支位移：PC 相对，按 4 字节缩放
- 超范围分支/跳转：由编译器生成跳板或 veneer

## 4. Builtin 与 Intrinsic 映射

CUDA 风格 launch、内存地址空间和 Device 内建函数的实现要求见 `docs/programming/cuda-style-impl-spec.md`。

编译器提供两个目标：

- **Host 目标**：LR32I 1.1，生成 Host 程序。
- **Device 目标**：LR32S 1.0，生成 Scalar kernel binary。

### 4.1 Host builtin

Host 侧可提供 DMA 与 Scalar 启动 builtin：

```c
int __builtin_lr_dma_h2d(const void *host_src,
                         unsigned int sram_dst,
                         unsigned int bytes);
int __builtin_lr_dma_d2h(unsigned int sram_src,
                         void *host_dst,
                         unsigned int bytes);
int __builtin_lr_scalar_launch(unsigned int entry,
                               unsigned int stack_top,
                               const unsigned int args[4]);
```

它们展开为 Host MMIO 配置、START 和 polling。

### 4.2 Device builtin

Device kernel 只通过 descriptor 启动 M/V：

```c
int __builtin_lr_matrix_start(const void *matrix_desc);
int __builtin_lr_vector_start(const void *vector_desc);
void __builtin_lr_device_exit(unsigned int exit_code);
```

Matrix/Vector builtin 展开为：

1. `FENCE`，保证 descriptor 写完。
2. 写 `DESC_ADDR`。
3. 写 `CONTROL.START`。
4. 轮询 STATUS。
5. ERROR 时返回错误，DONE 时返回 0。

`device_exit(code)` 把 code 放入 `r1` 并生成 `HALT`。

### 4.3 LR32S 限制

- 只分配 `r0-r15`。
- 使用 Device ABI：`r1-r4` 参数、`r13=sp`、`r14=lr`。
- 不生成 ECALL、LR32DIV 或 Host MMIO 访问。
- kernel 以位置无关方式链接到 Device SRAM。

### 4.4 实现阶段

后端完成前，Host/Device Runtime 都可用 volatile MMIO 和内联汇编实现。完成后 builtin 转为目标 intrinsic，再展开为 `LUI/ORI/SW/LW/BEQ/FENCE/HALT`。

所有 MMIO 和 descriptor builtin 都有外部副作用，不得删除、合并或跨越相关访存重排。

## 5. 后端启动清单

- 定义目标寄存器信息（`r0-r31` 与别名，PC 独立）
- 实现调用约定与栈帧生成
- 添加核心 ISA 指令选择模式
- 增加 LR32S 子目标、16 GPR 与 Device ABI
- 添加 Host DMA/Scalar builtin
- 添加 Device Matrix/Vector descriptor builtin
- 需要时添加 `MOV/NOP` 伪指令展开
- 按 `encoding-table.md` 实现 MC 编解码
- 实现汇编解析与打印
- 添加基础代码生成测试（MIR + asm）

## 6. 测试建议

- ABI：调用者/被调用者保存正确性
- 分支：前向/后向位移边界
- 立即数：符号扩展/零扩展行为
- Host builtin：DMA/Scalar 启动序列正确
- Device builtin：FENCE、DESC_ADDR、START、polling、HALT 正确
- LR32S：不分配 r16-r31，不生成禁止指令
- 内存序：MMIO 访问保持 volatile 且不跨 builtin 重排
- Runtime：普通 MMIO 实现与 builtin 实现行为一致
- 端到端 C 测试：循环、递归、访存、函数调用链
