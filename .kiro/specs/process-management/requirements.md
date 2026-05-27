# Requirements Document

## Introduction

本文档是 CustomOS 项目**阶段四：进程管理**的需求规格说明。阶段一（Bootloader + 保护模式切换）、阶段二（VGA 输出、IDT、PIC、键盘输入）和阶段三（物理内存管理、分页、内核堆）已经完成并验证通过。

### 为什么需要进程管理？

到目前为止，我们的内核只能做一件事——等待键盘中断然后显示字符。它是一个"单任务"系统：CPU 在 `hlt` 指令上空转，直到中断唤醒它。但真正的操作系统需要同时运行多个任务——比如一边处理键盘输入，一边执行后台计算。

**多任务（Multitasking）** 的核心思想是：让多个程序"轮流"使用 CPU。每个程序运行一小段时间（比如 10ms），然后被暂停，切换到下一个程序。由于切换速度很快，用户感觉所有程序在"同时"运行。

### 实现多任务需要什么？

| 组件 | 作用 | 类比 |
|------|------|------|
| PCB（进程控制块） | 记录每个进程的状态（寄存器值、栈指针等） | 书签——记住你读到哪一页 |
| 定时器中断（PIT） | 定期打断当前进程，触发调度 | 闹钟——每 10ms 响一次 |
| 上下文切换 | 保存当前进程状态，恢复下一个进程状态 | 换人——把当前选手的状态冻结，解冻下一个选手 |
| 调度器 | 决定下一个运行哪个进程 | 裁判——决定轮到谁上场 |

### 本阶段的简化策略

为了降低复杂度（这是教育项目），本阶段做以下简化：

1. **只有内核线程**：所有进程共享内核地址空间（同一个 Page Directory），不涉及用户态/内核态切换（那是阶段六的内容）
2. **Round-Robin 调度**：最简单的调度算法——按顺序轮流，每个进程获得相同的时间片
3. **固定数量进程**：最多支持 16 个进程，用静态数组管理
4. **不支持进程销毁**：进程一旦创建就一直存在（简化生命周期管理）

### 与已有模块的关系

- **IDT（阶段二）**：定时器中断通过 IDT vector 32 触发调度
- **PIC（阶段二）**：需要解除 IRQ0（定时器）的屏蔽，目前 IRQ0 是被 mask 的
- **PMM + Paging（阶段三）**：为每个进程分配独立的内核栈页
- **kmalloc（阶段三）**：用于分配 PCB 结构体

## Glossary

以下是本阶段新增的专业术语：

- **Process（进程）**: 一个正在执行的程序实例。在本阶段中，所有进程都是内核线程（共享内核地址空间），每个进程有独立的栈和寄存器状态。

  <!--Q: 展开说说内核线程？（共享内核地址空间）如何理解，没啥概念 -->
  <!-- A: 内核线程 = 所有线程共享同一个页目录（同一个 CR3），看到的虚拟地址映射完全一样。线程 A 可以直接读写线程 B 的栈——没有隔离。好处是切换只需换 ESP 不需换 CR3（快），坏处是没有内存保护。类比：同一间办公室的多个工位，共享所有文件柜。阶段六会给每个用户进程独立页目录实现真正隔离。 -->
- **PCB（进程控制块）**: Process Control Block。一个数据结构，保存进程的所有状态信息：PID、运行状态、寄存器快照、栈指针、页目录地址等。类似于游戏的"存档"——记录了恢复执行所需的一切。
- **PID（进程标识符）**: Process Identifier。每个进程的唯一编号（0, 1, 2, ...），用于区分不同进程。
- **Context_Switch（上下文切换）**: 保存当前进程的 CPU 状态（所有寄存器），然后恢复另一个进程的 CPU 状态，使 CPU 继续执行那个进程。这是多任务的核心操作。
- **PIT（可编程间隔定时器）**: Programmable Interval Timer，即 Intel 8253/8254 芯片。通过编程设置它的计数频率，它会周期性地向 PIC 发送 IRQ0 中断。我们用它来实现"时间片"——每隔固定时间强制切换进程。
- **Time_Slice（时间片）**: 每个进程在被抢占前允许连续运行的时间长度。在 Round-Robin 调度中，所有进程的时间片相同。
- **Scheduler（调度器）**: 决定下一个运行哪个进程的算法模块。本阶段使用最简单的 Round-Robin（轮转）算法。
- **Round_Robin（轮转调度）**: 最简单的调度算法：维护一个就绪队列，按顺序依次运行每个进程，运行完一个时间片后切换到下一个。公平但不考虑优先级。
- **Process_State（进程状态）**: 进程当前的运行状态。本阶段定义三种：READY（就绪，等待被调度）、RUNNING（正在 CPU 上执行）、BLOCKED（阻塞，等待某个事件，本阶段暂不使用但预留）。
- **Kernel_Stack（内核栈）**: 每个进程独立的栈空间。由于本阶段所有进程都在内核态运行，每个进程需要自己的栈来保存函数调用链和局部变量。大小为 4KB（一个页框）。
- **ESP（栈指针寄存器）**: Extended Stack Pointer。指向当前栈顶。上下文切换的核心就是保存/恢复 ESP——因为栈上保存了所有其他寄存器的值。
- **EIP（指令指针寄存器）**: Extended Instruction Pointer。指向 CPU 下一条要执行的指令地址。切换进程时需要恢复 EIP 才能从上次暂停的地方继续执行。
- **IRQ0（定时器中断）**: PIT 芯片产生的硬件中断，经过 PIC 重映射后对应 IDT vector 32。目前在 `pic_init()` 中被 mask（屏蔽），本阶段需要解除屏蔽。

## Requirements

### Requirement 1: 进程控制块（PCB）— 进程的"身份证"

**User Story:** 作为一个操作系统内核，我想要一个数据结构来完整记录每个进程的状态信息，以便在上下文切换时能够保存和恢复进程的执行现场。

**背景说明：** 每个进程需要一个"存档"来记录它被暂停时的完整状态。当调度器决定恢复这个进程时，就从存档中读取所有信息，恢复 CPU 寄存器，让进程从上次暂停的地方继续执行。这个存档就是 PCB。

PCB 需要保存的关键信息：
- **PID**：进程的唯一标识

- **状态**：READY / RUNNING / BLOCKED

- **寄存器快照**：EAX, EBX, ECX, EDX, ESI, EDI, EBP, ESP, EIP, EFLAGS

- **栈信息**：内核栈的基地址和大小

- **页目录**：CR3 的值（本阶段所有进程共享同一个页目录，但预留此字段为阶段六做准备）

  <!--Q: 为什么内核进程共享一个页目录？为什么要这样做呢？不能有各自的页目录吗？区分内核和用户态进程的关键是啥？展开说说 -->
  <!-- A: 可以有各自的页目录，但内核线程之间互相信任不需要隔离，单独页目录只增加复杂度无收益。区分内核/用户态的关键：1) CPU 特权级 Ring 0 vs Ring 3，2) 页表 User/Supervisor 位控制访问权限，3) 用户进程有独立页目录（用户区域不同，内核区域相同），4) 切换时需要换 CR3。阶段六会实现这些。 -->

我们使用静态数组管理 PCB（最多 16 个进程），避免复杂的动态链表操作。

#### Acceptance Criteria

1. THE Process_Manager SHALL define a `cpu_context_t` structure containing the following fields in order: uint32_t eax, ebx, ecx, edx, esi, edi, ebp, esp, eip, eflags; this structure stores the complete CPU register state needed to resume a process
2. THE Process_Manager SHALL define a `pcb_t` structure containing: uint32_t pid (process identifier), uint32_t state (process state: 0=UNUSED, 1=READY, 2=RUNNING, 3=BLOCKED), cpu_context_t context (saved register state), uint32_t kernel_stack_base (base address of the process's 4KB kernel stack), uint32_t kernel_stack_size (size of kernel stack, fixed at 4096), uint32_t page_directory (physical address of page directory, reserved for future use)
3. THE Process_Manager SHALL define process state constants as: PROCESS_UNUSED = 0, PROCESS_READY = 1, PROCESS_RUNNING = 2, PROCESS_BLOCKED = 3
4. THE Process_Manager SHALL maintain a static array of 16 pcb_t structures (`pcb_t process_table[16]`) as the process table, with all entries initially zero-filled (all fields including state set to 0, which equals PROCESS_UNUSED)
5. THE Process_Manager SHALL maintain a `current_pid` global variable (uint32_t) that stores the PID of the currently running process, initialized to 0
6. THE Process_Manager SHALL maintain a `process_count` global variable (uint32_t) that tracks the number of active processes (state not UNUSED), initialized to 0

### Requirement 2: 可编程间隔定时器（PIT）— 多任务的"心跳"

**User Story:** 作为一个操作系统内核，我想要配置硬件定时器以固定频率产生中断，以便实现抢占式多任务调度——即使进程不主动让出 CPU，定时器也会强制切换。

**背景说明：** Intel 8253/8254 PIT 芯片有一个内部时钟频率为 1,193,182 Hz。我们可以通过编程设置一个"分频值"（divisor），让它每隔 `divisor` 个时钟周期产生一次 IRQ0 中断。

计算公式：`中断频率 = 1193182 / divisor`

例如，要实现 100Hz（每秒 100 次中断，即每 10ms 一次）：
- divisor = 1193182 / 100 = 11932（约数）

PIT 的编程通过 I/O 端口完成：
- 端口 0x43：命令寄存器（设置工作模式）
- 端口 0x40：Channel 0 数据端口（设置分频值）

我们使用 Channel 0 + Mode 3（方波发生器）+ 16位计数器。命令字节 = 0x36。

目前 `pic_init()` 中 IRQ0 是被 mask 的（`outb(PIC1_DATA, 0xFF)` 屏蔽了所有 IRQ，然后只解除了 IRQ1 键盘）。我们需要额外解除 IRQ0 的屏蔽。

#### Acceptance Criteria

1. THE Timer SHALL define the PIT base frequency as a constant: PIT_FREQUENCY = 1193182 (Hz)
2. THE Timer SHALL define the target interrupt frequency as a constant: TIMER_HZ = 100 (producing one interrupt every 10 milliseconds)
3. THE Timer SHALL define the PIT I/O port addresses as constants: PIT_CHANNEL0_DATA = 0x40, PIT_COMMAND = 0x43
4. WHEN `timer_init()` is called, THE Timer SHALL program the PIT Channel 0 in Mode 3 (square wave generator) with a 16-bit counter by writing command byte 0x36 to I/O port 0x43
5. WHEN `timer_init()` is called, THE Timer SHALL calculate the divisor value as PIT_FREQUENCY / TIMER_HZ (= 11932) and write it to PIT Channel 0 data port (0x40) as two consecutive bytes: low byte first (divisor & 0xFF), then high byte (divisor >> 8)
6. WHEN `timer_init()` is called, THE Timer SHALL unmask IRQ0 on the master PIC by calling `pic_clear_mask(0)`, enabling the timer interrupt to reach the CPU
7. THE Timer SHALL register an interrupt handler for IRQ0 (IDT vector 32) by calling `idt_set_gate(32, handler_addr)` during `timer_init()`, so that the CPU invokes this handler each time the PIT fires
8. THE Timer SHALL maintain a `timer_ticks` global variable (uint32_t) that is incremented by 1 each time the timer interrupt handler is invoked, providing a monotonically increasing system tick counter
9. WHEN the timer interrupt handler is invoked, THE Timer SHALL send an EOI to the PIC by calling `pic_send_eoi(0)` before calling `schedule()`, to acknowledge the interrupt and ensure subsequent timer interrupts are not blocked during a potential context switch

### Requirement 3: 上下文切换 — 多任务的核心魔法

**User Story:** 作为一个操作系统内核，我想要能够保存当前进程的 CPU 状态并恢复另一个进程的 CPU 状态，以便实现进程之间的无缝切换。

**背景说明：** 上下文切换是多任务系统中最关键、也最微妙的操作。它必须用汇编语言实现，因为需要直接操作 CPU 寄存器——C 语言无法做到这一点（编译器会使用寄存器来执行 C 代码本身）。

上下文切换的基本流程：
1. 保存当前进程的所有寄存器到它的 PCB（通过栈）
2. 切换栈指针（ESP）到新进程的栈
3. 从新进程的栈恢复所有寄存器
4. 执行 `ret` 或 `iret`，CPU 从新进程上次暂停的地方继续执行

关键洞察：我们不需要显式保存/恢复 EIP。因为 `call` 指令会把返回地址（EIP）压入栈，`ret` 指令会从栈弹出返回地址到 EIP。所以只要正确切换了 ESP，`ret` 就会自动跳转到正确的位置。

实现策略：使用一个 `context_switch(old_esp_ptr, new_esp)` 汇编函数：
- 在当前栈上 push 所有 callee-saved 寄存器（EBX, ESI, EDI, EBP）
- 把当前 ESP 保存到 `*old_esp_ptr`
- 把 ESP 设置为 `new_esp`
- 从新栈 pop 所有 callee-saved 寄存器
- `ret`（从新栈弹出返回地址，跳转到新进程）

注意：caller-saved 寄存器（EAX, ECX, EDX）不需要在 context_switch 中保存，因为 C 调用约定规定调用者负责保存它们。

#### Acceptance Criteria

1. THE Process_Manager SHALL implement a `context_switch(uint32_t* old_esp_ptr, uint32_t new_esp)` function in assembly (NASM) that performs the actual CPU state switch between two processes
2. WHEN `context_switch()` is called, THE Process_Manager SHALL save the callee-saved registers (EBX, ESI, EDI, EBP) onto the current stack by executing PUSH instructions in the order: push ebx, push esi, push edi, push ebp
3. WHEN callee-saved registers are saved, THE Process_Manager SHALL retrieve the first argument (old_esp_ptr) from the stack at [esp+20] (original [esp+4] plus 16 bytes from 4 pushes) and store the current ESP value into that memory location using `mov [reg], esp`
4. WHEN the old ESP is saved, THE Process_Manager SHALL retrieve the second argument (new_esp) from the stack at [esp+24] (original [esp+8] plus 16 bytes from 4 pushes) and load it into ESP using `mov esp, reg`, effectively switching to the new process's stack
5. WHEN the new stack is active, THE Process_Manager SHALL restore the callee-saved registers from the new stack by executing POP instructions in reverse order: pop ebp, pop edi, pop esi, pop ebx
6. WHEN all registers are restored from the new stack, THE Process_Manager SHALL execute `ret` which pops the return address from the new stack into EIP, causing execution to continue at the point where the new process was previously suspended
7. THE Process_Manager SHALL ensure that `context_switch()` follows the cdecl calling convention: arguments passed on stack (first arg at [esp+4], second arg at [esp+8] upon entry), caller-saved registers (EAX, ECX, EDX) may be clobbered, callee-saved registers (EBX, ESI, EDI, EBP) are preserved across the call

### Requirement 4: 进程创建 — 让新进程"出生"

**User Story:** 作为一个操作系统内核，我想要能够创建新的内核线程，以便系统可以同时运行多个任务。

**背景说明：** 创建一个新进程需要做以下准备工作：

1. **分配 PCB**：在 process_table 中找到一个 UNUSED 的槽位
2. **分配内核栈**：用 `kmalloc(4096)` 分配一个 4KB 的栈空间
3. **初始化栈内容**：在栈上预先放好"假的"寄存器值和返回地址，这样第一次 context_switch 到这个进程时，`ret` 会跳转到进程的入口函数
4. **设置 PCB 字段**：PID、状态设为 READY、保存栈指针

栈的初始化是最巧妙的部分。我们需要让新进程的栈看起来"好像它之前被 context_switch 暂停过"一样。context_switch 恢复时会依次 pop ebp, edi, esi, ebx，然后 ret。所以我们在栈上从底到顶放置：

```
[栈底（高地址）]
  entry_point    ← ret 会弹出这个地址作为 EIP
  0x00000000     ← 假的 EBX
  0x00000000     ← 假的 ESI
  0x00000000     ← 假的 EDI
  0x00000000     ← 假的 EBP
[栈顶（低地址）] ← 新进程的 ESP 指向这里
```

这样，当 context_switch 切换到这个新进程时，它会 pop 四个零值到 EBP/EDI/ESI/EBX，然后 `ret` 跳转到 entry_point——新进程就开始执行了。

#### Acceptance Criteria

1. WHEN `create_process(void (*entry_point)(void))` is called, THE Process_Manager SHALL search the process_table array from index 0 to 15 for the first entry with state == PROCESS_UNUSED to use as the new process's PCB slot
2. IF no UNUSED slot is found in process_table (all 16 slots are in use), THEN THE Process_Manager SHALL return -1 to indicate process creation failure
3. WHEN an UNUSED slot is found, THE Process_Manager SHALL allocate a 4KB kernel stack for the new process by calling `kmalloc(4096)`, and store the returned address as the process's kernel_stack_base
4. IF `kmalloc(4096)` returns null (allocation failure), THEN THE Process_Manager SHALL return -1 to indicate process creation failure without modifying the process_table entry
5. WHEN the kernel stack is allocated, THE Process_Manager SHALL initialize the stack to simulate a previous context_switch suspension by writing to the top of the stack (stack_base + 4096 - 20 bytes): the entry_point address at offset -4 from stack top (will be popped by `ret`), followed by four zero uint32_t values representing initial EBX, ESI, EDI, EBP (will be popped by context_switch restore sequence)
6. WHEN the stack is initialized, THE Process_Manager SHALL set the PCB fields: pid = slot index, state = PROCESS_READY, context.esp = stack_base + 4096 - 20 (pointing to the fake EBP at the top of the prepared stack), kernel_stack_base = allocated address, kernel_stack_size = 4096, page_directory = current kernel page directory physical address
7. WHEN the PCB is fully initialized, THE Process_Manager SHALL increment process_count by 1 and return the new process's PID (slot index) as a success indicator (value >= 0)

### Requirement 5: Round-Robin 调度器 — 决定"谁来运行"

**User Story:** 作为一个操作系统内核，我想要一个调度算法来公平地分配 CPU 时间给所有就绪进程，以便每个进程都能获得执行机会。

**背景说明：** Round-Robin 是最简单的调度算法：

1. 维护一个就绪进程列表
2. 当前进程用完时间片后，把它放到队列末尾
3. 从队列头部取出下一个进程运行

在我们的实现中，由于使用静态数组（process_table[16]），"队列"就是从当前 PID 开始，循环扫描数组找到下一个 READY 状态的进程。

调度器被定时器中断调用（每 10ms 一次）。流程：
1. 定时器中断触发 → 进入 timer ISR
2. timer ISR 调用 `schedule()`
3. `schedule()` 找到下一个 READY 进程
4. 调用 `context_switch()` 切换到该进程
5. 当该进程将来被切换回来时，从 `context_switch()` 返回
6. timer ISR 返回（IRET），进程继续执行

#### Acceptance Criteria

1. WHEN `schedule()` is called, THE Scheduler SHALL scan the process_table starting from (current_pid + 1) % 16, wrapping around circularly, to find the next process with state == PROCESS_READY
2. IF `schedule()` finds a READY process different from the current process, THE Scheduler SHALL set the current process's state from PROCESS_RUNNING to PROCESS_READY, set the found process's state to PROCESS_RUNNING, update current_pid to the found process's PID, and call `context_switch(&old_process->context.esp, new_process->context.esp)` to perform the actual switch
3. IF `schedule()` scans all 16 slots and finds no READY process other than the current one (only one runnable process exists), THE Scheduler SHALL take no action and return immediately, allowing the current process to continue running
4. IF `schedule()` is called when process_count is 0 or 1, THE Scheduler SHALL return immediately without attempting any context switch
5. THE Scheduler SHALL be callable from interrupt context (timer ISR), meaning it must be safe to call with interrupts disabled and must not enable interrupts internally

### Requirement 6: 定时器驱动的抢占式调度 — 把所有模块串起来

**User Story:** 作为一个操作系统内核，我想要定时器中断自动触发进程调度，以便实现真正的抢占式多任务——进程不需要主动让出 CPU。

**背景说明：** 这个需求把前面所有模块整合在一起，形成完整的多任务系统：

```
PIT 每 10ms 产生 IRQ0
    → CPU 跳转到 IDT vector 32 的处理函数
    → timer ISR 保存当前进程的寄存器（通过 context_switch）
    → schedule() 选择下一个进程
    → context_switch 恢复下一个进程的寄存器
    → timer ISR 返回（IRET）
    → 新进程从上次暂停的地方继续执行
```

需要特别注意的是，定时器 ISR 中调用 schedule() 时，中断是禁用的（CPU 进入中断处理时自动清除 IF 标志）。context_switch 完成后，当新进程从它之前的 timer ISR 返回时，IRET 会恢复 EFLAGS（包括 IF 标志），重新启用中断。

初始化顺序也很重要：必须先创建至少一个进程（把 kernel_main 本身注册为进程 0），然后才能启用定时器中断。否则定时器中断触发时 schedule() 会找不到任何进程。

#### Acceptance Criteria

1. WHEN the timer interrupt handler (IRQ0, vector 32) is invoked, THE Timer SHALL increment timer_ticks, send EOI to PIC, and then call `schedule()` to potentially switch to another process
2. WHEN `process_init()` is called during kernel startup, THE Process_Manager SHALL register the current execution context (kernel_main itself) as process 0 by: setting process_table[0].pid = 0, process_table[0].state = PROCESS_RUNNING, process_table[0].page_directory = current CR3 value, and incrementing process_count to 1; the context.esp field will be filled in naturally when the first context_switch occurs
3. WHEN `process_init()` is called, THE Process_Manager SHALL NOT allocate a separate kernel stack for process 0, because process 0 uses the existing kernel stack (ESP set to 0x90000 by the bootloader) that has been in use since boot
4. THE Kernel SHALL initialize the process management subsystem in `kernel_main()` in the following order after memory management initialization: (1) `process_init()` — register kernel_main as process 0, (2) create additional test processes using `create_process()`, (3) `timer_init()` — start the PIT and enable IRQ0 (this must be last because it triggers scheduling immediately)
5. THE Kernel SHALL create at least two additional test processes (process 1 and process 2) that each execute a simple infinite loop: repeatedly print a character (e.g., 'A' for process 1, 'B' for process 2) with a busy-wait delay between prints, to visually demonstrate that multitasking is working (characters from different processes appear interleaved on screen)
6. THE Timer interrupt handler (IRQ0 stub in isr.asm) SHALL use the same register-saving convention as the keyboard IRQ stub: pushad before calling the C handler, popad after the handler returns, then iret; this ensures all general-purpose registers are preserved across the timer interrupt
7. THE Process_Manager SHALL ensure that the timer interrupt handler and schedule() function together correctly handle the case where context_switch is called from within an ISR: the old process's state is frozen mid-ISR, and when it is later resumed, it returns through the ISR's popad and iret sequence, restoring its full register state and re-enabling interrupts via the saved EFLAGS

### Requirement 7: 可测试性支持 — 主机端验证

**User Story:** 作为一个操作系统开发者，我想要能够在主机（macOS/Linux）上测试进程管理的核心逻辑，以便快速验证正确性而不需要每次都启动 QEMU。

**背景说明：** 与阶段三相同，我们使用 `#ifdef TESTING` 条件编译来隔离硬件相关代码。进程管理中可以在主机端测试的逻辑包括：

- PCB 分配和初始化逻辑
- 进程创建（栈布局正确性）
- 调度器的进程选择算法（Round-Robin 循环扫描）
- 进程状态转换的正确性

不能在主机端测试的部分（需要 QEMU 验证）：
- 实际的 context_switch（涉及汇编和真实寄存器操作）
- PIT 硬件编程
- 定时器中断触发调度的完整流程

#### Acceptance Criteria

1. THE Process_Manager SHALL wrap all PIT I/O port operations (outb to ports 0x40, 0x43) and PIC operations (pic_clear_mask for IRQ0) inside `#ifndef TESTING` guards, so that timer_init() becomes a no-op in test mode except for setting the timer_ticks variable to 0
2. THE Process_Manager SHALL wrap the `context_switch()` assembly function call inside `#ifndef TESTING` guards, and in TESTING mode provide a mock implementation that simply updates the old_esp_ptr value and sets a test flag indicating context_switch was called, without actually switching stacks
3. THE Process_Manager SHALL expose the process_table array, current_pid, process_count, and timer_ticks variables via `#ifdef TESTING` extern declarations in the header file, allowing test code to directly inspect and verify internal state
4. THE Process_Manager SHALL provide all process management functions (create_process, schedule, process_init) with identical logic in both TESTING and production modes, differing only in the hardware interaction stubs (context_switch, PIT programming, PIC masking)
5. THE Process_Manager SHALL ensure that the `create_process()` function's stack initialization logic (writing entry_point and dummy register values) works correctly on both 32-bit (production) and 64-bit (test host) platforms by using uint32_t pointer arithmetic for stack layout, consistent with the approach used in kheap.c
