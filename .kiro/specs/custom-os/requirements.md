# Requirements Document

## Introduction

本项目是一个教育性质的自制操作系统（Custom OS）项目。目标是从零开始，一步步构建一个能在真实硬件（或模拟器）上运行的简单操作系统。

### 为什么要自己写操作系统？

当你按下电脑电源键时，发生了什么？BIOS 从磁盘读取第一个扇区（512字节）到内存，然后跳转执行它。这 512 字节就是我们要写的第一段代码——引导加载程序（Bootloader）。它负责把我们的内核加载到内存，然后把控制权交给内核。

### 我们要用什么语言？

- **汇编语言（NASM 语法）**：用于 Bootloader 和一些底层硬件交互代码。汇编是唯一能直接控制 CPU 寄存器和执行特权指令的方式。
- **C 语言**：用于内核的主要逻辑。C 语言足够底层，可以直接操作内存地址，同时比汇编更易读写。（你的 C++ 经验在这里很有帮助，C 是 C++ 的子集）

### 整体路线图

| 阶段 | 内容 | 你将学到什么 |
|------|------|-------------|
| 阶段一 | 引导加载程序 | 计算机如何启动、CPU 模式切换 |
| 阶段二 | 内核基础 | 屏幕输出、中断机制、键盘输入 |
| 阶段三 | 内存管理 | 分页、虚拟内存、堆分配 |
| 阶段四 | 进程管理 | 多任务、上下文切换、调度 |
| 阶段五 | 文件系统 | 磁盘读写、文件组织 |
| 阶段六 | 用户空间 | 系统调用、Shell 命令行 |

**本文档聚焦阶段一和阶段二**——这是一切的基础。

## Glossary

以下是本文档中用到的专业术语，每个都用大白话解释：

- **Bootloader（引导加载程序）**: 电脑开机后运行的第一段代码。BIOS 把磁盘第一个扇区（512字节）加载到内存地址 0x7C00，然后跳转到那里执行。我们的 Bootloader 负责加载内核并启动它。
- **Kernel（内核）**: 操作系统的"大脑"。它管理所有硬件资源（CPU、内存、磁盘），并为应用程序提供服务。
- **Real_Mode（实模式）**: CPU 开机时的默认模式。只能使用 16 位指令，最多访问 1MB 内存。这是 1981 年 IBM PC 的兼容模式，非常受限。
- **Protected_Mode（保护模式）**: CPU 的 32 位模式。可以访问 4GB 内存，支持内存保护（一个程序崩溃不会影响其他程序）。我们需要从 Real_Mode 切换到这里。
- **GDT（全局描述符表）**: 一个数据结构，告诉 CPU "内存被分成了哪些段，每段有什么权限"。切换到 Protected_Mode 之前必须设置它。可以理解为内存的"权限表"。
- **IDT（中断描述符表）**: 一个数据结构，告诉 CPU "当某个事件发生时（比如键盘按下、除零错误），应该跳转到哪个函数去处理"。类似于一个事件处理函数的注册表。
- **VGA_Text_Mode（VGA 文本模式）**: 最简单的屏幕输出方式。内存地址 0xB8000 开始的区域直接映射到屏幕，往那里写入字节就能在屏幕上显示字符。每个字符占 2 字节：1 字节是 ASCII 码，1 字节是颜色。
- **MBR（主引导记录）**: 磁盘的第一个扇区（512字节）。最后两个字节必须是 0x55AA，这是 BIOS 识别"这是一个可启动磁盘"的标志。
- **Cross_Compiler（交叉编译器）**: 在你的电脑（macOS/Linux）上编译出能在另一个平台（我们的裸机 x86 OS）上运行的代码的编译器。我们用 i686-elf-gcc。
- **QEMU（模拟器）**: 一个虚拟机软件，可以模拟一台完整的 x86 电脑。我们用它来测试操作系统，不需要每次都重启真实电脑。
- **PIC（可编程中断控制器）**: 一个硬件芯片，负责管理硬件中断信号。键盘按下、定时器到期等事件都通过 PIC 通知 CPU。
- **I/O_Port（I/O 端口）**: CPU 与外部设备通信的通道。通过 `in` 和 `out` 汇编指令读写特定端口号来控制硬件（比如端口 0x60 是键盘数据端口）。
- **Scan_Code（扫描码）**: 键盘硬件发送的原始按键编码。每个物理按键有唯一的扫描码，需要通过查表转换为 ASCII 字符。

## Requirements

### Requirement 1: 开发环境搭建

**User Story:** 作为一个操作系统开发者，我想要一键搭建完整的开发和测试环境，以便能够编写代码、编译、运行和调试我的操作系统。

**背景说明：** 开发操作系统不能用普通的 gcc，因为普通 gcc 生成的代码依赖宿主操作系统（比如 Linux 的系统调用）。我们需要一个"交叉编译器"，它生成的代码不依赖任何操作系统——因为我们正在写操作系统本身。

#### Acceptance Criteria

1. THE Build_System SHALL provide a Makefile that compiles Bootloader assembly source files (.asm) using NASM assembler into flat binary format, and compiles Kernel assembly source files (.asm) into ELF object files (format elf32)
2. THE Build_System SHALL provide a Makefile that compiles C source files (.c) using the Cross_Compiler (i686-elf-gcc) with flags: -ffreestanding（不依赖标准库）, -m32（32位模式）, -nostdlib（不链接标准库）
3. THE Build_System SHALL link all Kernel object files using the cross-linker (i686-elf-ld) into a flat binary, and concatenate the Bootloader binary (first 512 bytes) with the Kernel binary to produce a single bootable disk image (.img)
4. WHEN the `make run` command is executed, THE Build_System SHALL launch qemu-system-i386 with the generated disk image loaded as a floppy or hard drive for testing
5. WHEN the `make clean` command is executed, THE Build_System SHALL remove all generated object files (.o) and binary artifacts (.bin, .img)
6. WHEN the `make debug` command is executed, THE Build_System SHALL launch qemu-system-i386 with GDB debugging support enabled (-s -S flags), pausing execution at startup and listening for GDB connections on the default port (1234)
7. IF any required build tool (nasm, i686-elf-gcc, i686-elf-ld, qemu-system-i386) is not found in the system PATH, THEN THE Build_System SHALL display an error message indicating which tool is missing and exit without attempting compilation

### Requirement 2: 引导加载程序（Bootloader）— 第一段运行的代码

**User Story:** 作为一个操作系统开发者，我想要实现一个引导加载程序，以便电脑开机后能够加载并启动我的操作系统内核。

**背景说明：** 当电脑开机时，BIOS 会检查磁盘第一个扇区（512字节）的最后两字节是否为 0x55AA。如果是，BIOS 就把这 512 字节加载到内存地址 0x7C00 并开始执行。这就是我们的 Bootloader。它的任务很简单：把内核从磁盘读到内存，然后跳转到内核代码开始执行。

#### Acceptance Criteria

1. THE Bootloader SHALL be exactly 512 bytes in size, padded with zeros if necessary, and the last two bytes SHALL be the magic number 0x55AA (this tells BIOS "this disk is bootable")
2. WHEN the BIOS loads the Bootloader, THE Bootloader SHALL set the origin address to 0x7C00 (via ORG directive or equivalent) so that all address calculations are correct relative to the BIOS load address
3. THE Bootloader SHALL initialize segment registers DS and ES to 0x0000 before any memory or disk operations, to ensure flat addressing in Real_Mode
4. THE Bootloader SHALL set up a valid stack by setting SS to 0x0000 and SP to 0x9000, providing 36KB of stack space in the safe memory region below the Bootloader, before any CALL or PUSH instructions are executed
5. THE Bootloader SHALL read the Kernel binary from disk starting at sector 2 (LBA 1) by loading a fixed count of 15 sectors (7680 bytes maximum kernel size) into memory at address 0x1000, using the boot drive number preserved from the BIOS-provided DL register
6. WHEN reading disk sectors, THE Bootloader SHALL use BIOS interrupt 0x13 (function AH=0x02) with parameters: AL=number of sectors to read, CH=cylinder 0, CL=starting sector 2, DH=head 0, DL=boot drive number, and ES:BX pointing to the destination buffer at 0x1000
7. IF a disk read error occurs (BIOS interrupt 0x13 returns with carry flag set), THEN THE Bootloader SHALL display an error message string on screen using BIOS interrupt 0x10 (function AH=0x0E for teletype output) and halt the CPU with the HLT instruction
8. WHEN all Kernel sectors are successfully loaded into memory, THE Bootloader SHALL transfer execution to the Kernel by performing a far jump or call to memory address 0x1000

### Requirement 3: 从实模式切换到保护模式 — 解锁 CPU 的全部能力

**User Story:** 作为一个操作系统开发者，我想要将 CPU 从 16 位实模式切换到 32 位保护模式，以便内核能够使用完整的 4GB 内存空间和内存保护功能。

**背景说明：** CPU 开机时处于"实模式"——一个为了兼容 1981 年 IBM PC 而保留的 16 位模式，只能访问 1MB 内存。我们需要切换到"保护模式"才能使用 32 位指令和 4GB 地址空间。切换过程有严格的步骤顺序，必须按照 Intel 手册规定的流程执行。

#### Acceptance Criteria

1. THE Bootloader SHALL define a GDT with exactly 3 entries (total 24 bytes): (1) 一个全零的 null descriptor（8 字节全为 0x00，CPU 要求第一项必须为空）, (2) 一个 code segment descriptor（基地址 0x00000000, 限长 0xFFFFF with granularity bit=1 表示 4KB 粒度即 4GB, access byte=0x9A 表示可执行可读, flags 高 4 位=0xC 表示 32 位保护模式段）, (3) 一个 data segment descriptor（基地址 0x00000000, 限长 0xFFFFF with granularity bit=1 即 4GB, access byte=0x92 表示可读写, flags 高 4 位=0xC 表示 32 位保护模式段）
2. THE Bootloader SHALL store the GDT base address and size limit (值为 23，即 3*8-1) in a 6-byte GDT descriptor structure (2 字节 size + 4 字节 base address), and load it into the CPU using the LGDT instruction
3. WHEN switching to Protected_Mode, THE Bootloader SHALL enable the A20 address line (通过向 I/O 端口 0x92 写入 0x02，或通过键盘控制器方法) to allow addressing memory beyond 1MB
4. WHEN switching to Protected_Mode, THE Bootloader SHALL disable all hardware interrupts using the CLI instruction (because Real_Mode 的中断处理程序在 Protected_Mode 下无法使用)
5. WHEN switching to Protected_Mode, THE Bootloader SHALL set bit 0 (PE bit) of the CR0 control register to 1 while preserving all other existing bits (使用 OR 操作: or eax, 0x1)
6. WHEN the PE bit has been set in CR0, THE Bootloader SHALL immediately execute a far jump (jmp 0x08:label) as the next instruction to flush the CPU instruction pipeline and load the new code segment selector (0x08 = GDT entry 1 的偏移量)
7. WHEN execution reaches the far jump target label (now in 32-bit Protected_Mode), THE Bootloader SHALL set all data segment registers (DS, ES, FS, GS, SS) to 0x10 (GDT entry 2 的偏移量, the data segment) and set ESP to a valid 32-bit stack address (e.g., 0x90000) to establish a usable stack for Protected_Mode
8. WHEN all segment registers and stack pointer are configured in Protected_Mode, THE Bootloader SHALL jump to the Kernel entry point at memory address 0x1000

### Requirement 4: 内核入口与屏幕输出 — 让内核"说话"

**User Story:** 作为一个操作系统开发者，我想要实现内核的入口点和屏幕输出功能，以便验证内核已成功启动，并能在屏幕上显示文字信息。

**背景说明：** 在保护模式下，我们不能再使用 BIOS 中断来输出文字了。但有一个更直接的方式：VGA 文本模式。内存地址 0xB8000 开始的区域直接映射到屏幕上的 80×25 个字符格子。每个格子占 2 字节——第一个字节是要显示的 ASCII 字符，第二个字节是颜色属性（前景色 + 背景色）。往这块内存写数据，屏幕上就立刻显示出来。

#### Acceptance Criteria

1. THE Kernel SHALL define a C entry point function `void kernel_main(void)` that is called by the Bootloader after the switch to Protected_Mode completes, and this function SHALL NOT return (it must end with an infinite loop or HLT instruction to prevent undefined behavior)
2. THE Kernel SHALL implement a `put_char(char c, uint8_t color)` function that writes one character and its color attribute to VGA_Text_Mode memory (address = 0xB8000 + (row * 80 + col) * 2)
3. THE Kernel SHALL implement a `print_string(const char* str, uint8_t color)` function that iterates through a null-terminated string and calls put_char for each character
4. THE Kernel SHALL maintain global variables `cursor_row` and `cursor_col` that track the current output position on screen (starting at row 0, column 0)
5. WHEN put_char is called with a printable character (not '\n'), THE Kernel SHALL write the character to VGA memory at the current cursor position and advance cursor_col by 1
6. WHEN cursor_col reaches 80, THE Kernel SHALL reset cursor_col to 0 and increment cursor_row by 1
7. WHEN a newline character ('\n') is encountered, THE Kernel SHALL reset cursor_col to 0 and increment cursor_row by 1 without writing a visible character
8. WHEN cursor_row reaches 25 (screen bottom), THE Kernel SHALL scroll the screen by copying rows 1-24 to rows 0-23 (using memory copy of 80*2 bytes per row) and clearing row 24 by filling it with space characters (0x20) paired with color attribute 0x07 (light grey on black)
9. WHEN kernel_main() is first called, THE Kernel SHALL clear the entire screen by filling all 2000 character cells (0xB8000 to 0xB8F9F) with space characters (0x20) paired with color attribute 0x00 (black on black), then display the string "Welcome to CustomOS!" at row 0, column 0 in light green color (color code 0x0A)

### Requirement 5: 中断描述符表（IDT）— 教 CPU 如何响应事件

**User Story:** 作为一个操作系统开发者，我想要设置中断描述符表，以便 CPU 知道当事件发生时（硬件中断、程序错误）应该调用哪个处理函数。

**背景说明：** "中断"是 CPU 暂停当前工作去处理紧急事件的机制。比如：键盘按下产生中断、除以零产生异常、定时器到期产生中断。IDT 就是一个有 256 个条目的数组，每个条目告诉 CPU："当第 N 号中断发生时，跳转到这个函数地址去处理"。这和你在 C++ 中注册回调函数的概念类似。

#### Acceptance Criteria

1. THE Kernel SHALL define an IDT as an array of 256 entries, where each entry is an 8-byte structure containing: handler function address (split into low 16 bits and high 16 bits), code segment selector (0x08), zero byte, and type/attributes byte (0x8E for 32-bit interrupt gate)
2. THE Kernel SHALL implement a `idt_set_gate(uint8_t num, uint32_t handler_addr)` function that fills in one IDT entry with the given interrupt number and handler address
3. THE Kernel SHALL store the IDT base address and size (256*8 - 1 = 2047) in a 6-byte IDT descriptor structure, and load it using the LIDT instruction
4. THE Kernel SHALL implement a default handler function `isr_default_handler()` that returns using the IRET instruction (not RET, because interrupt handlers must use IRET to restore the CPU flags and return address pushed by the CPU), and register it for all 256 interrupt vectors as a safe fallback
5. THE Kernel SHALL implement specific exception handlers for: Division Error (vector 0), Invalid Opcode (vector 6), Double Fault (vector 8), General Protection Fault (vector 13), and Page Fault (vector 14)
6. WHEN a critical CPU exception (vectors 0, 6, 8, 13, 14) occurs, THE Kernel SHALL display the exception name (e.g., "EXCEPTION: Division by Zero") on screen using the print_string function, then disable interrupts with CLI and halt the CPU with the HLT instruction to prevent cascading failures
7. WHEN IDT initialization is complete and all entries are configured, THE Kernel SHALL re-enable hardware interrupts using the STI instruction
8. THE Kernel SHALL provide an assembly-language ISR stub for each registered interrupt vector that: (1) pushes a dummy error code of 0 if the CPU does not automatically push one for that vector, (2) saves all general-purpose registers (EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI) onto the stack, (3) calls the corresponding C-language handler function, (4) restores all general-purpose registers from the stack, and (5) executes IRET to return from the interrupt
9. THE Kernel SHALL ensure that exception vectors which the CPU pushes an automatic error code for (vectors 8, 13, 14) use an ISR stub that does not push a dummy error code, while all other registered exception vectors (0, 6) use a stub that pushes a dummy error code of 0, so that all handlers see a uniform stack frame

### Requirement 6: 可编程中断控制器（PIC）配置 — 让硬件中断正常工作

**User Story:** 作为一个操作系统开发者，我想要重新配置 PIC 芯片，以便硬件中断（键盘、定时器等）的中断号不与 CPU 异常冲突。

**背景说明：** 这里有一个历史遗留问题：PIC 默认把硬件中断映射到中断号 0-15，但 CPU 把中断号 0-31 保留给了异常（除零、页错误等）。这意味着键盘中断（IRQ1 = 中断号 1）会和"调试异常"（中断号 1）冲突！解决方案是重新编程 PIC，把硬件中断映射到 32-47 号，避开 CPU 保留的 0-31。

#### Acceptance Criteria

1. THE Kernel SHALL remap the master PIC (管理 IRQ0-IRQ7) to use interrupt vectors 32-39, by sending the offset value 0x20 during initialization
2. THE Kernel SHALL remap the slave PIC (管理 IRQ8-IRQ15) to use interrupt vectors 40-47, by sending the offset value 0x28 during initialization
3. THE Kernel SHALL send the ICW1-ICW4 initialization command sequence to both PICs through their respective I/O_Port addresses (master: 0x20/0x21, slave: 0xA0/0xA1), where ICW1 = 0x11 (initialization mode with ICW4 needed), ICW2 = offset value (0x20 for master, 0x28 for slave), ICW3 = cascade configuration, and ICW4 = 0x01 (8086/88 mode)
4. THE Kernel SHALL configure the master-slave cascade by telling master PIC "slave is connected on IRQ2" (ICW3 = 0x04) and telling slave PIC "you are connected to master's IRQ2" (ICW3 = 0x02)
5. WHEN a hardware interrupt handler finishes processing, THE Kernel SHALL send an End-of-Interrupt (EOI) byte (0x20) to the master PIC command port (0x20)
6. IF the interrupt originated from the slave PIC (vectors 40-47), THEN THE Kernel SHALL send EOI to the slave PIC (port 0xA0) first, then send EOI to the master PIC (port 0x20), because the master needs to know the slave has finished too
7. WHEN PIC initialization is complete, THE Kernel SHALL set the interrupt mask register (IMR) on both PICs to mask all IRQ lines (master port 0x21 = 0xFF, slave port 0xA1 = 0xFF), and then selectively unmask only the IRQ lines needed (e.g., write 0xFD to port 0x21 to unmask IRQ1 for keyboard)

### Requirement 7: 键盘输入 — 让操作系统能"听"

**User Story:** 作为一个操作系统开发者，我想要实现键盘输入功能，以便操作系统能够接收并显示用户的按键。

**背景说明：** 键盘是通过中断工作的。当你按下一个键，键盘控制器会通过 PIC 向 CPU 发送 IRQ1 中断。CPU 暂停当前工作，跳转到我们注册的键盘中断处理函数。在这个函数里，我们从 I/O 端口 0x60 读取一个"扫描码"（scan code），然后查表把它转换成对应的 ASCII 字符。按下键和松开键会产生不同的扫描码（松开时最高位为 1）。

#### Acceptance Criteria

1. THE Kernel SHALL register a keyboard interrupt handler function for IRQ1, which maps to interrupt vector 33 (because we remapped PIC to start at vector 32, and IRQ1 = 32 + 1 = 33)
2. WHEN the keyboard interrupt handler is invoked, THE Kernel SHALL first save all general-purpose registers (EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI) onto the stack using the PUSHAD instruction, and restore them with POPAD before returning via IRET, to prevent corruption of the interrupted code's state
3. WHEN the keyboard interrupt handler is invoked, THE Kernel SHALL read one byte (the scan code) from I/O_Port 0x60 using the `inb` assembly instruction
4. THE Kernel SHALL define a static lookup table (array of 128 chars) that maps scan codes 0x00-0x7F to their corresponding ASCII characters for a standard US QWERTY keyboard layout, with unmapped keys (Ctrl, Alt, Shift, function keys) set to 0
5. WHEN a scan code with bit 7 clear (value < 0x80) is received, THE Kernel SHALL treat it as a key press event and look up the corresponding ASCII character from the mapping table
6. WHEN a scan code with bit 7 set (value >= 0x80) is received, THE Kernel SHALL treat it as a key release event and take no further action (skip to sending EOI)
7. WHEN the lookup table returns a non-zero ASCII character for a key press, THE Kernel SHALL call the put_char function to display that character on screen at the current cursor position using color code 0x07 (light grey on black background)
8. IF the lookup table returns zero for a key press scan code (unmapped key), THEN THE Kernel SHALL take no display action and proceed to sending EOI
9. WHEN a key press produces the backspace ASCII character (scan code 0x0E), THE Kernel SHALL move the cursor back by one column (if cursor_col > 0), write a space character at that position to erase the previous character, and keep the cursor at the erased position
10. WHEN the keyboard interrupt handler completes processing, THE Kernel SHALL send an EOI command (byte 0x20) to the master PIC command port (0x20) to acknowledge the interrupt and allow future keyboard interrupts
