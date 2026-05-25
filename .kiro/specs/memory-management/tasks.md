# Implementation Plan: Memory Management（内存管理）

## Overview

实现 CustomOS 阶段三的内存管理子系统，包含物理内存管理器（PMM）、分页系统、Page Fault 处理器、内核堆分配器（kmalloc/kfree），以及所有模块在 kernel_main() 中的集成。按依赖顺序构建：PMM → Paging → Heap → Page Fault → Integration。

## Tasks

- [x] 1. Implement Physical Memory Manager (PMM)
  - [x] 1.1 Create `kernel/pmm.h` and `kernel/pmm.c` with bitmap allocator
    - Create `kernel/pmm.h` with constants (`PMM_TOTAL_MEMORY`, `PMM_FRAME_SIZE`, `PMM_TOTAL_FRAMES`, `PMM_BITMAP_SIZE`, `PMM_RESERVED_FRAMES`) and function declarations (`pmm_init`, `pmm_alloc_frame`, `pmm_free_frame`, `pmm_get_free_frame_count`)
    - Create `kernel/pmm.c` with static `uint8_t pmm_bitmap[512]` array
    - Implement `pmm_init()`: clear all bits to 0, then set bits 0-511 to 1 (mark first 2MB as reserved)
    - Implement `pmm_alloc_frame()`: scan bitmap byte-by-byte, find first 0-bit, set it to 1, return `frame_index * 4096`; return 0 if no free frame
    - Implement `pmm_free_frame(uint32_t physical_addr)`: validate address (4KB-aligned, in range, not reserved, not already free), then clear the corresponding bit
    - Implement `pmm_get_free_frame_count()`: iterate bitmap, count all 0-bits, return count
    - Add `#ifdef TESTING` to expose `pmm_bitmap` externally
    - _Requirements: 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7, 1.8_

  - [x] 1.2 Write property test: PMM Alloc Returns Lowest Free Frame
    - **Property 1: PMM Alloc Returns Lowest Free Frame**
    - **Validates: Requirements 1.4**
    - Use theft library to generate random bitmap states with at least one free frame
    - Verify `pmm_alloc_frame()` returns the physical address of the lowest-indexed free frame

  - [x] 1.3 Write property test: PMM Free Ignores Invalid Addresses
    - **Property 2: PMM Free Ignores Invalid Addresses**
    - **Validates: Requirements 1.7**
    - Generate invalid addresses (non-aligned, out of range, reserved, already-free)
    - Verify bitmap is unchanged after `pmm_free_frame()` call

  - [x] 1.4 Write property test: PMM Free Frame Count Invariant
    - **Property 3: PMM Free Frame Count Invariant**
    - **Validates: Requirements 1.8**
    - Generate random bitmap states, verify `pmm_get_free_frame_count()` equals manual count of 0-bits

  - [x] 1.5 Write property test: PMM Alloc/Free Round-Trip
    - **Property 4: PMM Alloc/Free Round-Trip**
    - **Validates: Requirements 1.4, 1.6**
    - Alloc a frame, then free it, verify bitmap returns to original state

- [x] 2. Checkpoint - Verify PMM module
  - Ensure all tests pass, ask the user if questions arise.

- [ ] 3. Implement Paging System
  - [x] 3.1 Create `kernel/paging.h` and `kernel/paging.c` with identity mapping
    - Create `kernel/paging.h` with flag constants (`PAGE_PRESENT`, `PAGE_RW`, `PAGE_USER`) and function declarations (`paging_init`, `paging_map_page`, `paging_unmap_page`, `paging_get_physical`)
    - Create `kernel/paging.c` with static aligned arrays: `uint32_t page_directory[1024] __attribute__((aligned(4096)))` and `uint32_t page_table_0[1024] __attribute__((aligned(4096)))`
    - Implement `paging_init()`: fill `page_table_0[i] = (i * 4096) | PAGE_PRESENT | PAGE_RW` for i=0..1023, set `page_directory[0]` to point to `page_table_0` with Present+RW flags, load CR3, set CR0.PG bit
    - Wrap CR3/CR0 operations in `#ifndef TESTING` guards
    - Add `#ifdef TESTING` to expose `page_directory` and `page_table_0` externally
    - _Requirements: 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 2.7, 2.8_

  - [x] 3.2 Implement dynamic page mapping functions in `kernel/paging.c`
    - Implement `paging_map_page(uint32_t virtual_addr, uint32_t physical_addr, uint32_t flags)`: extract PD/PT indices, allocate new page table via `pmm_alloc_frame()` if PDE not present (zero-fill 1024 entries), set PTE, return 0 on success or -1 on failure
    - Implement `paging_unmap_page(uint32_t virtual_addr)`: clear PTE to 0, execute `invlpg` (guarded by `#ifndef TESTING`)
    - Implement `paging_get_physical(uint32_t virtual_addr)`: walk page directory → page table, return physical address or 0 if not mapped
    - Mask lower 12 bits of addresses in `paging_map_page()` for alignment tolerance
    - _Requirements: 3.1, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7, 3.8, 3.9_

  - [x] 3.3 Write property test: Identity Mapping Correctness
    - **Property 5: Identity Mapping Correctness**
    - **Validates: Requirements 2.3, 2.4**
    - After `paging_init()`, verify `page_table_0[i] == (i * 4096) | PAGE_PRESENT | PAGE_RW` for all i in [0, 1023]

  - [x] 3.4 Write property test: Paging Map/Get Round-Trip
    - **Property 6: Paging Map/Get Round-Trip**
    - **Validates: Requirements 3.4, 3.5, 3.9**
    - Generate random virtual/physical address pairs (outside identity-mapped region), map then get_physical, verify correctness

  - [x] 3.5 Write property test: Paging Map/Unmap Round-Trip
    - **Property 7: Paging Map/Unmap Round-Trip**
    - **Validates: Requirements 3.6, 3.9**
    - Map a random virtual address, unmap it, verify `paging_get_physical()` returns 0

- [x] 4. Checkpoint - Verify Paging module
  - Ensure all tests pass, ask the user if questions arise.

- [ ] 5. Implement Page Fault Handler
  - [x] 5.1 Update `kernel/isr.asm` with dedicated Page Fault ISR stub
    - Replace the `ISR_ERRCODE 14` macro invocation with a dedicated `isr14` stub that passes the CPU-pushed error_code as a C function argument to `isr_handler_14(uint32_t error_code)`
    - The stub must: pushad, extract error_code from `[esp + 32]`, push as argument, call `isr_handler_14`, add esp 4, popad, add esp 4, iret
    - _Requirements: 4.2_

  - [x] 5.2 Implement enhanced `isr_handler_14` and `print_hex` in `kernel/idt.c`
    - Modify `isr_handler_14(uint32_t error_code)` to: read CR2 via inline asm (guarded by `#ifndef TESTING`), call `print_hex()` to display faulting address, decode error_code bits 0-1 to select reason string, print diagnostic message in red (0x0C), then CLI+HLT
    - Implement `print_hex(uint32_t value)`: output "0x" prefix followed by 8 uppercase hex digits using `put_char`, zero-padded
    - Declare `print_hex` in `kernel/idt.h` for external use
    - _Requirements: 4.1, 4.3, 4.4, 4.5, 4.6_

  - [x] 5.3 Write property test: Page Fault Diagnostic Output Correctness
    - **Property 8: Page Fault Diagnostic Output Correctness**
    - **Validates: Requirements 4.3, 4.4**
    - Generate random error_code values, verify decoded reason string matches expected based on bits 0-1

  - [x] 5.4 Write property test: print_hex Formatting Correctness
    - **Property 9: print_hex Formatting Correctness**
    - **Validates: Requirements 4.5**
    - Generate random uint32_t values, capture output, verify exactly 10 chars with correct hex representation

- [ ] 6. Implement Kernel Heap Allocator
  - [x] 6.1 Create `kernel/kheap.h` and `kernel/kheap.c` with free-list allocator
    - Create `kernel/kheap.h` with constants (`KHEAP_START`, `KHEAP_SIZE`, `KHEAP_PAGES`, `BLOCK_HEADER_SIZE`, `SPLIT_THRESHOLD`), `block_header_t` typedef, and function declarations (`kheap_init`, `kmalloc`, `kfree`, `kheap_get_free_total`)
    - Create `kernel/kheap.c` with static `block_header_t* kheap_free_list`
    - Implement `kheap_init()`: allocate 1024 physical frames via `pmm_alloc_frame()`, map each to virtual addresses 0x400000..0x7FFFFF via `paging_map_page()`, initialize single free block header at 0x400000 (size = 4MB - 12, is_free = 1, next = NULL)
    - Add `#ifdef TESTING` to expose `kheap_free_list` and use a static buffer instead of real paging for test isolation
    - _Requirements: 5.1, 5.2, 5.3_

  - [x] 6.2 Implement `kmalloc()` with first-fit and block splitting
    - Round size up to nearest multiple of 4
    - Return NULL for size == 0
    - Traverse free list, find first block with `is_free == 1` and `size >= rounded_size`
    - If block is large enough to split (remaining > SPLIT_THRESHOLD), create new free block after allocated region
    - Mark found block as allocated (is_free = 0), return pointer to memory after header (header_addr + 12)
    - Return NULL if no suitable block found
    - _Requirements: 5.4, 5.5, 5.6, 5.7, 5.10_

  - [x] 6.3 Implement `kfree()` with forward and backward merging
    - Return immediately if ptr is NULL
    - Locate block header at (ptr - 12), set is_free = 1
    - Forward merge: if next block exists and is free, absorb it (current.size += next.size + 12, current.next = next.next)
    - Backward merge: traverse from list head to find previous block, if it is free and physically adjacent, merge (prev.size += current.size + 12, prev.next = current.next)
    - Implement `kheap_get_free_total()`: traverse list, sum `size` of all blocks where `is_free == 1`
    - _Requirements: 5.8, 5.9, 5.11_

  - [x] 6.4 Write property test: Heap kmalloc First-Fit with Alignment
    - **Property 10: Heap kmalloc First-Fit with Alignment**
    - **Validates: Requirements 5.4, 5.10**
    - Generate random sizes, verify returned pointer is 4-byte aligned and comes from first suitable free block

  - [x] 6.5 Write property test: Heap Alloc/Free Size Conservation
    - **Property 11: Heap Alloc/Free Size Conservation**
    - **Validates: Requirements 5.5, 5.8, 5.11**
    - Allocate N random-sized blocks, free all in random order, verify `kheap_get_free_total()` returns initial value

  - [x] 6.6 Write property test: Heap Free Total Invariant
    - **Property 12: Heap Free Total Invariant**
    - **Validates: Requirements 5.11**
    - After random alloc/free operations, verify `kheap_get_free_total()` equals manual traversal sum

- [x] 7. Checkpoint - Verify Heap module
  - Ensure all tests pass, ask the user if questions arise.

- [ ] 8. Integration and Wiring
  - [x] 8.1 Update `Makefile` to include new source files
    - Add `kernel/pmm.c`, `kernel/paging.c`, `kernel/kheap.c` to `C_SRCS`
    - Add corresponding `.o` files to `C_OBJS`
    - Ensure link order places new objects after existing ones (before `isr.o`)
    - _Requirements: 6.1_

  - [x] 8.2 Implement `print_dec()` utility and update `kernel/kernel.c` with new init order
    - Add `#include "pmm.h"`, `#include "paging.h"`, `#include "kheap.h"` to kernel.c
    - Implement `print_dec(uint32_t value)` helper to print decimal numbers using `put_char`
    - Reorder `kernel_main()` initialization: clear_screen → welcome message → `pmm_init()` → `paging_init()` → `kheap_init()` → diagnostic output → self-test → `idt_init()` → `pic_init()` → `keyboard_init()` → sti
    - Implement diagnostic output: "PMM: NNNN free frames\n" and "Heap: NNNN KB free\n" in color 0x07
    - Implement self-test: kmalloc(64), write 0xAA, read back, kfree, print "Memory test passed!\n" in green
    - Implement failure handling: print "MEMORY INIT FAILED: [subsystem]" in red, CLI, HLT
    - _Requirements: 6.1, 6.2, 6.3, 6.4, 6.5, 6.6_

  - [x] 8.3 Write unit tests for integration self-test logic
    - Test that init order is correct (PMM → Paging → Heap → IDT/PIC/Keyboard)
    - Test diagnostic output format
    - Test self-test allocation/verification/free sequence
    - _Requirements: 6.2, 6.3_

- [x] 9. Final Checkpoint - Full system verification
  - Ensure all tests pass, ask the user if questions arise.
  - Build with `make clean && make` and verify no compilation errors
  - Run in QEMU (`make run`) and verify: "PMM: 2560 free frames", "Heap: ... KB free", "Memory test passed!" displayed, keyboard still works

## Notes

- Tasks marked with `*` are optional and can be skipped for faster MVP
- Each task references specific requirements for traceability
- Checkpoints ensure incremental validation
- Property tests validate universal correctness properties from the design document (12 properties total)
- Unit tests validate specific examples and edge cases
- The `#ifdef TESTING` pattern allows all logic to be tested on the host machine without QEMU
- PMM free frame count after heap init will be 3584 - 1024 = 2560 (heap consumes 1024 frames)
- The theft library is used for property-based testing in C

## Task Dependency Graph

```json
{
  "waves": [
    { "id": 0, "tasks": ["1.1"] },
    { "id": 1, "tasks": ["1.2", "1.3", "1.4", "1.5"] },
    { "id": 2, "tasks": ["3.1"] },
    { "id": 3, "tasks": ["3.2", "3.3"] },
    { "id": 4, "tasks": ["3.4", "3.5", "5.1"] },
    { "id": 5, "tasks": ["5.2", "6.1"] },
    { "id": 6, "tasks": ["5.3", "5.4", "6.2"] },
    { "id": 7, "tasks": ["6.3"] },
    { "id": 8, "tasks": ["6.4", "6.5", "6.6"] },
    { "id": 9, "tasks": ["8.1"] },
    { "id": 10, "tasks": ["8.2"] },
    { "id": 11, "tasks": ["8.3"] }
  ]
}
```
