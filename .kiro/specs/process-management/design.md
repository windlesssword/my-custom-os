# Design Document: Process Management（进程管理）

## Overview

本设计文档描述 CustomOS 项目**阶段四：进程管理**的技术架构。该子系统在阶段三（内存管理）的基础上，实现协作式/抢占式多任务，包含以下核心模块：

1. **Process Control Block (PCB)** — 进程状态数据结构，静态数组管理 16 个进程槽位
2. **Context Switch** — 纯汇编实现的 CPU 状态切换，cdecl 调用约定
3. **Process Creation** — 内核线程创建，栈布局初始化
4. **Round-Robin Scheduler** — 循环扫描调度算法
5. **PIT Timer** — 100Hz 定时器中断驱动抢占式调度

设计原则：
- **教育优先**：代码清晰易懂，使用最简单的 Round-Robin 算法
- **最小化切换开销**：context_switch 只保存/恢复 callee-saved 寄存器 + ESP
- **共享地址空间**：所有进程使用同一个 Page Directory（内核线程模型）
- **可测试性**：`#ifdef TESTING` 隔离硬件操作，mock context_switch 支持主机端验证

## Architecture

### 系统架构图

```mermaid
graph TD
    subgraph "kernel_main() 初始化顺序"
        A[pmm_init / paging_init / kheap_init] --> B[process_init]
        B --> C[create_process × N]
        C --> D[timer_init]
        D --> E["sti — 启用中断"]
    end

    subgraph "模块依赖关系"
        PCB[Process Table<br/>pcb_t process_table 16]
        CTX[Context Switch<br/>NASM assembly]
        SCHED[Scheduler<br/>Round-Robin]
        PIT[PIT Timer<br/>100Hz IRQ0]
        IDT_MOD[IDT vector 32]
        PIC_MOD[PIC IRQ0 unmask]

        PIT -->|IRQ0 触发| IDT_MOD
        IDT_MOD -->|调用| SCHED
        SCHED -->|调用| CTX
        SCHED -->|读写| PCB
        CTX -->|切换 ESP| PCB
    end
```

### 多任务执行流程

```mermaid
sequenceDiagram
    participant PIT as PIT (100Hz)
    participant CPU as CPU
    participant ISR as timer_isr (vector 32)
    participant SCHED as schedule()
    participant CTX as context_switch()

    Note over CPU: Process A 正在运行
    PIT->>CPU: IRQ0 中断
    CPU->>ISR: pushad, 保存 Process A 寄存器到栈
    ISR->>ISR: timer_ticks++
    ISR->>ISR: pic_send_eoi(0)
    ISR->>SCHED: schedule()
    SCHED->>SCHED: 找到下一个 READY 进程 B
    SCHED->>CTX: context_switch(&A.esp, B.esp)
    Note over CTX: 保存 EBX/ESI/EDI/EBP 到 A 的栈
    Note over CTX: 保存 ESP 到 A 的 PCB
    Note over CTX: 加载 B 的 ESP
    Note over CTX: 恢复 EBX/ESI/EDI/EBP 从 B 的栈
    CTX->>ISR: ret (返回到 B 之前的 timer_isr)
    ISR->>CPU: popad, iret
    Note over CPU: Process B 继续运行
```

### 内存布局（进程栈分配）

```
Virtual Address Layout (after Phase 4):
┌─────────────────────────────────────────────────┐ 0xFFFFFFFF
│         Unmapped (future use)                   │
├─────────────────────────────────────────────────┤ 0x00800000 (8MB)
│  Kernel Heap: 4MB                               │
│  ├── PCB 不在堆上（静态全局数组）                  │
│  ├── Process 1 stack: kmalloc(4096)             │
│  ├── Process 2 stack: kmalloc(4096)             │
│  └── ... (最多 15 个进程栈)                      │
├─────────────────────────────────────────────────┤ 0x00400000 (4MB)
│  Identity Mapped: first 4MB                     │
│  ├── Kernel code/data                           │
│  ├── Process 0 (kernel_main) 使用原始栈          │
│  │   ESP 初始 = 0x90000 (bootloader 设置)       │
│  ├── VGA buffer @ 0xB8000                       │
│  └── IDT, GDT, Page Tables                     │
└─────────────────────────────────────────────────┘ 0x00000000
```

## Components and Interfaces

### Module 1: Process Control Block (`kernel/process.h`)

```c
/* kernel/process.h */
#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

/* 进程状态常量 */
#define PROCESS_UNUSED   0
#define PROCESS_READY    1
#define PROCESS_RUNNING  2
#define PROCESS_BLOCKED  3

/* 最大进程数 */
#define MAX_PROCESSES    16

/* 内核栈大小 */
#define KERNEL_STACK_SIZE 4096

/*
 * cpu_context_t — CPU 寄存器快照
 * 保存进程被暂停时的完整寄存器状态。
 * 注意：实际 context_switch 只通过栈保存 callee-saved 寄存器，
 * 此结构体中的 esp 字段是 context_switch 使用的关键字段。
 */
typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
    uint32_t esi;
    uint32_t edi;
    uint32_t ebp;
    uint32_t esp;       /* context_switch 保存/恢复的栈指针 */
    uint32_t eip;
    uint32_t eflags;
} cpu_context_t;

/*
 * pcb_t — 进程控制块
 * 每个进程的完整状态信息。
 */
typedef struct {
    uint32_t      pid;              /* 进程标识符 (0-15) */
    uint32_t      state;            /* PROCESS_UNUSED/READY/RUNNING/BLOCKED */
    cpu_context_t context;          /* CPU 寄存器快照 */
    uint32_t      kernel_stack_base;/* 内核栈基地址 (kmalloc 返回值) */
    uint32_t      kernel_stack_size;/* 内核栈大小 (固定 4096) */
    uint32_t      page_directory;   /* 页目录物理地址 (本阶段所有进程相同) */
} pcb_t;

/* 公共接口 */
void process_init(void);
int  create_process(void (*entry_point)(void));
void schedule(void);

/* 汇编实现的上下文切换 (在 TESTING 模式下为 mock) */
extern void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp);

#ifdef TESTING
/* 测试模式：暴露内部状态 */
extern pcb_t    process_table[MAX_PROCESSES];
extern uint32_t current_pid;
extern uint32_t process_count;

/* Mock context_switch 记录 */
extern int      mock_context_switch_called;
extern uint32_t mock_old_esp_ptr_value;
extern uint32_t mock_new_esp_value;
#endif

#endif /* PROCESS_H */
```

**设计决策：**

1. **cpu_context_t 包含完整寄存器集但 context_switch 只用 esp 字段**：结构体保留完整寄存器是为阶段六（用户态进程）做准备。本阶段的 context_switch 是"轻量级"的——只保存 callee-saved 寄存器到栈上，然后切换 ESP。PCB 中的 `context.esp` 是唯一被 context_switch 直接读写的字段。

2. **静态数组 vs 动态分配**：process_table 使用全局静态数组（不在堆上），避免了"鸡生蛋"问题——进程管理初始化时堆已经可用，但静态数组更简单且不会碎片化。

3. **kernel_stack_base 使用 uint32_t 而非指针**：与 kheap.h 中 `next_offset` 的设计一致，确保 PCB 结构体在 32-bit（生产）和 64-bit（测试主机）上大小一致。测试时通过强制转换使用。

### Module 2: Timer (`kernel/timer.h`, `kernel/timer.c`)

```c
/* kernel/timer.h */
#ifndef TIMER_H
#define TIMER_H

#include "types.h"

/* PIT 常量 */
#define PIT_FREQUENCY       1193182   /* PIT 内部时钟频率 (Hz) */
#define TIMER_HZ            100       /* 目标中断频率: 100Hz = 每 10ms 一次 */
#define PIT_DIVISOR         (PIT_FREQUENCY / TIMER_HZ)  /* = 11932 */

/* PIT I/O 端口 */
#define PIT_CHANNEL0_DATA   0x40      /* Channel 0 数据端口 */
#define PIT_COMMAND         0x43      /* 命令寄存器 */

/* PIT 命令字节: Channel 0, lobyte/hibyte, Mode 3 (square wave) */
#define PIT_CMD_BYTE        0x36

/* 公共接口 */
void timer_init(void);

#ifdef TESTING
extern uint32_t timer_ticks;
#endif

#endif /* TIMER_H */
```

```c
/* kernel/timer.c — 核心逻辑 (简化伪代码) */

#include "timer.h"
#include "process.h"
#include "pic.h"
#include "idt.h"
#include "ports.h"

uint32_t timer_ticks = 0;

/* IRQ0 中断处理函数 — 由 isr.asm 的 irq0 stub 调用 */
void irq_handler_0(void) {
    timer_ticks++;
    pic_send_eoi(0);    /* EOI 在 schedule 之前发送 */
    schedule();
}

void timer_init(void) {
#ifndef TESTING
    /* 编程 PIT: Mode 3, Channel 0, 16-bit counter */
    outb(PIT_COMMAND, PIT_CMD_BYTE);
    outb(PIT_CHANNEL0_DATA, (uint8_t)(PIT_DIVISOR & 0xFF));
    outb(PIT_CHANNEL0_DATA, (uint8_t)(PIT_DIVISOR >> 8));

    /* 解除 IRQ0 屏蔽 */
    pic_clear_mask(0);
#endif

    /* 注册 IRQ0 handler 到 IDT vector 32 */
    idt_set_gate(32, (uint32_t)irq0);  /* irq0 是 isr.asm 中的 stub */

    timer_ticks = 0;
}
```

**设计决策：**

1. **EOI 在 schedule() 之前发送**：如果 EOI 在 context_switch 之后发送，当进程 A 被切换出去后，PIC 会一直认为 IRQ0 还在处理中，阻塞后续定时器中断。提前发送 EOI 确保即使 context_switch 切换到另一个进程，PIT 中断仍能正常触发。

2. **timer_ticks 使用 uint32_t**：在 100Hz 下，uint32_t 可以计数约 497 天不溢出。对于教育项目足够。

3. **TESTING 模式下 PIT/PIC 操作为 no-op**：但 `idt_set_gate` 和 `timer_ticks` 初始化仍然执行，允许测试验证 handler 注册和 tick 计数逻辑。

### Module 3: Context Switch (`kernel/context_switch.asm`)

```nasm
; kernel/context_switch.asm — 上下文切换核心
; void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp)
;
; cdecl 调用约定:
;   [esp+4] = old_esp_ptr (第一个参数)
;   [esp+8] = new_esp     (第二个参数)
;
; 功能:
;   1. 保存 callee-saved 寄存器到当前栈
;   2. 保存当前 ESP 到 *old_esp_ptr
;   3. 加载 new_esp 到 ESP
;   4. 恢复 callee-saved 寄存器从新栈
;   5. ret (从新栈弹出返回地址)

[bits 32]
global context_switch

context_switch:
    ; 保存 callee-saved 寄存器 (cdecl: EBX, ESI, EDI, EBP)
    push ebx
    push esi
    push edi
    push ebp

    ; 此时栈布局 (从 ESP 向上):
    ;   [esp+0]  = saved EBP
    ;   [esp+4]  = saved EDI
    ;   [esp+8]  = saved ESI
    ;   [esp+12] = saved EBX
    ;   [esp+16] = return address (call 压入)
    ;   [esp+20] = old_esp_ptr (第一个参数)
    ;   [esp+24] = new_esp     (第二个参数)

    ; 保存当前 ESP 到 *old_esp_ptr
    mov eax, [esp+20]      ; eax = old_esp_ptr
    mov [eax], esp         ; *old_esp_ptr = current ESP

    ; 切换到新进程的栈
    mov eax, [esp+24]      ; eax = new_esp
    mov esp, eax           ; ESP = new_esp

    ; 从新栈恢复 callee-saved 寄存器
    pop ebp
    pop edi
    pop esi
    pop ebx

    ; ret: 从新栈弹出返回地址到 EIP
    ret
```

**设计决策：**

1. **只保存 callee-saved 寄存器**：cdecl 约定规定 EAX/ECX/EDX 是 caller-saved，调用 context_switch 的 C 代码（schedule）已经假设这些寄存器可能被破坏。只保存 EBX/ESI/EDI/EBP 就足够了。

2. **不显式保存/恢复 EIP**：`call context_switch` 自动把返回地址压栈，`ret` 自动从栈弹出返回地址。切换 ESP 后，`ret` 弹出的是新进程栈上的返回地址——对于已运行过的进程，这是它上次调用 context_switch 时的返回点；对于新进程，这是 entry_point。

3. **不保存/恢复 EFLAGS**：中断标志（IF）由 ISR 的 `iret` 通过恢复 EFLAGS 来管理。context_switch 本身在中断禁用状态下执行（在 timer ISR 内），不需要操作 EFLAGS。

### Module 4: Process Creation (`kernel/process.c` 部分)

```c
/*
 * create_process — 创建新的内核线程
 *
 * 参数: entry_point — 新进程的入口函数
 * 返回: >= 0 成功 (PID), -1 失败
 */
int create_process(void (*entry_point)(void)) {
    int slot = -1;
    int i;

    /* 1. 查找第一个 UNUSED 槽位 */
    for (i = 0; i < MAX_PROCESSES; i++) {
        if (process_table[i].state == PROCESS_UNUSED) {
            slot = i;
            break;
        }
    }
    if (slot == -1) return -1;  /* 进程表已满 */

    /* 2. 分配 4KB 内核栈 */
    void* stack = kmalloc(KERNEL_STACK_SIZE);
    if (stack == NULL) return -1;  /* 内存不足 */

    /* 3. 初始化栈布局 — 模拟 context_switch 暂停后的状态 */
    uint32_t* stack_top = (uint32_t*)((char*)stack + KERNEL_STACK_SIZE);

    /*
     * 栈从高地址向低地址增长，布局如下：
     *   stack_top[-1] = entry_point  (ret 弹出的地址)
     *   stack_top[-2] = 0            (初始 EBX)
     *   stack_top[-3] = 0            (初始 ESI)
     *   stack_top[-4] = 0            (初始 EDI)
     *   stack_top[-5] = 0            (初始 EBP)
     *   ← ESP 指向这里 (stack_top - 5)
     */
    stack_top[-1] = (uint32_t)entry_point;
    stack_top[-2] = 0;  /* EBX */
    stack_top[-3] = 0;  /* ESI */
    stack_top[-4] = 0;  /* EDI */
    stack_top[-5] = 0;  /* EBP */

    /* 4. 设置 PCB 字段 */
    process_table[slot].pid = (uint32_t)slot;
    process_table[slot].state = PROCESS_READY;
    process_table[slot].context.esp = (uint32_t)(uintptr_t)(stack_top - 5);
    process_table[slot].kernel_stack_base = (uint32_t)(uintptr_t)stack;
    process_table[slot].kernel_stack_size = KERNEL_STACK_SIZE;
    process_table[slot].page_directory = 0;  /* 共享内核页目录 */

    /* 5. 更新计数器 */
    process_count++;
    return slot;
}
```

### Module 5: Scheduler (`kernel/process.c` 部分)

```c
/*
 * schedule — Round-Robin 调度器
 *
 * 从 (current_pid + 1) % 16 开始循环扫描，找到第一个 READY 进程并切换。
 * 如果只有当前进程在运行（无其他 READY 进程），直接返回。
 */
void schedule(void) {
    uint32_t i, next_pid;

    /* 快速退出：只有 0 或 1 个进程时无需调度 */
    if (process_count <= 1) return;

    /* 循环扫描找下一个 READY 进程 */
    for (i = 1; i <= MAX_PROCESSES; i++) {
        next_pid = (current_pid + i) % MAX_PROCESSES;
        if (process_table[next_pid].state == PROCESS_READY) {
            /* 找到了，执行切换 */
            pcb_t* old_proc = &process_table[current_pid];
            pcb_t* new_proc = &process_table[next_pid];

            old_proc->state = PROCESS_READY;
            new_proc->state = PROCESS_RUNNING;
            current_pid = next_pid;

            context_switch(&old_proc->context.esp,
                           new_proc->context.esp);
            return;
        }
    }
    /* 没找到其他 READY 进程，当前进程继续运行 */
}
```

**设计决策：**

1. **循环扫描从 (current_pid + 1) % 16 开始**：确保公平性——不会总是从 0 开始扫描导致低 PID 进程获得更多 CPU 时间。

2. **process_count <= 1 快速退出**：避免在只有一个进程时做无意义的数组扫描。

3. **状态转换 RUNNING → READY**：被切换出去的进程从 RUNNING 变为 READY（仍然可调度）。新进程从 READY 变为 RUNNING。

4. **context_switch 返回后**：当进程 A 将来被重新调度时，它会从 `context_switch` 调用处返回，继续执行 `schedule()` 的 `return` 语句，然后返回到 timer ISR，最终通过 `iret` 恢复执行。

### Module 6: IRQ0 Assembly Stub (`kernel/isr.asm` 新增)

```nasm
; IRQ0 = Timer (mapped to vector 32 = 32 + 0)
; 使用与 IRQ1 (keyboard) 相同的 pushad/popad 模式
extern irq_handler_0

global irq0
irq0:
    pushad              ; 保存所有通用寄存器
    call irq_handler_0  ; 调用 C handler (timer_ticks++, EOI, schedule)
    popad               ; 恢复所有通用寄存器
    iret                ; 中断返回 (恢复 EIP, CS, EFLAGS)
```

**设计决策：**

使用 `pushad/popad` 而非只保存 callee-saved 寄存器，原因：
- ISR 必须保证**所有**寄存器在中断前后不变（对被中断的代码透明）
- `pushad` 保存 EAX/ECX/EDX/EBX/ESP/EBP/ESI/EDI（8 个寄存器，32 字节）
- 即使 `irq_handler_0` 内部调用了 `schedule()` → `context_switch()`，当进程被切换回来时，它从 `context_switch` 返回 → `schedule` 返回 → `irq_handler_0` 返回 → 回到这里的 `popad` → `iret`
- `iret` 恢复 EFLAGS（包括 IF 标志），重新启用中断

### Module 7: Process Initialization (`kernel/process.c` 部分)

```c
/*
 * process_init — 将 kernel_main 注册为进程 0
 *
 * 必须在 create_process() 和 timer_init() 之前调用。
 * Process 0 使用 bootloader 设置的原始栈 (ESP=0x90000)，
 * 不需要分配新栈。context.esp 会在第一次 context_switch 时被自然填充。
 */
void process_init(void) {
    /* 清零整个进程表 */
    int i;
    for (i = 0; i < MAX_PROCESSES; i++) {
        process_table[i].state = PROCESS_UNUSED;
        process_table[i].pid = 0;
    }

    /* 注册 kernel_main 为进程 0 */
    process_table[0].pid = 0;
    process_table[0].state = PROCESS_RUNNING;
    process_table[0].kernel_stack_base = 0;  /* 使用原始栈，不分配 */
    process_table[0].kernel_stack_size = 0;
    process_table[0].page_directory = 0;     /* 共享内核页目录 */

    current_pid = 0;
    process_count = 1;
}
```

### Module 8: Testing Mock (`kernel/process.c` 中 TESTING 部分)

```c
#ifdef TESTING
/* Mock context_switch — 记录调用但不实际切换栈 */
int      mock_context_switch_called = 0;
uint32_t mock_old_esp_ptr_value = 0;
uint32_t mock_new_esp_value = 0;

void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp) {
    mock_context_switch_called = 1;
    mock_old_esp_ptr_value = (uint32_t)(uintptr_t)old_esp_ptr;
    mock_new_esp_value = new_esp;
    /* 模拟保存当前 ESP（使用一个假值） */
    *old_esp_ptr = 0xDEADBEEF;
}
#endif
```

### 公共接口汇总

| 模块 | 函数 | 参数 | 返回值 |
|------|------|------|--------|
| Process | `process_init()` | void | void |
| Process | `create_process(entry)` | void (*)(void) | int (PID or -1) |
| Process | `schedule()` | void | void |
| Context | `context_switch(old, new)` | uint32_t*, uint32_t | void |
| Timer | `timer_init()` | void | void |
| Timer | `irq_handler_0()` | void | void |

## Data Models

### PCB 结构体内存布局

```
pcb_t (sizeof = 56 bytes on 32-bit):
┌──────────────────────────────────────────────────────┐
│ pid              (4 bytes)  offset 0                  │
│ state            (4 bytes)  offset 4                  │
├──────────────────────────────────────────────────────┤
│ context.eax      (4 bytes)  offset 8                  │
│ context.ebx      (4 bytes)  offset 12                 │
│ context.ecx      (4 bytes)  offset 16                 │
│ context.edx      (4 bytes)  offset 20                 │
│ context.esi      (4 bytes)  offset 24                 │
│ context.edi      (4 bytes)  offset 28                 │
│ context.ebp      (4 bytes)  offset 32                 │
│ context.esp      (4 bytes)  offset 36  ← context_switch 使用 │
│ context.eip      (4 bytes)  offset 40                 │
│ context.eflags   (4 bytes)  offset 44                 │
├──────────────────────────────────────────────────────┤
│ kernel_stack_base(4 bytes)  offset 48                 │
│ kernel_stack_size(4 bytes)  offset 52                 │
│ page_directory   (4 bytes)  offset 56                 │
└──────────────────────────────────────────────────────┘
Total: 60 bytes
```

### 新进程栈初始布局

```
新进程的 4KB 栈 (kmalloc 分配):

stack_base (低地址)                    stack_base + 4096 (高地址)
│                                      │
▼                                      ▼
┌──────────────────────────────────────┐
│          未使用空间                    │
│          (4096 - 20 = 4076 bytes)    │
├──────────────────────────────────────┤ ← ESP 指向这里
│  0x00000000  (初始 EBP)  [esp+0]     │   stack_top[-5]
├──────────────────────────────────────┤
│  0x00000000  (初始 EDI)  [esp+4]     │   stack_top[-4]
├──────────────────────────────────────┤
│  0x00000000  (初始 ESI)  [esp+8]     │   stack_top[-3]
├──────────────────────────────────────┤
│  0x00000000  (初始 EBX)  [esp+12]    │   stack_top[-2]
├──────────────────────────────────────┤
│  entry_point (返回地址)  [esp+16]    │   stack_top[-1]
└──────────────────────────────────────┘ ← stack_top (高地址)

context_switch 恢复时的执行顺序:
  pop ebp  ← 弹出 0x00000000
  pop edi  ← 弹出 0x00000000
  pop esi  ← 弹出 0x00000000
  pop ebx  ← 弹出 0x00000000
  ret      ← 弹出 entry_point 到 EIP，开始执行新进程
```

### Process 0 (kernel_main) 的特殊处理

```
Process 0 不分配新栈，使用 bootloader 设置的原始栈:

0x90000 (栈底，高地址)
│  ... kernel_main 的调用栈 ...
│  ... timer ISR pushad 保存的寄存器 ...
│  ... schedule() 的栈帧 ...
│  ... context_switch 保存的 EBX/ESI/EDI/EBP ...
▼
ESP (第一次被切换出去时保存到 process_table[0].context.esp)

当 Process 0 被重新调度时:
  context_switch 加载保存的 ESP
  → pop ebp/edi/esi/ebx
  → ret (返回到 schedule)
  → schedule 返回到 irq_handler_0
  → irq_handler_0 返回
  → popad (恢复 timer ISR 保存的寄存器)
  → iret (恢复 Process 0 被中断时的 EIP/EFLAGS)
```

### 进程状态转换图

```mermaid
stateDiagram-v2
    [*] --> UNUSED: 初始状态
    UNUSED --> READY: create_process()
    READY --> RUNNING: schedule() 选中
    RUNNING --> READY: schedule() 切换出去
    RUNNING --> BLOCKED: (本阶段未使用，预留)
    BLOCKED --> READY: (本阶段未使用，预留)
```

### PIT 编程参数

```
PIT 内部时钟: 1,193,182 Hz
目标频率:     100 Hz (每 10ms 一次中断)
Divisor:      1,193,182 / 100 = 11,932 (0x2E9C)

命令字节 0x36 解码:
  Bits 7-6: 00 = Channel 0
  Bits 5-4: 11 = Access mode: lobyte/hibyte
  Bits 3-1: 011 = Mode 3 (square wave generator)
  Bit 0:    0  = Binary counting

写入顺序:
  outb(0x43, 0x36)           ; 命令
  outb(0x40, 0x9C)           ; divisor 低字节 (11932 & 0xFF = 0x9C)
  outb(0x40, 0x2E)           ; divisor 高字节 (11932 >> 8 = 0x2E)
```

## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system — essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

### Property 1: create_process 选择第一个 UNUSED 槽位并正确初始化 PCB

*For any* process_table 状态（其中至少有一个 UNUSED 槽位）和任意有效的 entry_point 地址，调用 `create_process(entry_point)` 后：
- 返回值等于 process_table 中第一个（最低索引）UNUSED 槽位的索引
- 该槽位的 state 变为 PROCESS_READY
- 该槽位的 pid 等于槽位索引
- 该槽位的 kernel_stack_base 非零
- 该槽位的 kernel_stack_size 等于 4096

**Validates: Requirements 4.1, 4.6, 4.7**

### Property 2: create_process 栈布局正确性

*For any* 有效的 entry_point 地址（uint32_t 范围内的任意值），调用 `create_process(entry_point)` 成功后，新进程的栈内容满足：
- `context.esp` 指向的位置开始，连续 5 个 uint32_t 值依次为：0 (EBP), 0 (EDI), 0 (ESI), 0 (EBX), entry_point (返回地址)
- `context.esp` 等于 `kernel_stack_base + 4096 - 20`

**Validates: Requirements 4.5, 4.6**

### Property 3: process_count 不变量

*For any* 对 process_table 的操作序列（包括 process_init 和任意次 create_process 调用），`process_count` 的值始终等于 process_table 中 state != PROCESS_UNUSED 的条目数量。

**Validates: Requirements 1.6, 4.7**

### Property 4: schedule Round-Robin 选择正确性

*For any* process_table 状态（其中 current_pid 指向一个 RUNNING 进程，且至少存在一个其他 READY 进程），调用 `schedule()` 后：
- 被选中的进程是从 (current_pid + 1) % 16 开始循环扫描遇到的第一个 READY 进程
- 原 RUNNING 进程的 state 变为 READY
- 被选中进程的 state 变为 RUNNING
- current_pid 更新为被选中进程的 PID
- mock_context_switch_called 为 true（在 TESTING 模式下）

**Validates: Requirements 5.1, 5.2**

### Property 5: timer_ticks 单调递增

*For any* 正整数 N，连续调用 `irq_handler_0()` N 次后，`timer_ticks` 的值等于调用前的值加 N。

**Validates: Requirements 2.8**

## Error Handling

### Process Creation 错误处理

| 场景 | 处理方式 |
|------|----------|
| `create_process()` 进程表已满（16 个槽位全部非 UNUSED） | 返回 -1 |
| `create_process()` kmalloc(4096) 返回 NULL（堆空间不足） | 返回 -1，不修改 process_table |
| `create_process(NULL)` 传入空指针 | 未定义行为（教育项目不做额外校验，进程会跳转到地址 0 触发异常） |

### Scheduler 错误处理

| 场景 | 处理方式 |
|------|----------|
| `schedule()` 只有一个进程（process_count <= 1） | 立即返回，不做任何操作 |
| `schedule()` 没有其他 READY 进程 | 立即返回，当前进程继续运行 |
| `schedule()` 在中断上下文中被调用 | 正常工作——不会内部启用中断 |

### Timer 错误处理

| 场景 | 处理方式 |
|------|----------|
| timer_ticks 溢出（uint32_t 最大值） | 自然回绕到 0（约 497 天后，不影响调度） |
| PIT 编程失败 | 无检测机制（硬件操作无返回值），系统将无法产生定时器中断 |

### 初始化顺序错误

| 场景 | 后果 |
|------|------|
| timer_init() 在 process_init() 之前调用 | schedule() 找不到 RUNNING 进程，行为未定义 |
| create_process() 在 process_init() 之前调用 | process_count 不正确，可能覆盖 slot 0 |
| 未调用 sti 就期望多任务工作 | 定时器中断不会触发，只有一个进程运行 |

## Testing Strategy

### 测试架构

与阶段三相同，使用 `#ifdef TESTING` 条件编译实现双模式：
- **Production mode**：使用真实 PIT/PIC 硬件、NASM context_switch
- **Testing mode**：PIT/PIC 操作为 no-op，context_switch 为 mock（记录调用参数）

测试在**主机端**（macOS/Linux，64-bit）运行，使用主机 GCC 编译。

### 双重测试方法

**Unit Tests（单元测试）**：验证具体示例和边界条件
- process_init() 后 process_table[0].state == RUNNING
- process_init() 后 process_count == 1
- create_process() 进程表满时返回 -1
- create_process() 堆耗尽时返回 -1
- schedule() 只有一个进程时不切换
- timer_init() 后 timer_ticks == 0
- 常量值验证 (PROCESS_UNUSED == 0, TIMER_HZ == 100, etc.)

**Property Tests（属性测试）**：验证跨所有输入的通用属性
- 使用 [theft](https://github.com/silentbicycle/theft) 库
- 每个属性测试最少运行 200 次迭代
- 每个测试用注释标注对应的 design property

### Property-Based Testing 配置

**库选择**：theft（C 语言，与阶段三一致）

**测试标注格式**：
```c
/* Feature: process-management, Property 1: create_process slot selection and PCB init */
```

**迭代次数**：每个 property test 配置 `trials = 200`

### 测试文件结构

```
tests/
├── test_process.c      — 进程创建 + 调度器 unit tests + property tests
├── test_timer.c        — 定时器 unit tests + property tests
└── Makefile            — 更新：新增 test_process 和 test_timer 目标
```

### 各 Property 的测试策略

| Property | Generator 策略 | 验证方式 |
|----------|---------------|----------|
| P1: create_process 槽位选择 + PCB 初始化 | 随机设置 process_table 中若干槽位为非 UNUSED 状态，随机生成 entry_point 值 | 验证返回值 = 最低 UNUSED 索引，验证 PCB 字段正确 |
| P2: create_process 栈布局 | 随机生成 entry_point 值 (uint32_t 范围) | 读取 context.esp 指向的内存，验证 5 个 uint32_t 值正确 |
| P3: process_count 不变量 | 随机生成 create_process 调用序列（0-15 次） | 每次调用后验证 process_count == 非 UNUSED 条目数 |
| P4: schedule Round-Robin | 随机设置 process_table 状态（多个 READY + 一个 RUNNING），随机 current_pid | 验证选中的进程 = 从 current_pid+1 循环扫描的第一个 READY |
| P5: timer_ticks 递增 | 随机生成 N (1-1000) | 调用 irq_handler_0() N 次，验证 ticks 增加了 N |

### QEMU 集成测试

主机端测试无法验证的部分，需要在 QEMU 中确认：
1. 启动后屏幕交替显示 'A' 和 'B' 字符（证明两个进程在轮流执行）
2. 键盘输入仍然正常工作（IRQ1 不受影响）
3. 系统不会三重故障（context_switch 栈布局正确）
4. 长时间运行稳定（无栈溢出、无内存泄漏）

### Mock 策略

```c
#ifdef TESTING
/* context_switch mock — 不实际切换栈，只记录参数 */
void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp) {
    mock_context_switch_called = 1;
    mock_old_esp_ptr_value = (uint32_t)(uintptr_t)old_esp_ptr;
    mock_new_esp_value = new_esp;
    *old_esp_ptr = 0xDEADBEEF;  /* 模拟保存 ESP */
}

/* PIT/PIC 操作在 #ifndef TESTING 中，自动成为 no-op */
/* pic_send_eoi 和 pic_clear_mask 在 TESTING 模式下仍可调用（空实现或记录调用） */
#endif
```

### 跨平台兼容性

与 kheap.c 的策略一致：
- PCB 中使用 `uint32_t` 存储地址（而非指针），确保结构体大小在 32-bit 和 64-bit 平台一致
- 栈布局使用 `uint32_t*` 指针算术写入 4 字节值
- 测试中通过 `(uintptr_t)` 转换在 64-bit 主机上安全操作
