# Implementation Plan: Process Management（进程管理）

## Overview

本实现计划将阶段四的进程管理设计分解为增量编码任务。每个任务构建在前一个任务之上，从数据结构定义开始，逐步实现上下文切换、进程创建、调度器、定时器，最后整合到 kernel_main 中。所有任务使用 C（i686-elf-gcc）和 NASM 汇编，测试使用主机 GCC + theft 库。

## Tasks

- [x] 1. Define PCB data structures and process header
  - [x] 1.1 Create kernel/process.h with PCB types and constants
    - Define `cpu_context_t` struct with fields: eax, ebx, ecx, edx, esi, edi, ebp, esp, eip, eflags (all uint32_t)
    - Define `pcb_t` struct with fields: pid, state, context, kernel_stack_base, kernel_stack_size, page_directory
    - Define state constants: PROCESS_UNUSED=0, PROCESS_READY=1, PROCESS_RUNNING=2, PROCESS_BLOCKED=3
    - Define MAX_PROCESSES=16, KERNEL_STACK_SIZE=4096
    - Declare public API: process_init(), create_process(), schedule(), context_switch()
    - Add `#ifdef TESTING` extern declarations for process_table, current_pid, process_count, mock variables
    - _Requirements: 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 7.3_

  - [x] 1.2 Create kernel/process.c with global variables and process_init()
    - Define static `pcb_t process_table[MAX_PROCESSES]` array
    - Define `uint32_t current_pid = 0` and `uint32_t process_count = 0`
    - Implement `process_init()`: zero-fill process_table, register kernel_main as process 0 (state=RUNNING, kernel_stack_base=0, no stack allocation), set current_pid=0, process_count=1
    - Add `#ifdef TESTING` mock context_switch implementation (records calls, sets *old_esp_ptr = 0xDEADBEEF)
    - _Requirements: 1.4, 1.5, 1.6, 6.2, 6.3, 7.2, 7.4_

- [x] 2. Implement process creation
  - [x] 2.1 Implement create_process() in kernel/process.c
    - Search process_table[0..15] for first UNUSED slot; return -1 if none found
    - Call kmalloc(4096) for kernel stack; return -1 on failure without modifying process_table
    - Initialize stack layout: stack_top[-1]=entry_point, stack_top[-2...-5]=0 (EBX, ESI, EDI, EBP)
    - Set PCB fields: pid=slot, state=READY, context.esp=stack_top-5, kernel_stack_base, kernel_stack_size=4096, page_directory=0
    - Increment process_count, return slot index as PID
    - _Requirements: 4.1, 4.2, 4.3, 4.4, 4.5, 4.6, 4.7_

  - [ ]* 2.2 Write property test for create_process slot selection and PCB init
    - **Property 1: create_process selects first UNUSED slot and correctly initializes PCB**
    - Generator: randomly mark process_table slots as non-UNUSED, generate random entry_point values
    - Verify: return value = lowest UNUSED index, PCB fields correctly set (state=READY, pid=slot, stack_base!=0, stack_size=4096)
    - Use theft library with 200 trials
    - **Validates: Requirements 4.1, 4.6, 4.7**

  - [ ]* 2.3 Write property test for create_process stack layout
    - **Property 2: create_process stack layout correctness**
    - Generator: random entry_point values (uint32_t range)
    - Verify: context.esp points to stack_top-5, memory at esp contains [0(EBP), 0(EDI), 0(ESI), 0(EBX), entry_point]
    - Verify: context.esp == kernel_stack_base + 4096 - 20
    - Use theft library with 200 trials
    - **Validates: Requirements 4.5, 4.6**

- [x] 3. Implement Round-Robin scheduler
  - [x] 3.1 Implement schedule() in kernel/process.c
    - Quick exit if process_count <= 1
    - Circular scan from (current_pid+1) % 16, find first READY process
    - Set old process state RUNNING→READY, new process state READY→RUNNING
    - Update current_pid, call context_switch(&old->context.esp, new->context.esp)
    - If no other READY process found, return without action
    - _Requirements: 5.1, 5.2, 5.3, 5.4, 5.5_

  - [ ]* 3.2 Write property test for schedule Round-Robin selection
    - **Property 4: schedule Round-Robin selection correctness**
    - Generator: randomly configure process_table with one RUNNING + multiple READY processes, random current_pid
    - Verify: selected process = first READY from (current_pid+1)%16 circular scan
    - Verify: old process state→READY, new process state→RUNNING, current_pid updated, mock_context_switch_called=true
    - Use theft library with 200 trials
    - **Validates: Requirements 5.1, 5.2**

  - [ ]* 3.3 Write property test for process_count invariant
    - **Property 3: process_count invariant**
    - Generator: random sequence of create_process calls (0-15 times) after process_init
    - Verify: after each call, process_count == count of non-UNUSED entries in process_table
    - Use theft library with 200 trials
    - **Validates: Requirements 1.6, 4.7**

- [x] 4. Checkpoint - Verify process creation and scheduling logic
  - Ensure all tests pass, ask the user if questions arise.

- [x] 5. Implement PIT timer
  - [x] 5.1 Create kernel/timer.h with PIT constants and declarations
    - Define PIT_FREQUENCY=1193182, TIMER_HZ=100, PIT_DIVISOR=(PIT_FREQUENCY/TIMER_HZ)
    - Define PIT_CHANNEL0_DATA=0x40, PIT_COMMAND=0x43, PIT_CMD_BYTE=0x36
    - Declare timer_init(), expose timer_ticks under `#ifdef TESTING`
    - _Requirements: 2.1, 2.2, 2.3_

  - [x] 5.2 Create kernel/timer.c with timer_init() and irq_handler_0()
    - Implement irq_handler_0(): increment timer_ticks, call pic_send_eoi(0), call schedule()
    - Implement timer_init(): program PIT (outb 0x43/0x40) inside `#ifndef TESTING`, call idt_set_gate(32, irq0), set timer_ticks=0, call pic_clear_mask(0) inside `#ifndef TESTING`
    - _Requirements: 2.4, 2.5, 2.6, 2.7, 2.8, 2.9, 6.1, 7.1_

  - [ ]* 5.3 Write property test for timer_ticks monotonic increment
    - **Property 5: timer_ticks monotonic increment**
    - Generator: random N (1-1000)
    - Verify: after calling irq_handler_0() N times, timer_ticks == initial_value + N
    - Use theft library with 200 trials
    - **Validates: Requirements 2.8**

- [x] 6. Implement context switch assembly and IRQ0 stub
  - [x] 6.1 Create kernel/context_switch.asm
    - Implement context_switch(uint32_t* old_esp_ptr, uint32_t new_esp) in NASM
    - Push ebx, esi, edi, ebp; save ESP to *[esp+20]; load new ESP from [esp+24]; pop ebp, edi, esi, ebx; ret
    - Use [bits 32], global context_switch label, cdecl calling convention
    - _Requirements: 3.1, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7_

  - [x] 6.2 Add IRQ0 assembly stub to kernel/isr.asm
    - Add `extern irq_handler_0` declaration
    - Add `global irq0` / `irq0:` label using IRQ_HANDLER macro: `IRQ_HANDLER 0, 32`
    - This follows the same pushad/call/popad/iret pattern as IRQ1 (keyboard)
    - _Requirements: 6.6, 6.7_

- [x] 7. Integrate into kernel_main and update build system
  - [x] 7.1 Update kernel/kernel.c kernel_main() for process management
    - Add `#include "process.h"` and `#include "timer.h"`
    - After memory management init, add: process_init(), create two test processes (infinite loops printing 'A' and 'B' with busy-wait delay), timer_init()
    - Move `sti` after timer_init(), remove old keyboard-only main loop
    - Replace main loop with `while(1) { __asm__ volatile("hlt"); }` (process 0 idle loop)
    - _Requirements: 6.4, 6.5_

  - [x] 7.2 Update Makefile to include new source files
    - Add kernel/process.c to C_SRCS and kernel/process.o to C_OBJS
    - Add kernel/timer.c to C_SRCS and kernel/timer.o to C_OBJS
    - Add kernel/context_switch.asm to ASM_KERNEL_SRCS
    - Add kernel/context_switch.o to KERNEL_OBJS (after C_OBJS, before ISR_OBJ)
    - _Requirements: 6.4_

  - [x] 7.3 Update tests/Makefile to add process and timer test targets
    - Add PROCESS_SRC, TIMER_SRC variables pointing to kernel source files
    - Add test_process target: compile test_process.c with process.c, kheap.c, pmm.c, paging.c, kernel.c
    - Add test_timer target: compile test_timer.c with timer.c, process.c, kheap.c, pmm.c, paging.c, kernel.c, idt.c
    - Add new targets to `all` and `run` rules
    - _Requirements: 7.1, 7.2, 7.3, 7.4, 7.5_

- [x] 8. Final checkpoint - Ensure all tests pass
  - Ensure all tests pass, ask the user if questions arise.

## Notes

- Tasks marked with `*` are optional and can be skipped for faster MVP
- Each task references specific requirements for traceability
- Checkpoints ensure incremental validation
- Property tests validate universal correctness properties from the design document
- Unit tests validate specific examples and edge cases
- The context_switch.asm is only used in production builds; TESTING mode uses the mock in process.c
- All test processes share the kernel address space (same page directory)
- Test files (test_process.c, test_timer.c) should include both unit tests and property tests

## Task Dependency Graph

```json
{
  "waves": [
    { "id": 0, "tasks": ["1.1", "5.1"] },
    { "id": 1, "tasks": ["1.2", "5.2"] },
    { "id": 2, "tasks": ["2.1", "6.1", "6.2"] },
    { "id": 3, "tasks": ["2.2", "2.3", "3.1", "5.3"] },
    { "id": 4, "tasks": ["3.2", "3.3"] },
    { "id": 5, "tasks": ["7.1", "7.2", "7.3"] }
  ]
}
```
