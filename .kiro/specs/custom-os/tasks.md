# Implementation Plan: Custom OS

## Overview

本实现计划将设计文档中的自制操作系统架构转化为可执行的编码任务。系统从 Bootloader（NASM 汇编）到内核（C 语言）逐步构建，最终实现从开机到键盘输入的完整链路。构建系统使用 GNU Make，测试使用 theft（C 属性基测试库）和 QEMU 集成测试。

## Tasks

- [x] 1. 搭建项目结构和基础设施
  - [x] 1.1 创建项目目录结构和基础类型定义
    - 创建 `boot/`、`kernel/` 目录
    - 创建 `kernel/types.h`，定义 `uint8_t`、`uint16_t`、`uint32_t` 类型
    - 创建 `kernel/ports.h`，实现 `inb` 和 `outb` 内联汇编函数
    - 添加 `#ifdef TESTING` 条件编译支持，测试时使用 mock I/O
    - _Requirements: 1.1, 1.2_

  - [x] 1.2 创建 Makefile 构建系统
    - 定义 ASM、CC、LD、QEMU 变量
    - 设置 CFLAGS: `-ffreestanding -m32 -nostdlib -nostdinc -fno-builtin -fno-stack-protector -Wall -Wextra`
    - 设置 LDFLAGS: `--oformat binary -Ttext 0x1000`
    - 实现 `all` 目标：编译汇编和 C 文件，链接生成 `os-image.img`
    - 实现 `run` 目标：`qemu-system-i386 -drive format=raw,file=os-image.img`
    - 实现 `debug` 目标：添加 `-s -S` 标志
    - 实现 `clean` 目标：删除 `.o`、`.bin`、`.img` 文件
    - 添加工具检查：使用 `which` 验证 nasm、i686-elf-gcc、i686-elf-ld、qemu-system-i386 是否存在
    - _Requirements: 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7_

- [x] 2. 实现引导加载程序（Bootloader）
  - [x] 2.1 实现 Real Mode 引导代码
    - 创建 `boot/bootloader.asm`
    - 设置 `[org 0x7C00]` 和 `[bits 16]`
    - 初始化段寄存器 DS、ES 为 0x0000
    - 设置栈：SS=0x0000, SP=0x9000
    - 保存 BIOS 传入的启动驱动器号（DL 寄存器）
    - 使用 INT 0x13 (AH=0x02) 从磁盘读取 15 个扇区到 0x1000
    - 实现磁盘读取错误处理：CF=1 时显示错误信息并 HLT
    - _Requirements: 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 2.7_

  - [x] 2.2 实现保护模式切换和内核跳转
    - 在 `boot/bootloader.asm` 中定义 GDT（null + code + data 三个描述符）
    - 实现 GDT descriptor 结构（6 字节：limit + base）
    - 执行 LGDT 加载 GDT
    - 开启 A20 地址线（端口 0x92 方法）
    - CLI 禁用中断
    - 设置 CR0.PE=1
    - 远跳转 `jmp 0x08:pm_entry` 刷新流水线
    - 在 32 位代码段设置 DS/ES/FS/GS/SS=0x10, ESP=0x90000
    - 跳转到 0x1000 执行内核
    - 填充到 510 字节 + 0xAA55 魔数
    - _Requirements: 2.8, 3.1, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7, 3.8_

- [x] 3. Checkpoint - 验证引导加载程序
  - Ensure all tests pass, ask the user if questions arise.
  - 使用 `make run` 验证 QEMU 能启动（此时内核尚未实现，预期会卡住或崩溃，但 Bootloader 应能正确编译）

- [x] 4. 实现内核入口和 VGA 屏幕输出
  - [x] 4.1 创建内核汇编入口
    - 创建 `kernel/kernel_entry.asm`
    - 声明 `[bits 32]`，`[extern kernel_main]`
    - 定义 `global _start`，调用 `kernel_main`
    - kernel_main 返回后执行 `cli` + `hlt` 防止未定义行为
    - _Requirements: 4.1_

  - [x] 4.2 实现 VGA 文本模式输出函数
    - 创建 `kernel/kernel.c`
    - 定义 VGA_BUFFER 指针（0xB8000）、VGA_WIDTH=80、VGA_HEIGHT=25
    - 定义全局变量 `cursor_row`、`cursor_col`（初始为 0）
    - 实现 `clear_screen()`：用空格(0x20)+颜色(0x00)填充所有 2000 个字符格
    - 实现 `put_char(char c, uint8_t color)`：
      - 处理 '\n'：cursor_col=0, cursor_row++
      - 普通字符：写入 VGA buffer，cursor_col++
      - cursor_col>=80 时换行
      - cursor_row>=25 时触发滚动
    - 实现屏幕滚动：复制 rows 1-24 到 rows 0-23，清空 row 24
    - 实现 `print_string(const char* str, uint8_t color)`：逐字符调用 put_char
    - 实现 `kernel_main()`：清屏，显示 "Welcome to CustomOS!"（颜色 0x0A）
    - 添加 `#ifdef TESTING` 支持 mock VGA buffer
    - _Requirements: 4.1, 4.2, 4.3, 4.4, 4.5, 4.6, 4.7, 4.8, 4.9_

  - [x]* 4.3 编写 put_char 写入正确性属性测试
    - **Property 1: put_char 写入正确性与光标推进**
    - **Validates: Requirements 4.2, 4.5, 4.6**

  - [x]* 4.4 编写光标位置始终有效属性测试
    - **Property 2: 光标位置始终有效**
    - **Validates: Requirements 4.4**

  - [x]* 4.5 编写换行符处理属性测试
    - **Property 3: 换行符处理**
    - **Validates: Requirements 4.7**

  - [x]* 4.6 编写屏幕滚动属性测试
    - **Property 4: 屏幕滚动保持内容**
    - **Validates: Requirements 4.8**

  - [x]* 4.7 编写 print_string 等价性属性测试
    - **Property 5: print_string 等价于逐字符 put_char**
    - **Validates: Requirements 4.3**

- [x] 5. Checkpoint - 验证内核启动和屏幕输出
  - Ensure all tests pass, ask the user if questions arise.
  - 使用 `make run` 验证 QEMU 中显示 "Welcome to CustomOS!"

- [x] 6. 实现中断描述符表（IDT）和 ISR
  - [x] 6.1 实现 IDT 数据结构和初始化
    - 创建 `kernel/idt.h`：定义 `struct idt_entry`（8 字节，packed）和 `struct idt_descriptor`（6 字节，packed）
    - 创建 `kernel/idt.c`：
      - 定义 256 项 IDT 数组
      - 实现 `idt_set_gate(uint8_t num, uint32_t handler_addr)`：填充 offset_low、offset_high、selector=0x08、zero=0、type_attr=0x8E
      - 实现 `idt_init()`：为所有 256 个向量注册默认处理函数
      - 实现 `idt_load()`：使用内联汇编执行 LIDT 指令
    - _Requirements: 5.1, 5.2, 5.3, 5.4_

  - [x] 6.2 实现 ISR 汇编桩和异常处理
    - 创建 `kernel/isr.asm`：
      - 使用 ISR_NOERRCODE 宏为 vector 0、6 生成桩（push 0 作为假错误码）
      - 使用 ISR_ERRCODE 宏为 vector 8、13、14 生成桩（CPU 自动压入错误码）
      - 使用 IRQ_HANDLER 宏为 IRQ1（键盘）生成桩
      - 每个桩：pushad → call C handler → popad → add esp,4 → iret
    - 在 `kernel/idt.c` 中注册异常处理函数：
      - vector 0: 显示 "EXCEPTION: Division by Zero"，cli + hlt
      - vector 6: 显示 "EXCEPTION: Invalid Opcode"，cli + hlt
      - vector 8: 显示 "EXCEPTION: Double Fault"，cli + hlt
      - vector 13: 显示 "EXCEPTION: General Protection Fault"，cli + hlt
      - vector 14: 显示 "EXCEPTION: Page Fault"，cli + hlt
    - _Requirements: 5.4, 5.5, 5.6, 5.7, 5.8, 5.9_

  - [x]* 6.3 编写 IDT 条目编码正确性属性测试
    - **Property 6: IDT 条目编码正确性**
    - **Validates: Requirements 5.1, 5.2**

- [x] 7. 实现 PIC 配置
  - [x] 7.1 实现 PIC 重映射和控制函数
    - 创建 `kernel/pic.h`：定义 PIC 端口常量和函数声明
    - 创建 `kernel/pic.c`：
      - 实现 `pic_init()`：发送 ICW1-ICW4 序列，master 偏移 0x20，slave 偏移 0x28
      - 实现 `pic_send_eoi(uint8_t irq)`：irq>=8 时先发 EOI 到 slave，再发到 master
      - 实现 `pic_set_mask(uint8_t irq)` 和 `pic_clear_mask(uint8_t irq)`
      - 初始化后屏蔽所有 IRQ（master=0xFF, slave=0xFF），然后取消屏蔽 IRQ1（keyboard）
    - _Requirements: 6.1, 6.2, 6.3, 6.4, 6.5, 6.6, 6.7_

  - [x]* 7.2 编写 PIC EOI 发送逻辑属性测试
    - **Property 7: PIC EOI 发送逻辑**
    - **Validates: Requirements 6.5, 6.6**

- [x] 8. 实现键盘输入处理
  - [x] 8.1 实现键盘中断处理和扫描码映射
    - 创建 `kernel/keyboard.h`：声明 `keyboard_init()` 和 `keyboard_handler()`
    - 创建 `kernel/keyboard.c`：
      - 定义 128 项 `scancode_to_ascii` 查找表（US QWERTY 布局）
      - 实现 `keyboard_handler()`：
        - 从端口 0x60 读取扫描码
        - bit 7 为 1 → 松开事件，跳过
        - bit 7 为 0 → 按下事件，查表
        - ASCII != 0 → 调用 put_char 显示（颜色 0x07）
        - 扫描码 0x0E（退格）→ cursor_col > 0 时后退并写空格
        - 发送 EOI
      - 实现 `keyboard_init()`：注册 IRQ1 中断处理到 IDT vector 33
    - _Requirements: 7.1, 7.2, 7.3, 7.4, 7.5, 7.6, 7.7, 7.8, 7.9, 7.10_

  - [x]* 8.2 编写扫描码分类属性测试
    - **Property 8: 扫描码分类（按下 vs 松开）**
    - **Validates: Requirements 7.5, 7.6**

  - [x]* 8.3 编写扫描码到 ASCII 映射一致性属性测试
    - **Property 9: 扫描码到 ASCII 映射一致性**
    - **Validates: Requirements 7.4**

  - [x]* 8.4 编写退格键处理属性测试
    - **Property 10: 退格键处理**
    - **Validates: Requirements 7.9**

- [x] 9. 集成和连接所有组件
  - [x] 9.1 在 kernel_main 中集成所有子系统
    - 更新 `kernel/kernel.c` 的 `kernel_main()` 函数：
      - 调用 `clear_screen()`
      - 调用 `print_string("Welcome to CustomOS!\n", 0x0A)`
      - 调用 `idt_init()` 初始化 IDT
      - 调用 `pic_init()` 重映射 PIC
      - 调用 `keyboard_init()` 注册键盘中断
      - 执行 STI 开启中断
      - 进入主循环：`while(1) { __asm__ volatile("hlt"); }`
    - 更新 Makefile 添加所有新的 .o 文件到链接列表
    - 确保链接顺序正确：kernel_entry.o 在最前面
    - _Requirements: 4.1, 5.7, 6.7, 7.1_

- [x] 10. Final checkpoint - 完整系统验证
  - Ensure all tests pass, ask the user if questions arise.
  - 使用 `make run` 验证完整启动流程和键盘输入功能

## Notes

- Tasks marked with `*` are optional and can be skipped for faster MVP
- Each task references specific requirements for traceability
- Checkpoints ensure incremental validation
- Property tests validate universal correctness properties from the design document
- Unit tests validate specific examples and edge cases
- 属性基测试使用 theft 库，需要在宿主机上运行（使用 mock VGA buffer 和 mock I/O）
- 集成测试使用 QEMU 运行完整系统镜像
- 所有 C 代码需要支持 `#ifdef TESTING` 条件编译以切换 mock 实现

## Task Dependency Graph

```json
{
  "waves": [
    { "id": 0, "tasks": ["1.1"] },
    { "id": 1, "tasks": ["1.2"] },
    { "id": 2, "tasks": ["2.1", "4.1"] },
    { "id": 3, "tasks": ["2.2", "4.2"] },
    { "id": 4, "tasks": ["4.3", "4.4", "4.5", "4.6", "4.7", "6.1"] },
    { "id": 5, "tasks": ["6.2", "6.3", "7.1"] },
    { "id": 6, "tasks": ["7.2", "8.1"] },
    { "id": 7, "tasks": ["8.2", "8.3", "8.4"] },
    { "id": 8, "tasks": ["9.1"] }
  ]
}
```
