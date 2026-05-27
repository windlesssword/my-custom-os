/**
 * Process Management - PCB data structures and public API
 *
 * Defines the Process Control Block (PCB) and CPU context structures
 * for the kernel's cooperative/preemptive multitasking system.
 *
 * All processes are kernel threads sharing the same page directory.
 * A static array of 16 PCB slots is used (no dynamic allocation for PCBs).
 * Each process gets a 4KB kernel stack allocated via kmalloc().
 */
#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

/* Process state constants */
#define PROCESS_UNUSED   0
#define PROCESS_READY    1
#define PROCESS_RUNNING  2
#define PROCESS_BLOCKED  3

/* Maximum number of concurrent processes */
#define MAX_PROCESSES    16

/* Kernel stack size per process (one page frame) */
#define KERNEL_STACK_SIZE 4096

/**
 * cpu_context_t - CPU register snapshot
 *
 * Stores the complete CPU register state needed to resume a process.
 * Note: The actual context_switch only uses the esp field directly;
 * callee-saved registers (EBX, ESI, EDI, EBP) are saved/restored
 * via the stack during context_switch.
 */
typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
    uint32_t esi;
    uint32_t edi;
    uint32_t ebp;
    uint32_t esp;       /* Stack pointer - used by context_switch */
    uint32_t eip;
    uint32_t eflags;
} cpu_context_t;

/**
 * pcb_t - Process Control Block
 *
 * Contains all state information for a single process.
 * Uses uint32_t for addresses (not pointers) to ensure consistent
 * struct size on both 32-bit (production) and 64-bit (test host).
 */
typedef struct {
    uint32_t      pid;              /* Process identifier (0-15) */
    uint32_t      state;            /* PROCESS_UNUSED/READY/RUNNING/BLOCKED */
    cpu_context_t context;          /* CPU register snapshot */
    uint32_t      kernel_stack_base;/* Kernel stack base address (kmalloc return) */
    uint32_t      kernel_stack_size;/* Kernel stack size (fixed 4096) */
    uint32_t      page_directory;   /* Page directory physical address (shared) */
} pcb_t;

/* Public API */
void process_init(void);
int  create_process(void (*entry_point)(void));
void schedule(void);

/* Assembly-implemented context switch (mock in TESTING mode) */
extern void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp);

#ifdef TESTING
/* Testing mode: expose internal state for verification */
extern pcb_t    process_table[MAX_PROCESSES];
extern uint32_t current_pid;
extern uint32_t process_count;

/* Mock context_switch tracking variables */
extern int      mock_context_switch_called;
extern uint32_t mock_old_esp_ptr_value;
extern uint32_t mock_new_esp_value;
#endif

#endif /* PROCESS_H */
