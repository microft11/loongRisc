# LoongRisc 编译器规范

本文件定义 LoongRisc 的编译器侧约束。
ISA 语义以 `docs/isa/isa-spec.md` 为准。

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

异构平台 v1 为 DMA、Matrix 和 Vector 固定功能操作提供 builtin。builtin 在用户代码中表现为函数，但后端将其展开为 MMIO 配置、trigger 与 polling，不生成新的 CPU opcode。

```c
int __builtin_lr_dma_h2d(const void *host_src,
                         unsigned int sram_dst,
                         unsigned int bytes);
int __builtin_lr_dma_d2h(unsigned int sram_src,
                         void *host_dst,
                         unsigned int bytes);

int __builtin_lr_bmm(unsigned int a_sram,
                     unsigned int b_sram,
                     unsigned int c_sram,
                     const struct lr_bmm_config *config);

int __builtin_lr_vadd(unsigned int src0, unsigned int src1,
                      unsigned int dst, unsigned int length,
                      unsigned int type);
int __builtin_lr_vmul(/* 参数同 vadd */);
int __builtin_lr_vmax(/* 参数同 vadd */);
int __builtin_lr_vrelu(unsigned int src, unsigned int dst,
                       unsigned int length, unsigned int type);
int __builtin_lr_vrequant(unsigned int src, unsigned int dst,
                          unsigned int length,
                          int multiplier, unsigned int shift,
                          int out_zero_point);
```

### 4.1 降级规则

| Builtin | MMIO 降级 |
| --- | --- |
| `dma_h2d/d2h` | 写 DMA 地址、长度和方向，START，然后轮询 STATUS |
| `bmm` | 写 Matrix 地址、shape、量化参数，START，然后轮询 STATUS |
| `vadd/vmul/vmax/vrelu/vrequant` | 写 Vector 地址、长度、类型和 OP，START，然后轮询 STATUS |

以 `__builtin_lr_bmm` 为例：

```asm
LUI  rBase, 0xFFFF
ORI  rBase, rBase, 0x2000
SW   rA,      0x00(rBase)
SW   rB,      0x04(rBase)
SW   rC,      0x08(rBase)
; 继续写 BATCH/M/N/K 与量化参数
ADDI rTmp, r0, 1
SW   rTmp,    0x40(rBase)   ; START
.wait:
LW   rStatus, 0x44(rBase)
ADDI rTmp, r0, 1            ; BUSY
BEQ  rStatus, rTmp, .wait
```

后端在 DONE 时返回 0，在 ERROR 时读取 ERROR 寄存器并返回非零。

### 4.2 编译器实现阶段

在 LLVM/Clang 后端尚未完成前，Runtime 使用 `volatile uint32_t*` 直接访问 MMIO，用户 API 保持不变。后端完成后：

1. 用户 API `lrBmm` 调用 target builtin。
2. builtin 转为目标相关 LLVM intrinsic。
3. intrinsic 展开为 `LUI/ORI/SW/LW/BEQ` 序列。
4. MMIO 访存标记为 volatile/side-effecting，不能被删除或重排。

### 4.3 内存副作用

- DMA H2D builtin 对 Host 输入具有读取副作用。
- DMA D2H builtin 对 Host 输出具有写入副作用。
- Matrix/Vector builtin 读写 Device SRAM，必须被视为外部可观察副作用。
- 第一版 MMIO 强序、Host DRAM 无 cache，不额外插入 `FENCE`。
- 未来加入 cache/弱序后，在 trigger 前和完成后增加目标相关 fence/cache 维护。

## 5. 后端启动清单

- 定义目标寄存器信息（`r0-r31` 与别名，PC 独立）
- 实现调用约定与栈帧生成
- 添加核心 ISA 指令选择模式
- 添加 DMA/Matrix/Vector builtin 与 MMIO 展开
- 需要时添加 `MOV/NOP` 伪指令展开
- 按 `encoding-table.md` 实现 MC 编解码
- 实现汇编解析与打印
- 添加基础代码生成测试（MIR + asm）

## 6. 测试建议

- ABI：调用者/被调用者保存正确性
- 分支：前向/后向位移边界
- 立即数：符号扩展/零扩展行为
- Builtin：每个 builtin 产出正确寄存器写、START 和 polling
- 内存序：MMIO 访问保持 volatile 且不跨 builtin 重排
- Runtime：普通 MMIO 实现与 builtin 实现行为一致
- 端到端 C 测试：循环、递归、访存、函数调用链
