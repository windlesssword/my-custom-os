# Design Document: Memory Management（内存管理）

## Overview

本设计文档描述 CustomOS 阶段三——内存管理子系统的技术架构。该子系统包含五个核心模块：

1. **Physical Memory Manager (PMM)** — 位图分配器，追踪 4096 个 4KB 物理页框

2. **Paging System** — 两级页表结构，实现虚拟地址到物理地址的翻译

3. **Virtual Memory Mapping** — 动态映射/取消映射操作

   <!--Q: 为什么需要取消映射操作？映射不是从一开始就在吗？ -->
   <!-- A: 恒等映射只覆盖前 4MB，其余虚拟地址初始为空。unmap 用于：堆收缩归还物理页框、进程退出清除映射、安全隔离（unmap 后访问触发 Page Fault）、调试验证。映射是动态的，有建立就有拆除。 -->

4. **Page Fault Handler** — 增强的异常处理，提供诊断信息

5. **Kernel Heap (kmalloc/kfree)** — Free-List 堆分配器

设计原则：
- **教育优先**：代码清晰易懂，优先于极致性能
- **渐进式构建**：每个模块可独立测试，按依赖顺序初始化
- **可测试性**：通过 `#ifdef TESTING` 隔离硬件操作，支持主机端单元测试

## Architecture

### 系统架构图

```mermaid
graph TD
    subgraph "kernel_main() 初始化顺序"
        A[pmm_init] --> B[paging_init]
        B --> C[kheap_init]
        C --> D[idt_init / pic_init / keyboard_init]
    end

    subgraph "模块依赖关系"
        PMM[Physical Memory Manager<br/>bitmap allocator]
        PAGING[Paging System<br/>page directory + page tables]
        HEAP[Kernel Heap<br/>free-list allocator]
        PF[Page Fault Handler]

        PMM -->|pmm_alloc_frame| PAGING
        PMM -->|pmm_alloc_frame| HEAP
        PAGING -->|paging_map_page| HEAP
        PAGING -->|identity mapping| PF
    end
```

### 内存布局图

```
Physical Memory Layout (16MB total):
┌─────────────────────────────────────────────────┐ 0x01000000 (16MB)
│                                                 │
│         可用物理页框 (frames 512-4095)            │
│         由 PMM bitmap 管理                       │
│                                                 │
├─────────────────────────────────────────────────┤ 0x00200000 (2MB)
│  Reserved Region (frames 0-511)                 │
│  ├── 0x00000-0x004FF: BIOS IVT + BDA           │
│  ├── 0x07C00-0x07DFF: Bootloader               │
│  ├── 0x01000-0x0FFFF: Kernel code/data         │
│  ├── 0x80000-0x8FFFF: Stack (grows down)       │
│  ├── 0xB8000-0xB8F9F: VGA text buffer          │
│  └── Page Directory + Initial Page Table        │
└─────────────────────────────────────────────────┘ 0x00000000

Virtual Address Layout (after paging enabled):
┌─────────────────────────────────────────────────┐ 0xFFFFFFFF (4GB)
│         Unmapped (future use)                   │
├─────────────────────────────────────────────────┤ 0x00800000 (8MB)
│  Kernel Heap: 4MB (1024 pages)                  │
│  kmalloc/kfree 管理区域                          │
├─────────────────────────────────────────────────┤ 0x00400000 (4MB)
│  Identity Mapped: first 4MB                     │
│  虚拟地址 == 物理地址                             │
│  包含内核代码、VGA、栈、IDT 等                    │
└─────────────────────────────────────────────────┘ 0x00000000
```

<!--Q: 恒等映射在虚拟地址中有 4MB，而实际物理存储只有前 2MB 是内核的占用，这是为什么？-->
<!-- A: 1) 页表粒度：一个 Page Table 覆盖 1024×4KB=4MB，不能只映射半个。2) 动态页表需要被访问：PMM 从 2MB-4MB 区间分配物理页框作为新页表，恒等映射覆盖 4MB 确保内核能直接用物理地址当指针操作这些新页表。 -->

### 初始化时序

```mermaid
sequenceDiagram
    participant KM as kernel_main()
    participant PMM as pmm_init()
    participant PG as paging_init()
    participant HP as kheap_init()

    KM->>PMM: 1. 初始化位图，标记 reserved 区域
    PMM-->>KM: 3584 free frames ready

    KM->>PG: 2. 建立 identity mapping (first 4MB)
    Note over PG: 填充 page_table_0[0..1023]
    Note over PG: 设置 page_directory[0]
    Note over PG: mov CR3, page_directory
    Note over PG: set CR0.PG = 1
    PG-->>KM: Paging active

    KM->>HP: 3. 分配 1024 frames → 映射到 0x400000
    Note over HP: pmm_alloc_frame() × 1024
    Note over HP: paging_map_page() × 1024
    Note over HP: 初始化 free-list header
    HP-->>KM: Heap ready (4MB - 12 bytes free)
```

<!--Q: 步骤三分配 1024 frames 映射到 0x400000 是在干嘛？ -->
<!-- A: 为内核堆准备物理内存。堆虚拟地址从 0x400000 开始(4MB)，大小 4MB=1024 页。虚拟地址只是"门牌号"，每个虚拟页背后必须有真实物理页框存放数据。所以 pmm_alloc_frame()×1024 拿物理页框，paging_map_page()×1024 建立虚拟→物理映射。之后 kmalloc() 就能在这 4MB 空间里分配内存了。 -->

## Components and Interfaces

### Module 1: Physical Memory Manager (`kernel/pmm.h`, `kernel/pmm.c`)

```c
/* kernel/pmm.h */
#ifndef PMM_H
#define PMM_H

#include "types.h"

#define PMM_TOTAL_MEMORY    0x1000000   /* 16MB */
#define PMM_FRAME_SIZE      0x1000      /* 4KB */
#define PMM_TOTAL_FRAMES    4096        /* 16MB / 4KB */
#define PMM_BITMAP_SIZE     512         /* 4096 / 8 */
#define PMM_RESERVED_FRAMES 512         /* First 2MB reserved */

void     pmm_init(void);
uint32_t pmm_alloc_frame(void);
void     pmm_free_frame(uint32_t physical_addr);
uint32_t pmm_get_free_frame_count(void);

#ifdef TESTING
extern uint8_t pmm_bitmap[PMM_BITMAP_SIZE];
#endif

#endif /* PMM_H */
```

**设计决策：**

- 位图使用 `uint8_t` 数组（而非 `uint32_t`），因为 512 字节足够小，且逐字节扫描代码更直观
- `pmm_alloc_frame()` 返回物理地址（`frame_index * 4096`），而非 frame index，方便调用方直接使用
- 返回 0 表示分配失败——物理地址 0x00000000 在 reserved 区域内，永远不会被正常分配

<!-- N: 物理内存的管理：分配，释放 -->

### Module 2: Paging System (`kernel/paging.h`, `kernel/paging.c`)

```c
/* kernel/paging.h */
#ifndef PAGING_H
#define PAGING_H

#include "types.h"

/* Page entry flags */
#define PAGE_PRESENT    0x001
#define PAGE_RW         0x002
#define PAGE_USER       0x004

void     paging_init(void);
int      paging_map_page(uint32_t virtual_addr, uint32_t physical_addr, uint32_t flags);
void     paging_unmap_page(uint32_t virtual_addr);
uint32_t paging_get_physical(uint32_t virtual_addr);

#ifdef TESTING
extern uint32_t page_directory[1024];
extern uint32_t page_table_0[1024];
/* 动态分配的 page table 通过 page_directory 条目访问 */
#endif

#endif /* PAGING_H */
```

<!--Q: 没太明白该模块的这些接口都是干什么的？直白点说说？ -->
<!-- A: paging_init()=开机建好翻译手册并启用; paging_map_page(virt,phys,flags)=加一条映射"虚拟X→物理Y"; paging_unmap_page(virt)=划掉一条映射; paging_get_physical(virt)=查某虚拟地址对应哪个物理地址。kheap_init 用 map_page 给堆分配物理内存，进程退出用 unmap 释放。 -->

**设计决策：**

1. **初始页表使用静态分配（全局对齐数组）**：`page_directory` 和 `page_table_0`（用于 identity mapping 的第一个页表）使用 `__attribute__((aligned(4096)))` 的全局静态数组。原因：
   - 这些结构在 paging 启用前就必须存在
   - 启用 paging 的瞬间，CR3 指向的页目录必须已经包含有效映射
   - 不能用 `pmm_alloc_frame()` 分配初始页表，因为分配的 frame 地址可能不在 identity-mapped 区域内（但实际上 2MB 以上的 frame 在 identity mapping 的 4MB 范围内，所以理论上可以——但为了简单和确定性，初始页表用静态分配）

2. **动态页表使用 `pmm_alloc_frame()`**：当 `paging_map_page()` 需要为新的 4MB 区域创建页表时，通过 PMM 分配物理页框。由于此时 paging 已启用且 first 4MB 是 identity-mapped，分配到的 frame（地址 >= 0x200000）可以直接作为指针访问（因为在 identity-mapped 范围内）。对于堆区域（0x400000 以上），新分配的页表 frame 仍在 first 4MB identity-mapped 范围内（frame 地址 < 0x400000），所以也可以直接访问。

3. **`paging_get_physical()` 返回 0 表示"未映射"**：物理地址 0 位于 reserved 区域，永远不会被映射为有效目标，因此 0 是安全的"无效"标记值。

### Module 3: Page Fault Handler（增强 `kernel/idt.c` + `kernel/isr.asm`）

```c
/* 增强的 Page Fault handler 签名 */
void isr_handler_14(uint32_t error_code);

/* 新增工具函数 */
void print_hex(uint32_t value);
```

**设计决策：ISR stub for vector 14**

创建一个**专用的 ISR stub**（不使用通用的 `ISR_ERRCODE` 宏），因为需要将 error_code 作为参数传递给 C handler：

```nasm
; 专用 Page Fault stub — 替换 ISR_ERRCODE 14
global isr14
isr14:
    ; CPU 已将 error_code 压栈
    pushad                      ; 保存通用寄存器
    mov eax, [esp + 32]        ; 从栈中取出 error_code (pushad 压了 8×4=32 字节)
    push eax                    ; 作为参数传递给 C handler
    call isr_handler_14
    add esp, 4                  ; 清理参数
    popad                       ; 恢复寄存器
    add esp, 4                  ; 弹出 CPU 压入的 error_code
    iret
```

为什么不继续使用 `ISR_ERRCODE` 宏？因为宏生成的 stub 不传递 error_code 参数给 C handler——它只是保存/恢复寄存器然后跳过 error_code。我们需要 handler 能读取 error_code 来解析错误原因。

### Module 4: Kernel Heap (`kernel/kheap.h`, `kernel/kheap.c`)

```c
/* kernel/kheap.h */
#ifndef KHEAP_H
#define KHEAP_H

#include "types.h"

#define KHEAP_START     0x00400000  /* 4MB mark */
#define KHEAP_SIZE      0x00400000  /* 4MB initial */
#define KHEAP_PAGES     1024        /* 4MB / 4KB */

/* Block header: 12 bytes, naturally aligned */
typedef struct block_header {
    uint32_t size;                  /* Usable size (excluding header) */
    uint32_t is_free;              /* 1 = free, 0 = allocated */
    struct block_header* next;      /* Next block in list */
} block_header_t;

#define BLOCK_HEADER_SIZE  12       /* sizeof(block_header_t) */
#define SPLIT_THRESHOLD    28       /* BLOCK_HEADER_SIZE + 16 (minimum useful block) */

void     kheap_init(void);
void*    kmalloc(uint32_t size);
void     kfree(void* ptr);
uint32_t kheap_get_free_total(void);

#ifdef TESTING
extern block_header_t* kheap_free_list;
#endif

#endif /* KHEAP_H */
```

**设计决策：Block Header 结构**

```
struct block_header {
    uint32_t size;              // offset 0, 4 bytes
    uint32_t is_free;           // offset 4, 4 bytes
    struct block_header* next;  // offset 8, 4 bytes
};                              // total: 12 bytes
```

- `is_free` 使用 `uint32_t`（而非 `uint8_t`）：确保自然对齐，无需 `__attribute__((packed))`。三个字段都是 4 字节，编译器不会插入 padding，结构体大小恰好 12 字节。
- 12 字节 header + 4MB-aligned heap base = 所有 `kmalloc()` 返回的指针自动 4-byte aligned。

**设计决策：Backward Merging in kfree**

`kfree()` 需要找到"前一个 block"来尝试向后合并。由于使用单链表（`next` 指针只指向下一个 block），找前驱需要从链表头遍历（O(n)）。

为什么接受 O(n)？
- 教育项目，代码简洁优先
- 内核堆通常 block 数量有限（几十到几百个）
- 避免引入双向链表的额外复杂度

实现方式：从 `kheap_free_list` 头开始遍历，找到 `prev->next == current` 的节点，检查 `prev` 是否 free 且物理相邻（`(char*)prev + BLOCK_HEADER_SIZE + prev->size == (char*)current`）。

### Module 5: Integration (`kernel/kernel.c` 修改)

`kernel_main()` 的新初始化顺序：

```c
void kernel_main(void) {
    clear_screen();
    print_string("Welcome to CustomOS!\n", 0x0A);

    /* Phase 3: Memory Management (must be first) */
    pmm_init();
    paging_init();
    kheap_init();

    /* Diagnostic output */
    print_string("PMM: ", 0x07);
    print_dec(pmm_get_free_frame_count());
    print_string(" free frames\n", 0x07);
    print_string("Heap: ", 0x07);
    print_dec(kheap_get_free_total() / 1024);
    print_string(" KB free\n", 0x07);

    /* Self-test */
    void* test_ptr = kmalloc(64);
    if (test_ptr) {
        *((uint8_t*)test_ptr) = 0xAA;
        if (*((uint8_t*)test_ptr) == 0xAA) {
            kfree(test_ptr);
            print_string("Memory test passed!\n", 0x0A);
        }
    }

    /* Phase 2: Interrupts (after memory is ready) */
    idt_init();
    pic_init();
    keyboard_init();
    __asm__ volatile("sti");

    while (1) { __asm__ volatile("hlt"); }
}
```

### 公共接口汇总

| 模块 | 函数 | 参数 | 返回值 |
|------|------|------|--------|
| PMM | `pmm_init()` | void | void |
| PMM | `pmm_alloc_frame()` | void | uint32_t (物理地址, 0=失败) |
| PMM | `pmm_free_frame(addr)` | uint32_t | void |
| PMM | `pmm_get_free_frame_count()` | void | uint32_t |
| Paging | `paging_init()` | void | void |
| Paging | `paging_map_page(virt, phys, flags)` | uint32_t×3 | int (0=成功, -1=失败) |
| Paging | `paging_unmap_page(virt)` | uint32_t | void |
| Paging | `paging_get_physical(virt)` | uint32_t | uint32_t (物理地址, 0=未映射) |
| Heap | `kheap_init()` | void | void |
| Heap | `kmalloc(size)` | uint32_t | void* (NULL=失败) |
| Heap | `kfree(ptr)` | void* | void |
| Heap | `kheap_get_free_total()` | void | uint32_t |
| Util | `print_hex(value)` | uint32_t | void |

## Data Models

### PMM Bitmap

```
bitmap[512] — 每个 byte 的 8 个 bit 对应 8 个连续的物理页框

byte index:  [0]        [1]        [2]        ...  [511]
bit layout:  76543210   76543210   76543210        76543210
frame:       7..0       15..8      23..16          4095..4088

Frame → Bit 映射:
  byte_index = frame_index / 8
  bit_offset = frame_index % 8

  设置 (allocate):  bitmap[byte_index] |=  (1 << bit_offset)
  清除 (free):      bitmap[byte_index] &= ~(1 << bit_offset)
  测试 (is_used):   bitmap[byte_index] &   (1 << bit_offset)
```

### Page Directory / Page Table Entry 格式

```
31                  12 11    0
┌────────────────────┬────────┐
│  Physical Addr[31:12] │ Flags │
└────────────────────┴────────┘

Flags (lower 12 bits):
  Bit 0: Present (P)     — 条目有效
  Bit 1: Read/Write (RW) — 可写
  Bit 2: User/Super (US) — 用户态可访问
  Bits 3-11: 保留/未使用 (本阶段设为 0)
```

### Virtual Address 分解

```
31        22 21      12 11        0
┌──────────┬──────────┬───────────┐
│ PD Index │ PT Index │  Offset   │
│ (10 bits)│ (10 bits)│ (12 bits) │
└──────────┴──────────┴───────────┘

pd_index = virtual_addr >> 22           (0-1023)
pt_index = (virtual_addr >> 12) & 0x3FF (0-1023)
offset   = virtual_addr & 0xFFF         (0-4095)
```

### Heap Block Header Layout

```
┌─────────────────────────────────────────────────────────────┐
│ block_header_t (12 bytes)                                   │
├──────────┬──────────┬──────────────────────────────────────┤
│ size (4B)│is_free(4B)│ next* (4B)                          │
├──────────┴──────────┴──────────────────────────────────────┤
│                                                             │
│ Usable memory region (size bytes)                           │
│ ← kmalloc() 返回的指针指向这里                               │
│                                                             │
├─────────────────────────────────────────────────────────────┤
│ next block_header_t ...                                     │
└─────────────────────────────────────────────────────────────┘

初始状态 (kheap_init 后):
  header @ 0x00400000: { size = 4MB - 12, is_free = 1, next = NULL }

分配 64 bytes 后 (假设 split):
  header_A @ 0x00400000: { size = 64, is_free = 0, next = &header_B }
  header_B @ 0x0040004C: { size = 4MB - 12 - 64 - 12, is_free = 1, next = NULL }
  (0x4C = 12 + 64 = 76 = 0x4C)
```

### Page Fault Error Code 格式

```
Bit 0 (P):   0 = non-present page, 1 = protection violation
Bit 1 (W/R): 0 = read access,      1 = write access
Bit 2 (U/S): 0 = kernel mode,      1 = user mode

组合解码表:
  error_code & 0x03:
    0b00 → "read non-present page"
    0b01 → "read protection violation"
    0b10 → "write non-present page"
    0b11 → "write protection violation"
```

## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system — essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

### Property 1: PMM Alloc Returns Lowest Free Frame

*For any* bitmap state with at least one free frame, `pmm_alloc_frame()` SHALL return the physical address of the lowest-indexed free frame (smallest `frame_index * 4096` where the corresponding bit is 0), and after the call that bit SHALL be set to 1.

**Validates: Requirements 1.4**

### Property 2: PMM Free Ignores Invalid Addresses

*For any* physical address that is not 4KB-aligned, or is outside the range [0, 16MB-4KB], or corresponds to a reserved frame (index 0-511), or corresponds to an already-free frame, calling `pmm_free_frame()` SHALL leave the bitmap completely unchanged.

**Validates: Requirements 1.7**

### Property 3: PMM Free Frame Count Invariant

*For any* bitmap state, `pmm_get_free_frame_count()` SHALL return a value exactly equal to the number of bits set to 0 in the bitmap array.

**Validates: Requirements 1.8**

### Property 4: PMM Alloc/Free Round-Trip

*For any* bitmap state with at least one free frame, if `pmm_alloc_frame()` returns address A (A ≠ 0), then calling `pmm_free_frame(A)` SHALL restore the bitmap to its original state (the bit for frame A/4096 returns to 0).

**Validates: Requirements 1.4, 1.6**

### Property 5: Identity Mapping Correctness

*For any* frame index i in [0, 1023], after `paging_init()` completes, `page_table_0[i]` SHALL equal `(i * 4096) | PAGE_PRESENT | PAGE_RW`, and `page_directory[0]` SHALL have its Present bit set and point to `page_table_0`.

**Validates: Requirements 2.3, 2.4**

### Property 6: Paging Map/Get Round-Trip

*For any* valid virtual address V (outside the initial identity-mapped region) and any valid physical address P (4KB-aligned, non-zero), after `paging_map_page(V, P, PAGE_PRESENT | PAGE_RW)` succeeds (returns 0), calling `paging_get_physical(V)` SHALL return `(P & 0xFFFFF000) | (V & 0xFFF)`. This holds regardless of whether V and P are pre-aligned (the function masks lower 12 bits internally).

**Validates: Requirements 3.4, 3.5, 3.9**

### Property 7: Paging Map/Unmap Round-Trip

*For any* valid virtual address V that has been successfully mapped via `paging_map_page()`, after calling `paging_unmap_page(V)`, `paging_get_physical(V)` SHALL return 0 (not mapped).

**Validates: Requirements 3.6, 3.9**

### Property 8: Page Fault Diagnostic Output Correctness

*For any* error_code value (uint32_t), the page fault handler SHALL produce a diagnostic string containing the correct reason: if bit 1 is set the string contains "write", otherwise "read"; if bit 0 is set the string contains "protection violation", otherwise "non-present page".

**Validates: Requirements 4.3, 4.4**

### Property 9: print_hex Formatting Correctness

*For any* uint32_t value V, `print_hex(V)` SHALL output exactly 10 characters: "0x" followed by 8 uppercase hexadecimal digits representing V (zero-padded). Each digit at position i (0-indexed from MSB) SHALL equal `"0123456789ABCDEF"[(V >> (28 - i*4)) & 0xF]`.

**Validates: Requirements 4.5**

### Property 10: Heap kmalloc First-Fit with Alignment

*For any* allocation size S > 0, `kmalloc(S)` SHALL return a pointer P where: (a) P is 4-byte aligned (P % 4 == 0), (b) P points to the usable region of the first free block in the list whose size >= round_up_4(S), and (c) that block is marked as allocated (is_free = 0).

**Validates: Requirements 5.4, 5.10**

### Property 11: Heap Alloc/Free Size Conservation

*For any* sequence of N allocations (each with random valid sizes) followed by freeing all N blocks in any order, after all frees complete, `kheap_get_free_total()` SHALL return the same value as it did before any allocations were made (the initial free total), because all blocks are merged back into one.

**Validates: Requirements 5.5, 5.8, 5.11**

### Property 12: Heap Free Total Invariant

*For any* heap state, `kheap_get_free_total()` SHALL return a value exactly equal to the sum of `header->size` for all blocks where `header->is_free == 1` in the free list.

**Validates: Requirements 5.11**

## Error Handling

### PMM 错误处理

| 场景 | 处理方式 |
|------|----------|
| `pmm_alloc_frame()` 无空闲帧 | 返回 0（调用方检查） |
| `pmm_free_frame()` 地址无效 | 静默忽略，不修改 bitmap |
| `pmm_free_frame()` 帧已空闲 | 静默忽略（防止 double-free 破坏 bitmap） |

### Paging 错误处理

| 场景 | 处理方式 |
|------|----------|
| `paging_map_page()` 无法分配页表 | 返回 -1（调用方检查） |
| `paging_unmap_page()` 目标未映射 | 静默返回（幂等操作） |
| `paging_get_physical()` 目标未映射 | 返回 0 |

### Heap 错误处理

| 场景 | 处理方式 |
|------|----------|
| `kmalloc(0)` | 返回 NULL |
| `kmalloc()` 无足够空间 | 返回 NULL |
| `kfree(NULL)` | 静默返回 |
| `kfree()` 无效指针 | 未定义行为（教育项目不做额外校验） |

### Page Fault 错误处理

| 场景 | 处理方式 |
|------|----------|
| 内核态 page fault (bit 2 = 0) | 打印诊断信息 → CLI → HLT（不可恢复） |
| 用户态 page fault (bit 2 = 1) | 打印诊断信息 → CLI → HLT（本阶段无用户进程，同样 halt） |

### 初始化失败处理

`kernel_main()` 中的初始化失败策略：
- `paging_init()` 中 `pmm_alloc_frame()` 返回 0：不应发生（初始有 3584 free frames，只需 1 个用于 identity mapping 的页表——实际上初始页表是静态分配的，所以 paging_init 本身不调用 pmm_alloc_frame）
- `kheap_init()` 中分配 1024 frames 失败：打印 "MEMORY INIT FAILED: Heap" → CLI → HLT
- Self-test 中 `kmalloc(64)` 返回 NULL：打印 "MEMORY INIT FAILED: Heap" → CLI → HLT

## Testing Strategy

### 测试架构

本项目使用 `#ifdef TESTING` 条件编译实现双模式：
- **Production mode**：使用真实硬件寄存器（CR0, CR3, invlpg）
- **Testing mode**：硬件操作变为 no-op，暴露内部数据结构供测试访问

测试在**主机端**（非 QEMU）运行，使用主机 GCC 编译（非 i686-elf-gcc）。

### 双重测试方法

**Unit Tests（单元测试）**：验证具体示例和边界条件
- PMM 初始化后 free count = 3584
- 分配一个 frame 后 free count = 3583
- kmalloc(0) 返回 NULL
- kfree(NULL) 不崩溃
- Page fault handler 对 error_code=0x02 输出 "write non-present page"

**Property Tests（属性测试）**：验证跨所有输入的通用属性
- 使用 [theft](https://github.com/silentbicycle/theft) 库（C 语言 property-based testing 库）
- 每个属性测试最少运行 100 次迭代
- 每个测试用注释标注对应的 design property

### Property-Based Testing 配置

**库选择**：theft（C 语言，轻量级，适合 freestanding 环境测试）

**测试标注格式**：
```c
/* Feature: memory-management, Property 1: PMM Alloc Returns Lowest Free Frame */
```

**迭代次数**：每个 property test 配置 `trials = 200`

### 测试文件结构

```
tests/
├── test_pmm.c          — PMM unit tests + property tests
├── test_paging.c       — Paging unit tests + property tests
├── test_kheap.c        — Heap unit tests + property tests
├── test_page_fault.c   — Page fault handler tests
├── test_print_hex.c    — print_hex property tests
└── Makefile            — 主机端编译和运行测试
```

### 各 Property 的测试策略

| Property | Generator 策略 | 验证方式 |
|----------|---------------|----------|
| P1: Lowest free frame | 随机设置 bitmap 中若干 bit | 验证返回值 = 最低 0-bit 的 frame 地址 |
| P2: Invalid address ignored | 生成各类无效地址 | 验证 bitmap 前后 memcmp 相等 |
| P3: Free count invariant | 随机 bitmap 状态 | 手动计数 0-bit 与函数返回值比较 |
| P4: Alloc/free round-trip | 随机 bitmap + alloc + free | 验证 bitmap 恢复原状 |
| P5: Identity mapping | 遍历 i=0..1023 | 验证每个 PTE 值 |
| P6: Map/get round-trip | 随机 virt/phys 地址对 | map 后 get_physical 返回正确值 |
| P7: Map/unmap round-trip | 随机 virt 地址 | map → unmap → get_physical 返回 0 |
| P8: PF diagnostic | 随机 error_code | 验证输出包含正确 reason 字符串 |
| P9: print_hex | 随机 uint32_t | 验证输出字符串正确 |
| P10: kmalloc first-fit | 随机 size 序列 | 验证指针对齐 + 来自正确 block |
| P11: Alloc/free conservation | 随机 alloc/free 序列 | 全部 free 后 total 恢复初始值 |
| P12: Free total invariant | 随机 alloc/free 后 | 遍历链表求和与函数返回值比较 |

### QEMU 集成测试

除主机端单元测试外，还需在 QEMU 中验证：
1. 启动后屏幕显示 "PMM: 2560 free frames"（3584 - 1024 用于 heap）
2. 屏幕显示 "Memory test passed!"
3. 键盘输入仍然正常工作（identity mapping 保护了所有硬件地址）
4. 访问未映射地址触发 Page Fault 并显示诊断信息（而非三重故障）
