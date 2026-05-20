# Design Document: Custom OS

## Overview

本设计文档描述了一个教育性质的自制操作系统的技术架构。该系统从裸机启动，经历引导加载、CPU 模式切换、内核初始化、中断配置到键盘输入处理的完整流程。

### 设计目标

- **最小可运行**：实现从开机到键盘输入的完整链路
- **清晰分层**：Bootloader（汇编）→ 内核入口（汇编）→ 内核主体（C）
- **可调试**：支持 QEMU + GDB 调试，方便学习和排错
- **教育优先**：代码结构清晰，注释充分，便于理解底层原理

### 技术选型

| 组件 | 技术 | 理由 |
|------|------|------|
| 汇编器 | NASM | Intel 语法，可读性好，OS 开发社区主流 |
| C 编译器 | i686-elf-gcc | 标准交叉编译器，生成无宿主依赖的 ELF 目标文件 |
| 链接器 | i686-elf-ld | 配合 gcc，支持自定义链接脚本 |
| 模拟器 | QEMU (qemu-system-i386) | 开源、快速、支持 GDB 调试 |
| 构建工具 | GNU Make | 简单可靠，适合小型项目 |

## Architecture

### 系统启动流程

整个系统的启动流程如下图所示：

```mermaid
sequenceDiagram
    participant BIOS
    participant Bootloader
    participant Kernel

    BIOS->>Bootloader: 加载磁盘第一扇区到 0x7C00
    Note over Bootloader: Real Mode (16-bit)
    Bootloader->>Bootloader: 初始化段寄存器和栈
    Bootloader->>Bootloader: 用 INT 0x13 从磁盘读取内核到 0x1000
    Bootloader->>Bootloader: 设置 GDT
    Bootloader->>Bootloader: 开启 A20 地址线
    Bootloader->>Bootloader: 设置 CR0.PE=1，远跳转
    Note over Bootloader: Protected Mode (32-bit)
    Bootloader->>Bootloader: 设置 32 位段寄存器和栈
    Bootloader->>Kernel: 跳转到 0x1000
    Kernel->>Kernel: 清屏，显示欢迎信息
    Kernel->>Kernel: 初始化 IDT
    Kernel->>Kernel: 重映射 PIC
    Kernel->>Kernel: 注册键盘中断处理
    Kernel->>Kernel: STI 开启中断
    Kernel->>Kernel: 进入主循环 (HLT)
```

### 内存布局

```
Memory Map (Protected Mode):
┌─────────────────────────────────┐ 0xFFFFFFFF (4GB)
│         (未使用)                 │
├─────────────────────────────────┤ 0x000B8000
│     VGA Text Mode Buffer        │ 4000 bytes (80×25×2)
├─────────────────────────────────┤ 0x000B7000
│         (未使用)                 │
├─────────────────────────────────┤ 0x00090000
│     Protected Mode Stack        │ ↓ grows downward
├─────────────────────────────────┤
│         (未使用)                 │
├─────────────────────────────────┤ 0x00009000
│     Real Mode Stack             │ ↓ grows downward (used by bootloader)
├─────────────────────────────────┤
│         (未使用)                 │
├─────────────────────────────────┤ 0x00007E00
│     Bootloader (512 bytes)      │ 0x7C00 - 0x7DFF
├─────────────────────────────────┤ 0x00007C00
│         (未使用)                 │
├─────────────────────────────────┤ 0x00001000
│     Kernel (loaded here)        │ up to 15 sectors = 7680 bytes
├─────────────────────────────────┤ 0x00001000
│     IVT / BDA (BIOS data)       │ 0x0000 - 0x0FFF
└─────────────────────────────────┘ 0x00000000
```

### 项目目录结构

```
my-os/
├── Makefile                  # 构建系统入口
├── boot/
│   └── bootloader.asm        # 引导加载程序（512 字节 MBR）
├── kernel/
│   ├── kernel_entry.asm      # 内核汇编入口（调用 kernel_main）
│   ├── kernel.c              # 内核主逻辑（kernel_main, VGA 输出）
│   ├── idt.c                 # IDT 初始化和异常处理
│   ├── idt.h                 # IDT 数据结构定义
│   ├── isr.asm               # 中断服务例程汇编桩
│   ├── pic.c                 # PIC 重映射和配置
│   ├── pic.h                 # PIC 接口定义
│   ├── keyboard.c            # 键盘中断处理和扫描码映射
│   ├── keyboard.h            # 键盘接口定义
│   ├── ports.h               # I/O 端口读写内联函数
│   └── types.h               # 基本类型定义 (uint8_t, uint16_t, uint32_t)
└── os-image.img              # 生成的可启动磁盘镜像
```

## Components and Interfaces

### 1. Build System (Makefile)

构建系统负责编译、链接和生成可启动磁盘镜像。

```makefile
# 关键变量
ASM = nasm
CC = i686-elf-gcc
LD = i686-elf-ld
QEMU = qemu-system-i386

CFLAGS = -ffreestanding -m32 -nostdlib -nostdinc -fno-builtin -fno-stack-protector -Wall -Wextra
LDFLAGS = --oformat binary -Ttext 0x1000

# 关键目标
all: os-image.img
run: os-image.img → qemu-system-i386 -drive format=raw,file=$<
debug: os-image.img → qemu-system-i386 -s -S -drive format=raw,file=$<
clean: rm -f *.o *.bin *.img
```

**构建流程：**

```mermaid
graph LR
    A[bootloader.asm] -->|nasm -f bin| B[bootloader.bin]
    C[kernel_entry.asm] -->|nasm -f elf32| D[kernel_entry.o]
    E[kernel.c] -->|i686-elf-gcc| F[kernel.o]
    G[idt.c] -->|i686-elf-gcc| H[idt.o]
    I[isr.asm] -->|nasm -f elf32| J[isr.o]
    K[pic.c] -->|i686-elf-gcc| L[pic.o]
    M[keyboard.c] -->|i686-elf-gcc| N[keyboard.o]
    D & F & H & J & L & N -->|i686-elf-ld| O[kernel.bin]
    B & O -->|cat| P[os-image.img]
```

**工具检查机制：** Makefile 在编译前使用 `which` 命令检查所有必需工具是否存在于 PATH 中。

### 2. Bootloader (boot/bootloader.asm)

引导加载程序是一个 512 字节的 MBR，用纯 NASM 汇编编写。

**接口（对外）：**
- 输入：BIOS 通过 DL 寄存器传递启动驱动器号
- 输出：将内核加载到 0x1000 并跳转执行

**内部流程：**

```nasm
; 伪代码结构
[org 0x7C00]
[bits 16]

boot_start:
    ; 1. 初始化段寄存器
    xor ax, ax
    mov ds, ax
    mov es, ax
    ; 2. 设置栈
    mov ss, ax
    mov sp, 0x9000
    ; 3. 保存启动驱动器号
    mov [BOOT_DRIVE], dl
    ; 4. 从磁盘读取内核
    call load_kernel
    ; 5. 切换到保护模式
    call switch_to_pm
    ; (不会返回到这里)

load_kernel:
    ; INT 0x13, AH=0x02
    ; 读取 15 个扇区到 0x1000
    ...

switch_to_pm:
    ; 加载 GDT
    lgdt [gdt_descriptor]
    ; 开启 A20
    ; CLI
    ; 设置 CR0.PE
    ; 远跳转到 32 位代码
    jmp 0x08:pm_entry

[bits 32]
pm_entry:
    ; 设置 32 位段寄存器
    ; 跳转到内核
    jmp 0x1000

; GDT 定义
gdt_start: ...
gdt_code:  ... ; access=0x9A, flags=0xCF
gdt_data:  ... ; access=0x92, flags=0xCF
gdt_end:
gdt_descriptor: dw gdt_end - gdt_start - 1
                dd gdt_start

; 填充到 510 字节 + 魔数
times 510 - ($ - $$) db 0
dw 0xAA55
```

### 3. Kernel Entry (kernel/kernel_entry.asm)

内核的汇编入口点，负责调用 C 语言的 `kernel_main`。

```nasm
[bits 32]
[extern kernel_main]

global _start
_start:
    call kernel_main
    ; kernel_main 不应返回，但以防万一：
    cli
    hlt
```

### 4. VGA Text Mode Output (kernel/kernel.c)

**接口定义：**

```c
// types.h
typedef unsigned char      uint8_t;
typedef unsigned short     uint16_t;
typedef unsigned int       uint32_t;

// kernel.c - 公开接口
void kernel_main(void);
void clear_screen(void);
void put_char(char c, uint8_t color);
void print_string(const char* str, uint8_t color);

// 内部状态
static uint16_t* const VGA_BUFFER = (uint16_t*)0xB8000;
static int cursor_row = 0;
static int cursor_col = 0;

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
```

**颜色编码方案：**
```
Bit:  7  6  5  4  3  2  1  0
      │  └──┬──┘  │  └──┬──┘
      │     │     │     └── Foreground color (0-7)
      │     │     └──────── Foreground intensity
      │     └────────────── Background color (0-7)
      └──────────────────── Blink
```

### 5. IDT (kernel/idt.c, kernel/idt.h)

**数据结构：**

```c
// idt.h
struct idt_entry {
    uint16_t offset_low;    // Handler 地址低 16 位
    uint16_t selector;      // 代码段选择子 (0x08)
    uint8_t  zero;          // 保留，必须为 0
    uint8_t  type_attr;     // 类型和属性 (0x8E = 32-bit interrupt gate)
    uint16_t offset_high;   // Handler 地址高 16 位
} __attribute__((packed));

struct idt_descriptor {
    uint16_t limit;         // IDT 大小 - 1 (256*8 - 1 = 2047)
    uint32_t base;          // IDT 数组基地址
} __attribute__((packed));

// 接口
void idt_init(void);
void idt_set_gate(uint8_t num, uint32_t handler_addr);
void idt_load(void);  // 执行 LIDT 指令
```

### 6. ISR Stubs (kernel/isr.asm)

中断服务例程的汇编桩，提供统一的栈帧格式：

```nasm
; 对于不自动压入错误码的中断（如 vector 0, 6）
%macro ISR_NOERRCODE 1
global isr%1
isr%1:
    push dword 0        ; 压入假的错误码，统一栈帧
    pushad              ; 保存所有通用寄存器
    call isr_handler_%1 ; 调用 C 处理函数
    popad               ; 恢复寄存器
    add esp, 4          ; 弹出假错误码
    iret                ; 中断返回
%endmacro

; 对于自动压入错误码的中断（如 vector 8, 13, 14）
%macro ISR_ERRCODE 1
global isr%1
isr%1:
    ; CPU 已经压入了错误码，不需要再压
    pushad
    call isr_handler_%1
    popad
    add esp, 4          ; 弹出 CPU 压入的错误码
    iret
%endmacro

; IRQ 处理桩（用于硬件中断）
%macro IRQ_HANDLER 2
global irq%1
irq%1:
    pushad
    call irq_handler_%1
    popad
    iret
%endmacro
```

### 7. PIC Configuration (kernel/pic.c, kernel/pic.h)

**接口定义：**

```c
// pic.h
#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1
#define PIC_EOI    0x20

#define ICW1_INIT  0x11
#define ICW4_8086  0x01

void pic_init(void);                    // 重映射 PIC
void pic_send_eoi(uint8_t irq);         // 发送 EOI
void pic_set_mask(uint8_t irq);         // 屏蔽某个 IRQ
void pic_clear_mask(uint8_t irq);       // 取消屏蔽某个 IRQ

// ports.h - I/O 端口操作
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
```

**PIC 初始化序列：**

```mermaid
sequenceDiagram
    participant K as Kernel
    participant M as Master PIC (0x20/0x21)
    participant S as Slave PIC (0xA0/0xA1)

    K->>M: ICW1 = 0x11 (初始化)
    K->>S: ICW1 = 0x11 (初始化)
    K->>M: ICW2 = 0x20 (向量偏移 32)
    K->>S: ICW2 = 0x28 (向量偏移 40)
    K->>M: ICW3 = 0x04 (IRQ2 连接从片)
    K->>S: ICW3 = 0x02 (连接到主片 IRQ2)
    K->>M: ICW4 = 0x01 (8086 模式)
    K->>S: ICW4 = 0x01 (8086 模式)
    K->>M: 屏蔽寄存器 = 0xFD (只开 IRQ1)
    K->>S: 屏蔽寄存器 = 0xFF (全部屏蔽)
```

### 8. Keyboard Handler (kernel/keyboard.c, kernel/keyboard.h)

**接口定义：**

```c
// keyboard.h
void keyboard_init(void);              // 注册键盘中断处理
void keyboard_handler(void);           // IRQ1 中断处理函数

// keyboard.c 内部
static const char scancode_to_ascii[128] = {
    0,  0, '1','2','3','4','5','6','7','8','9','0','-','=', 0,
    0, 'q','w','e','r','t','y','u','i','o','p','[',']', '\n',
    0, 'a','s','d','f','g','h','j','k','l',';','\'','`',
    0, '\\','z','x','c','v','b','n','m',',','.','/', 0,
    '*', 0, ' ', ...
};
```

**键盘中断处理流程：**

```mermaid
flowchart TD
    A[IRQ1 中断触发] --> B[PUSHAD 保存寄存器]
    B --> C[inb 0x60 读取扫描码]
    C --> D{bit 7 == 1?}
    D -->|是: 松开键| H[跳过处理]
    D -->|否: 按下键| E[查表: scancode_to_ascii]
    E --> F{ASCII != 0?}
    F -->|否: 未映射键| H
    F -->|是| G{是退格键?}
    G -->|是| I[光标后退, 写空格]
    G -->|否| J[put_char 显示字符]
    I --> H
    J --> H
    H --> K[outb 0x20, 0x20 发送 EOI]
    K --> L[POPAD 恢复寄存器]
    L --> M[IRET 返回]
```

## Data Models

### GDT Entry (8 bytes)

```
Byte:  7    6    5    4    3    2    1    0
      ┌────┬────┬────┬────┬────┬────┬────┬────┐
      │Base│Flag│Lim │Acc │  Base Address     │Limit│
      │Hi  │+Lim│Hi  │ess │  (bits 23:0)     │Lo   │
      │31:24│Hi  │19:16│    │                  │15:0 │
      └────┴────┴────┴────┴────┴────┴────┴────┘

Code Segment: Base=0x00000000, Limit=0xFFFFF, Access=0x9A, Flags=0xC
Data Segment: Base=0x00000000, Limit=0xFFFFF, Access=0x92, Flags=0xC
```

### IDT Entry (8 bytes)

```
Byte:  7    6    5    4    3    2    1    0
      ┌─────────┬────┬────┬─────────┬─────────┐
      │Offset   │Attr│Zero│Selector │Offset   │
      │31:16    │    │    │(0x08)   │15:0     │
      └─────────┴────┴────┴─────────┴─────────┘

Type/Attributes = 0x8E:
  - P (Present) = 1
  - DPL (Privilege) = 00 (Ring 0)
  - Gate Type = 0xE (32-bit Interrupt Gate)
```

### VGA Character Cell (2 bytes)

```
Byte 1 (even address): ASCII character code
Byte 0 (odd address):  Color attribute
  Bits 7:    Blink
  Bits 6-4:  Background color (0-7)
  Bits 3-0:  Foreground color (0-15, with intensity bit)
```

### Interrupt Stack Frame

CPU 在中断发生时自动压栈的内容，加上我们的 ISR stub 额外压入的内容：

```
(高地址 - 栈底方向)
┌──────────────────┐
│ EFLAGS           │ ← CPU 自动压入
├──────────────────┤
│ CS               │ ← CPU 自动压入
├──────────────────┤
│ EIP              │ ← CPU 自动压入
├──────────────────┤
│ Error Code       │ ← CPU 自动压入（或 ISR stub 压入 0）
├──────────────────┤
│ EDI              │ ← PUSHAD
├──────────────────┤
│ ESI              │
├──────────────────┤
│ EBP              │
├──────────────────┤
│ ESP (original)   │
├──────────────────┤
│ EBX              │
├──────────────────┤
│ EDX              │
├──────────────────┤
│ ECX              │
├──────────────────┤
│ EAX              │ ← ESP 指向这里（栈顶）
└──────────────────┘
(低地址 - 栈顶方向)
```

### Scan Code Mapping Table

US QWERTY 键盘布局的扫描码到 ASCII 映射（Set 1）：

| Scan Code | Key | ASCII |
|-----------|-----|-------|
| 0x02-0x0B | 1-9, 0 | '1'-'9', '0' |
| 0x0E | Backspace | 0x08 |
| 0x10-0x19 | Q-P | 'q'-'p' |
| 0x1C | Enter | '\n' |
| 0x1E-0x26 | A-L | 'a'-'l' |
| 0x2C-0x32 | Z-M | 'z'-'m' |
| 0x39 | Space | ' ' |


## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system—essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

以下属性覆盖了本系统中可以通过属性基测试（Property-Based Testing）验证的核心逻辑。由于本项目大量涉及硬件交互和汇编代码，PBT 主要适用于内核中的纯 C 函数逻辑（VGA 输出、IDT 编码、PIC EOI 逻辑、扫描码处理）。Bootloader 和硬件配置部分更适合集成测试。

### Property 1: put_char 写入正确性与光标推进

*For any* valid cursor position (row in [0,24], col in [0,79]), any printable ASCII character c (c != '\n'), and any color byte, calling `put_char(c, color)` SHALL write the value `(color << 8) | c` at VGA buffer offset `(row * 80 + col) * 2`, and advance cursor_col by 1 (wrapping to next row if col was 79).

**Validates: Requirements 4.2, 4.5, 4.6**

### Property 2: 光标位置始终有效

*For any* sequence of `put_char` calls (with arbitrary characters including '\n'), the cursor position SHALL always satisfy: `0 <= cursor_row <= 24` and `0 <= cursor_col <= 79`.

**Validates: Requirements 4.4**

### Property 3: 换行符处理

*For any* cursor position (row, col) where row < 24, calling `put_char('\n', color)` SHALL set cursor_col to 0 and cursor_row to row + 1, without writing any visible character to the VGA buffer at the current position.

**Validates: Requirements 4.7**

### Property 4: 屏幕滚动保持内容

*For any* screen state where all 25 rows contain content, when a new line is needed (cursor_row would reach 25), the scroll operation SHALL copy the content of rows 1-24 to rows 0-23 (each row is 80 uint16_t values), clear row 24 with space characters (0x20) paired with color 0x07, and set cursor_row to 24.

**Validates: Requirements 4.8**

### Property 5: print_string 等价于逐字符 put_char

*For any* null-terminated string str and color byte, calling `print_string(str, color)` SHALL produce the same VGA buffer state and cursor position as calling `put_char(str[i], color)` for each character i from 0 to strlen(str)-1 in sequence.

**Validates: Requirements 4.3**

### Property 6: IDT 条目编码正确性

*For any* interrupt vector number n (0-255) and any 32-bit handler address addr, calling `idt_set_gate(n, addr)` SHALL produce an IDT entry where: offset_low = addr & 0xFFFF, offset_high = (addr >> 16) & 0xFFFF, selector = 0x08, zero = 0, and type_attr = 0x8E.

**Validates: Requirements 5.1, 5.2**

### Property 7: PIC EOI 发送逻辑

*For any* IRQ number in [0, 15], `pic_send_eoi(irq)` SHALL: (a) always send byte 0x20 to port 0x20 (master PIC), and (b) if irq >= 8, also send byte 0x20 to port 0xA0 (slave PIC) before sending to master.

**Validates: Requirements 6.5, 6.6**

### Property 8: 扫描码分类（按下 vs 松开）

*For any* byte value scancode in [0, 255], if `(scancode & 0x80) == 0` then it SHALL be classified as a key press event (triggering ASCII lookup), otherwise it SHALL be classified as a key release event (no action taken).

**Validates: Requirements 7.5, 7.6**

### Property 9: 扫描码到 ASCII 映射一致性

*For any* scan code in [0, 127], the lookup table `scancode_to_ascii[scancode]` SHALL return either 0 (unmapped key) or the correct ASCII character for the US QWERTY keyboard layout. Specifically, for alphabetic keys the returned character SHALL be the lowercase letter corresponding to that physical key position.

**Validates: Requirements 7.4**

### Property 10: 退格键处理

*For any* cursor position where cursor_col > 0, when a backspace key press is processed, the cursor SHALL move back by one column (cursor_col decremented by 1), and a space character (0x20) with color 0x07 SHALL be written at the new cursor position in the VGA buffer.

**Validates: Requirements 7.9**

## Error Handling

### 引导阶段错误处理

| 错误场景 | 处理方式 | 恢复策略 |
|----------|----------|----------|
| 磁盘读取失败 (INT 0x13 CF=1) | 显示 "Disk read error!" 并 HLT | 无法恢复，需要重启 |
| 内核文件过大 (>15 扇区) | 编译时检查（Makefile 验证） | 构建失败，提示用户 |
| 缺少构建工具 | Makefile 输出缺失工具名称并 exit 1 | 安装缺失工具后重试 |

### 内核异常处理

| 异常 | 向量号 | 处理方式 |
|------|--------|----------|
| Division Error | 0 | 显示 "EXCEPTION: Division by Zero"，CLI + HLT |
| Invalid Opcode | 6 | 显示 "EXCEPTION: Invalid Opcode"，CLI + HLT |
| Double Fault | 8 | 显示 "EXCEPTION: Double Fault"，CLI + HLT |
| General Protection Fault | 13 | 显示 "EXCEPTION: General Protection Fault"，CLI + HLT |
| Page Fault | 14 | 显示 "EXCEPTION: Page Fault"，CLI + HLT |
| 未注册中断 | 0-255 | isr_default_handler 直接 IRET 返回 |

**设计决策：** 在这个教育阶段，所有 CPU 异常都采用"显示错误信息 + 停机"的策略。这是因为：
1. 我们还没有进程管理，无法"杀死"出错的进程
2. 继续执行可能导致级联错误
3. 停机后可以用 GDB 检查系统状态进行调试

### 键盘输入错误处理

| 场景 | 处理方式 |
|------|----------|
| 未映射的扫描码 (lookup=0) | 静默忽略，发送 EOI |
| 松开键事件 (bit 7 set) | 静默忽略，发送 EOI |
| 退格在行首 (cursor_col=0) | 不执行任何操作 |

### I/O 端口操作

所有 I/O 端口操作（`inb`/`outb`）不进行错误检查，因为：
- x86 I/O 指令没有错误返回机制
- 写入无效端口不会产生异常（只是无效果）
- 这是裸机编程的标准做法

## Testing Strategy

### 测试分层

本项目采用分层测试策略，因为不同组件有不同的可测试性：

```
┌─────────────────────────────────────────────┐
│  集成测试 (QEMU + GDB)                       │
│  - 完整启动流程验证                           │
│  - 硬件交互验证                              │
│  - 中断触发和处理验证                         │
├─────────────────────────────────────────────┤
│  属性基测试 (Property-Based Testing)          │
│  - VGA 输出逻辑 (put_char, print_string)     │
│  - 光标管理和屏幕滚动                         │
│  - IDT 条目编码                              │
│  - PIC EOI 逻辑                              │
│  - 扫描码处理                                │
├─────────────────────────────────────────────┤
│  单元测试 (Example-Based)                     │
│  - GDT 条目值验证                            │
│  - 特定异常处理注册                           │
│  - 欢迎信息显示                              │
│  - 特定扫描码映射                            │
├─────────────────────────────────────────────┤
│  冒烟测试 (Smoke Tests)                       │
│  - Makefile 目标存在性                        │
│  - 编译标志正确性                            │
│  - 工具链可用性检查                           │
│  - 磁盘镜像结构 (512 字节 + 0xAA55)          │
└─────────────────────────────────────────────┘
```

### 属性基测试配置

**测试框架：** [theft](https://github.com/silentbicycle/theft) (C 语言属性基测试库)

选择 theft 的理由：
- 纯 C 实现，无外部依赖
- 支持自定义生成器
- 轻量级，适合嵌入式/OS 开发环境
- 支持缩小（shrinking）失败用例

**测试配置：**
- 每个属性测试最少运行 **100 次迭代**
- 每个测试用注释标注对应的设计属性
- 标注格式：`/* Feature: custom-os, Property {number}: {property_text} */`

**测试环境：**
- 属性基测试和单元测试在宿主机（macOS/Linux）上运行
- 需要 mock VGA buffer（用普通数组替代 0xB8000）
- 需要 mock I/O 端口操作（记录 outb 调用序列）
- 内核 C 代码需要条件编译支持：`#ifdef TESTING` 切换 mock 实现

**Mock 策略：**

```c
#ifdef TESTING
// 测试时使用普通数组模拟 VGA buffer
static uint16_t mock_vga_buffer[80 * 25];
#define VGA_BUFFER mock_vga_buffer

// 测试时记录 I/O 操作
typedef struct { uint16_t port; uint8_t value; } io_record_t;
static io_record_t io_log[256];
static int io_log_count = 0;

static inline void outb(uint16_t port, uint8_t val) {
    io_log[io_log_count++] = (io_record_t){port, val};
}
#else
// 真实硬件
#define VGA_BUFFER ((uint16_t*)0xB8000)
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}
#endif
```

### 集成测试

集成测试使用 QEMU + GDB 自动化脚本：

1. **启动测试**：启动 QEMU，用 GDB 验证执行到达 kernel_main
2. **VGA 输出测试**：检查 QEMU 内存 0xB8000 区域包含欢迎信息
3. **键盘测试**：通过 QEMU monitor 发送按键事件，验证屏幕输出
4. **异常测试**：注入除零操作，验证异常信息显示

### 单元测试

使用简单的 assert 宏进行示例测试：

```c
// 测试 GDT 条目值
void test_gdt_code_segment(void) {
    // access byte = 0x9A, flags = 0xC, limit = 0xFFFFF
    assert(gdt[1].access == 0x9A);
    assert(gdt[1].flags == 0xCF);  // flags + limit high nibble
}

// 测试特定扫描码映射
void test_scancode_mapping(void) {
    assert(scancode_to_ascii[0x1E] == 'a');
    assert(scancode_to_ascii[0x39] == ' ');
    assert(scancode_to_ascii[0x1C] == '\n');
}
```

### 不适用 PBT 的部分

以下组件不使用属性基测试，原因如下：

| 组件 | 原因 | 替代测试方式 |
|------|------|-------------|
| Bootloader (汇编) | 纯汇编代码，无法在宿主机运行 | QEMU 集成测试 |
| GDT 定义 | 固定值，不是参数化函数 | 单元测试验证字节值 |
| PIC 初始化序列 | 硬件 I/O 序列，行为不随输入变化 | 集成测试 + mock 验证调用序列 |
| CPU 模式切换 | 特权指令，只能在裸机/模拟器执行 | QEMU + GDB 验证 |
| ISR 汇编桩 | 汇编代码，依赖真实中断机制 | QEMU 集成测试 |
