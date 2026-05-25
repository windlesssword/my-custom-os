# Requirements Document

## Introduction

本文档是 CustomOS 项目**阶段三：内存管理**的需求规格说明。阶段一（Bootloader + 保护模式切换）和阶段二（VGA 输出、IDT、PIC、键盘输入）已经完成并验证通过。

### 为什么需要内存管理？

到目前为止，我们的内核直接使用物理地址访问内存——内核代码在 0x1000，VGA 缓冲区在 0xB8000，栈在 0x90000。这种"裸奔"方式有几个严重问题：

1. **没有保护**：任何代码都可以覆盖内核的内存，一个 bug 就能让整个系统崩溃
2. **没有隔离**：将来实现多进程时，进程之间可以互相读写内存
3. **没有动态分配**：内核需要在运行时分配和释放内存（比如创建数据结构），但目前没有 malloc/free
4. **碎片化**：没有虚拟内存，物理内存的碎片无法被整理利用

### 分页机制是什么？

x86 CPU 提供了一个硬件级别的地址翻译机制——**分页（Paging）**。开启分页后，CPU 执行的每一条内存访问指令都会经过一个翻译过程：

```
程序使用的地址（虚拟地址）  →  MMU 翻译  →  实际物理内存地址
```

这个翻译通过两级页表完成：
- **Page Directory（页目录）**：1024 个条目，每个条目指向一个 Page Table
- **Page Table（页表）**：1024 个条目，每个条目指向一个 4KB 物理页框

一个虚拟地址被拆分为三部分：`[目录索引 10位][表索引 10位][页内偏移 12位]`

### 本阶段的目标

| 模块 | 功能 | 为什么需要 |
|------|------|-----------|
| 物理内存管理 | 追踪哪些物理页框空闲/已用 | 分配页表和用户内存的基础 |
| 分页设置 | 建立页目录和页表，开启 CR3 | 启用虚拟地址翻译 |
| 虚拟内存映射 | 内核 identity mapping | 确保开启分页后内核代码仍能正常运行 |
| Page Fault 处理 | 利用已有的 IDT 基础设施 | 访问未映射地址时优雅处理而非三重故障 |
| 内核堆分配器 | kmalloc/kfree | 内核运行时动态内存分配 |

## Glossary

以下是本阶段新增的专业术语：

- **Physical_Frame（物理页框）**: 物理内存被划分为固定大小（4KB = 4096 字节）的块，每一块叫一个"页框"。页框是物理内存分配的最小单位。
- **Virtual_Address（虚拟地址）**: 程序代码中使用的内存地址。开启分页后，CPU 会通过页表把虚拟地址翻译成物理地址。程序永远看不到真实的物理地址。
- **Physical_Address（物理地址）**: 内存芯片上的真实地址。只有 MMU（内存管理单元）和内核才需要关心物理地址。
- **Page_Directory（页目录）**: 分页机制的第一级表。包含 1024 个条目（每个 4 字节，共 4KB），每个条目指向一个 Page_Table。页目录的物理地址存放在 CR3 寄存器中。
- **Page_Table（页表）**: 分页机制的第二级表。包含 1024 个条目（每个 4 字节，共 4KB），每个条目记录一个 4KB 虚拟页对应的物理页框地址和权限标志。
- **PDE（页目录条目）**: Page Directory Entry。格式：`[物理地址高20位][标志位]`。关键标志：Present（是否有效）、Read/Write（是否可写）、User/Supervisor（用户态是否可访问）。
- **PTE（页表条目）**: Page Table Entry。格式与 PDE 类似，但指向的是最终的物理页框而非页表。
- **CR3（控制寄存器3）**: 也叫 PDBR（Page Directory Base Register）。存放当前活动页目录的物理地址。CPU 每次地址翻译都从 CR3 开始查找。切换进程时更换 CR3 就能切换整个地址空间。
- **Identity_Mapping（恒等映射）**: 虚拟地址 = 物理地址的映射方式。比如虚拟地址 0x1000 映射到物理地址 0x1000。内核在开启分页的瞬间必须使用恒等映射，否则下一条指令的地址就会翻译错误导致三重故障。
- **Page_Fault（页错误）**: CPU 异常 #14。当程序访问一个未映射或权限不足的虚拟地址时，CPU 自动触发此异常。CR2 寄存器会保存引起错误的虚拟地址。我们在阶段二已经为 vector 14 注册了处理函数。
- **Bitmap_Allocator（位图分配器）**: 用一个位数组追踪物理页框状态的简单分配器。每一位对应一个 4KB 页框：0 = 空闲，1 = 已占用。简单高效，适合教育目的。
- **Kernel_Heap（内核堆）**: 内核用于动态内存分配的虚拟地址区域。类似于用户程序的 malloc/free，但运行在内核态。我们将实现 kmalloc() 和 kfree() 函数。
- **Free_List（空闲链表）**: 堆分配器的一种实现方式。用链表把所有空闲内存块串起来，分配时遍历链表找到合适大小的块，释放时把块插回链表并尝试合并相邻空闲块。

## Requirements

### Requirement 1: 物理内存管理 — 追踪每一个 4KB 页框

**User Story:** 作为一个操作系统内核，我想要知道哪些物理内存页框是空闲的、哪些已被占用，以便在需要时分配物理内存，在不需要时回收它。

**背景说明：** 物理内存管理是整个内存子系统的基础。在我们能建立页表、映射虚拟地址之前，必须先有一个机制来追踪物理内存的使用状态。最简单的方案是"位图分配器"——用一个 bit 数组，每个 bit 代表一个 4KB 页框（0=空闲，1=已用）。对于 16MB 物理内存，需要 16MB / 4KB = 4096 个 bit = 512 字节的位图。

为了简化实现（这是教育项目），我们假设系统有 16MB 物理内存。这个值可以硬编码，避免复杂的 BIOS 内存检测（E820）。将来可以扩展为动态检测。

#### Acceptance Criteria

1. THE Physical_Memory_Manager SHALL define the total physical memory size as 16MB (0x1000000) and the page frame size as 4KB (0x1000), resulting in 4096 total physical frames
2. THE Physical_Memory_Manager SHALL maintain a Bitmap_Allocator as a static array of bytes, where each bit represents one Physical_Frame (bit value 0 = free, bit value 1 = allocated), requiring exactly 512 bytes (4096 frames / 8 bits per byte) of storage
3. WHEN `pmm_init()` is called, THE Physical_Memory_Manager SHALL mark all frames as free (all bitmap bits set to 0), then mark the first 2MB (frames 0-511) as reserved by setting their corresponding bits to 1, because this region contains the Bootloader (0x7C00-0x7DFF), Kernel code/data (loaded at 0x1000), VGA buffer (0xB8000), stack (top at 0x90000), and other BIOS/hardware-reserved areas
4. WHEN `pmm_alloc_frame()` is called, THE Physical_Memory_Manager SHALL scan the bitmap from the lowest index to find the first bit that is 0 (free frame), set that bit to 1 (mark as allocated), and return the physical address of that frame (frame_index * 4096) as a `uint32_t` value
5. IF `pmm_alloc_frame()` is called and no free frames exist (all bitmap bits are 1), THEN THE Physical_Memory_Manager SHALL return 0x00000000 to indicate allocation failure
6. WHEN `pmm_free_frame(physical_address)` is called with a valid physical address that is 4KB-aligned, within range (0 to 16MB-4KB), and corresponds to a frame outside the reserved region (frame index >= 512), THE Physical_Memory_Manager SHALL calculate the frame index (physical_address / 4096) and set the corresponding bitmap bit to 0 (mark as free)
7. IF `pmm_free_frame()` is called with an address that is not 4KB-aligned, is outside the valid range (0 to 16MB-4KB), corresponds to a reserved frame (frame index 0-511), or corresponds to a frame that is already free (bit already 0), THEN THE Physical_Memory_Manager SHALL take no action and return without modifying the bitmap
8. THE Physical_Memory_Manager SHALL provide a `pmm_get_free_frame_count()` function that iterates through the bitmap and returns the total number of bits set to 0 (free frames) as a `uint32_t` value; after `pmm_init()` completes, this function SHALL return 3584 (4096 total frames minus 512 reserved frames)

### Requirement 2: 分页初始化 — 建立地址翻译的基础设施

**User Story:** 作为一个操作系统内核，我想要建立页目录和页表结构并开启 CPU 的分页机制，以便所有内存访问都经过虚拟地址到物理地址的翻译。

**背景说明：** x86 的分页是两级结构。CR3 寄存器指向 Page Directory（1024 个条目），每个条目指向一个 Page Table（1024 个条目），每个 Page Table 条目指向一个 4KB 物理页框。这样 1024 × 1024 × 4KB = 4GB，正好覆盖整个 32 位地址空间。

开启分页是一个"不可逆"的关键时刻——一旦设置 CR0 的 PG 位，CPU 立刻开始翻译所有地址。如果页表没有正确映射当前正在执行的代码地址，CPU 会立刻三重故障重启。所以我们必须先建立 Identity Mapping（虚拟地址 = 物理地址），确保开启分页后代码仍然能正常执行。

#### Acceptance Criteria

1. THE Paging_System SHALL allocate a Page_Directory as a 4KB-aligned array of 1024 uint32_t entries (total 4KB), with all entries initially set to 0 (not present), stored as a global static variable using `__attribute__((aligned(4096)))` to ensure persistence and alignment
2. THE Paging_System SHALL define page entry flags as bit constants: Present (bit 0 = 0x001), Read/Write (bit 1 = 0x002), User/Supervisor (bit 2 = 0x004), and use the upper 20 bits of each entry to store the 4KB-aligned physical address of the target (page table or page frame)
3. WHEN `paging_init()` is called, THE Paging_System SHALL create Identity_Mapping for the first 4MB of physical memory (frames 0 to 1023) by: (a) allocating one Page_Table as a global static 4KB-aligned array of 1024 uint32_t entries, (b) filling each entry i (0 ≤ i ≤ 1023) with `(i * 4096) | Present | Read_Write`, and (c) setting Page_Directory entry 0 to the physical address of this Page_Table OR'd with Present and Read_Write flags
4. WHEN `paging_init()` is called, THE Paging_System SHALL ensure the VGA text buffer at physical address 0xB8000 is accessible after paging is enabled, which is satisfied by the first 4MB Identity_Mapping (0xB8000 falls within frame 184 of the first Page_Table)
5. WHEN the Identity_Mapping page tables are fully configured, THE Paging_System SHALL load the physical address of the Page_Directory into the CR3 register using inline assembly (`mov cr3, eax`)
6. WHEN CR3 is loaded with the Page_Directory address, THE Paging_System SHALL enable paging by setting bit 31 (PG bit) of the CR0 register to 1 using inline assembly (read CR0, OR with 0x80000000, write back to CR0)
7. THE Paging_System SHALL ensure that the Page_Directory and all Page_Tables are aligned to 4KB boundaries (address bits 0-11 must be zero), using the `__attribute__((aligned(4096)))` compiler directive, because the CPU ignores the lower 12 bits of page directory/table addresses and uses them for flags
8. WHEN `paging_init()` returns, THE Paging_System SHALL have paging fully active such that a subsequent read from VGA_Text_Mode address 0xB8000 succeeds without fault, confirming the Identity_Mapping is operational and the kernel continues executing the next instruction in `kernel_main()`

### Requirement 3: 虚拟内存映射操作 — 动态建立地址翻译

**User Story:** 作为一个操作系统内核，我想要能够动态地建立和解除虚拟地址到物理地址的映射，以便将来为进程分配独立的地址空间。

**背景说明：** 仅有初始的 Identity Mapping 是不够的。内核需要能够在运行时动态地映射新的虚拟地址——比如为内核堆分配新的页，或者将来为用户进程建立地址空间。这需要一组操作函数：映射一个页（建立虚拟→物理的翻译）、取消映射（删除翻译）、查询映射（检查某个虚拟地址是否已映射）。

当映射一个新的虚拟地址时，可能需要先分配一个新的 Page Table（如果对应的 Page Directory 条目还是空的）。这就是物理内存管理器（Requirement 1）派上用场的地方——我们用 `pmm_alloc_frame()` 来分配新的 Page Table 所需的物理页框。

#### Acceptance Criteria

1. WHEN `paging_map_page(virtual_addr, physical_addr, flags)` is called, THE Paging_System SHALL extract the Page_Directory index (bits 22-31 of virtual_addr, computed as virtual_addr >> 22) and Page_Table index (bits 12-21 of virtual_addr, computed as (virtual_addr >> 12) & 0x3FF) to locate the correct page entry
2. IF the Page_Directory entry for the target virtual address has its Present bit clear (no Page_Table exists for this 4MB region), THEN THE Paging_System SHALL call `pmm_alloc_frame()` to allocate a new 4KB physical frame, zero-fill all 1024 entries of the new Page_Table (using a loop or memset equivalent), and set the Page_Directory entry to point to this new Page_Table with Present and Read_Write flags
3. IF `pmm_alloc_frame()` returns 0 during Page_Table allocation in `paging_map_page()`, THEN THE Paging_System SHALL return -1 (failure) without modifying the Page_Directory, indicating that the mapping could not be established due to physical memory exhaustion
4. WHEN the target Page_Table is located (either existing or newly allocated), THE Paging_System SHALL set the Page_Table entry at the calculated index to `(physical_addr & 0xFFFFF000) | flags | Present`, establishing the virtual-to-physical mapping, and return 0 (success)
5. WHEN `paging_map_page()` is called, THE Paging_System SHALL treat both virtual_addr and physical_addr as page-aligned by masking off the lower 12 bits (& 0xFFFFF000) before using them, so that callers do not need to pre-align addresses
6. WHEN `paging_unmap_page(virtual_addr)` is called and the corresponding Page_Directory entry has its Present bit set, THE Paging_System SHALL locate the corresponding Page_Table entry and set it to 0 (clearing the Present bit and all other fields), effectively removing the virtual-to-physical mapping
7. IF `paging_unmap_page(virtual_addr)` is called and the corresponding Page_Directory entry has its Present bit clear (no Page_Table exists), THEN THE Paging_System SHALL take no action and return immediately
8. WHEN a page mapping is removed via `paging_unmap_page()`, THE Paging_System SHALL invalidate the TLB entry for that virtual address by executing the `invlpg` instruction with the virtual address as operand, to ensure the CPU does not use a stale cached translation
9. WHEN `paging_get_physical(virtual_addr)` is called, THE Paging_System SHALL walk the two-level page table structure and return the mapped physical address (PTE upper 20 bits OR'd with the lower 12 bits of virtual_addr as page offset), or return 0 if the page is not present (Present bit is clear in either the PDE or PTE)

### Requirement 4: Page Fault 处理 — 优雅地处理内存访问错误

**User Story:** 作为一个操作系统内核，我想要在程序访问未映射的虚拟地址时得到详细的错误信息，以便调试内存问题而不是直接三重故障重启。

**背景说明：** 在阶段二中，我们已经为 IDT vector 14（Page Fault）注册了一个处理函数，但它只是简单地打印 "EXCEPTION: Page Fault" 然后 halt。现在我们需要升级这个处理函数，让它能够：

1. 从 CR2 寄存器读取引起 Page Fault 的虚拟地址
2. 解析 CPU 自动压栈的 error code（告诉我们错误原因）
3. 打印有用的调试信息

Page Fault 的 error code 格式（由 CPU 自动压入栈）：
- Bit 0 (P): 0 = 页不存在，1 = 权限违规
- Bit 1 (W/R): 0 = 读操作触发，1 = 写操作触发
- Bit 2 (U/S): 0 = 内核态触发，1 = 用户态触发

#### Acceptance Criteria

1. WHEN a Page_Fault exception (vector 14) occurs, THE Kernel SHALL read the CR2 register using inline assembly (`mov eax, cr2`) to obtain the virtual address that caused the fault
2. THE Kernel SHALL update the ISR stub for vector 14 in `isr.asm` to pass the CPU-pushed error code as a parameter to the C handler function `isr_handler_14(uint32_t error_code)`, by pushing the error code value (already on stack) as an argument before calling the handler
3. WHEN a Page_Fault exception occurs, THE Kernel SHALL parse the error code to determine: whether the fault was caused by a non-present page (bit 0 = 0) or a protection violation (bit 0 = 1), whether the faulting access was a read (bit 1 = 0) or write (bit 1 = 1), and whether it occurred in kernel mode (bit 2 = 0) or user mode (bit 2 = 1)
4. WHEN a Page_Fault is handled, THE Kernel SHALL display a diagnostic message on screen in the following order: (a) the string "PAGE FAULT at " in red (color 0x0C), (b) the faulting virtual address from CR2 in hexadecimal format (e.g., "0x00C0FFEE"), (c) a newline, (d) the decoded error reason string (one of: "read non-present page", "write non-present page", "read protection violation", "write protection violation")
5. THE Kernel SHALL implement a `print_hex(uint32_t value)` utility function that converts a 32-bit integer to its 10-character hexadecimal string representation ("0x" prefix followed by exactly 8 uppercase hex digits, zero-padded) and displays it on screen using `put_char`
6. WHEN a Page_Fault occurs in kernel mode (error code bit 2 = 0), THE Kernel SHALL disable interrupts with CLI and halt the CPU with HLT after displaying the diagnostic message, because a kernel page fault indicates an unrecoverable error

### Requirement 5: 内核堆分配器 — kmalloc 和 kfree

**User Story:** 作为一个操作系统内核，我想要能够在运行时动态分配和释放任意大小的内存块，以便创建数据结构、缓冲区和其他需要动态内存的内核对象。

**背景说明：** 到目前为止，内核中所有的数据结构都是静态分配的（全局数组）。但随着内核功能增加，我们需要动态内存分配——比如将来创建进程控制块、分配 I/O 缓冲区等。这就是 `kmalloc()` 和 `kfree()` 的作用，它们是内核版的 malloc/free。

我们的堆分配器使用 Free_List 算法：
- 堆是一段连续的虚拟地址空间（比如从 0x400000 开始，初始大小 4MB）
- 每个内存块前面有一个 header，记录块大小和是否空闲
- 分配时遍历链表找到足够大的空闲块（First-Fit 策略）
- 释放时标记为空闲，并尝试与相邻空闲块合并（减少碎片）

这个实现简单但完整，足以支撑后续阶段的需求。

#### Acceptance Criteria

1. THE Kernel_Heap SHALL define a heap region starting at virtual address 0x00400000 (4MB mark, above the identity-mapped first 4MB) with an initial size of 4MB (1024 pages), and this region SHALL be mapped to physical frames allocated via `pmm_alloc_frame()` during heap initialization
2. THE Kernel_Heap SHALL define a block header structure containing: a `size` field (uint32_t, storing the usable size of the block excluding the header), a `is_free` field (uint8_t, 1 = free, 0 = allocated), and a `next` pointer (pointing to the next block header in the list); the header structure size SHALL be 12 bytes (padded to maintain 4-byte alignment)
3. WHEN `kheap_init()` is called, THE Kernel_Heap SHALL allocate 1024 physical frames via `pmm_alloc_frame()` and map each to consecutive virtual addresses starting at 0x00400000 using `paging_map_page()`, then initialize the entire heap as one large free block with a single header at address 0x00400000 (size = 4MB - 12 bytes, is_free = 1, next = NULL)
4. WHEN `kmalloc(size)` is called with size > 0, THE Kernel_Heap SHALL round size up to the nearest multiple of 4 bytes (for alignment), then traverse the Free_List from the beginning and return a pointer to the memory region immediately after the header of the first free block whose size is greater than or equal to the rounded size (First-Fit strategy), marking that block as allocated (is_free = 0)
5. WHEN `kmalloc(size)` finds a free block that is larger than requested (remaining space after allocation is greater than 12 + 16 = 28 bytes), THE Kernel_Heap SHALL split the block into two: the first part becomes the allocated block with the rounded requested size, and the second part becomes a new free block with a new header (placed at address = current_header + 12 + allocated_size) and the remaining size
6. IF `kmalloc(size)` traverses the entire Free_List without finding a suitable free block, THEN THE Kernel_Heap SHALL return a null pointer (0x00000000) to indicate allocation failure
7. IF `kmalloc(0)` is called, THEN THE Kernel_Heap SHALL return a null pointer (0x00000000) without modifying the Free_List
8. WHEN `kfree(ptr)` is called with a valid pointer previously returned by `kmalloc()`, THE Kernel_Heap SHALL locate the block header (at address ptr - 12), set its is_free field to 1, then attempt forward merging (if the next block is free, combine sizes: current.size += next.size + 12, current.next = next.next) and backward merging (if the previous block in the list is free and physically adjacent, combine similarly)
9. IF `kfree()` is called with a null pointer, THEN THE Kernel_Heap SHALL take no action and return immediately
10. THE Kernel_Heap SHALL ensure that all pointers returned by `kmalloc()` are aligned to 4-byte boundaries; since the header is 12 bytes (divisible by 4) and the heap base 0x00400000 is 4-byte aligned, all returned pointers (header_address + 12) are automatically 4-byte aligned
11. THE Kernel_Heap SHALL provide a `kheap_get_free_total()` function that traverses the Free_List and returns the sum of all free block sizes (excluding headers) as a `uint32_t` value, for diagnostic and debugging purposes

### Requirement 6: 内存管理子系统集成 — 把所有模块串起来

**User Story:** 作为一个操作系统开发者，我想要所有内存管理模块正确初始化并协同工作，以便验证整个内存子系统功能正常。

**背景说明：** 前面的 5 个需求各自定义了一个模块，但它们需要按正确的顺序初始化，并且相互配合。初始化顺序很重要：必须先有物理内存管理器（才能分配页表用的物理页框），然后建立分页（才能使用虚拟地址），最后初始化堆（堆依赖分页来映射虚拟地址到物理页框）。

这个需求确保所有模块在 `kernel_main()` 中被正确集成，并且可以通过简单的测试验证功能。

#### Acceptance Criteria

1. WHEN `kernel_main()` is called, THE Kernel SHALL initialize memory management subsystems in the following strict order after `clear_screen()` and `print_string("Welcome to CustomOS!\n", 0x0A)`: (1) `pmm_init()` — initialize physical memory manager, (2) `paging_init()` — set up page tables and enable paging, (3) `kheap_init()` — initialize kernel heap; IDT, PIC, and keyboard initialization SHALL occur after memory management is fully operational
2. WHEN all memory management subsystems are initialized, THE Kernel SHALL display a diagnostic message in the format: "PMM: NNNN free frames\n" followed by "Heap: NNNN KB free\n" (where NNNN are the actual values from `pmm_get_free_frame_count()` and `kheap_get_free_total() / 1024` respectively), using color 0x07 (light grey)
3. THE Kernel SHALL perform a basic self-test after heap initialization by: (a) calling `kmalloc(64)` to allocate a 64-byte block, (b) verifying the returned pointer is not null, (c) writing the byte value 0xAA to the first byte of the allocated block, (d) reading back the first byte and verifying it equals 0xAA, (e) calling `kfree()` on the block, and (f) displaying "Memory test passed!\n" in green (color 0x0A) if all steps succeed
4. IF any memory management initialization step fails (pmm_alloc_frame returns 0 during paging_init, or kmalloc returns null during self-test), THEN THE Kernel SHALL display "MEMORY INIT FAILED: " followed by the subsystem name ("PMM", "Paging", or "Heap") in red (color 0x0C), then disable interrupts with CLI and halt the CPU with HLT
5. THE Kernel SHALL ensure that existing subsystems (VGA output, IDT, PIC, keyboard) continue to function correctly after paging is enabled, because the Identity_Mapping of the first 4MB preserves access to VGA buffer (0xB8000), IDT array, PIC I/O ports, and all kernel code/data in the low memory region
6. THE Kernel SHALL provide all memory management functions with `#ifdef TESTING` support: (a) CR3 and CR0 register operations become no-ops, (b) `invlpg` instruction becomes a no-op, (c) page table arrays use regular static arrays (same as production but without hardware register manipulation), so that bitmap logic, page table walk logic, and heap allocation logic can be unit-tested on the host machine
