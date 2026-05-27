/**
 * Process Management - PCB table, initialization, and scheduling
 *
 * Implements the process table (static array of 16 PCBs), process
 * initialization (registering kernel_main as process 0), process
 * creation, and the Round-Robin scheduler.
 *
 * In TESTING mode:
 *   - context_switch is a mock that records call parameters
 *   - process_table, current_pid, process_count are non-static (extern-visible)
 *
 * In production mode:
 *   - context_switch is the real NASM assembly implementation
 *   - process_table, current_pid, process_count are file-static
 */
#include "process.h"
#include "kheap.h"

#ifdef TESTING
#include <stdint.h>  /* for uintptr_t on 64-bit test host */
#endif

/* ============================================================
 * Global variables
 *
 * In TESTING mode these are non-static so test code can inspect them
 * via the extern declarations in process.h.
 * ============================================================ */

#ifdef TESTING
pcb_t    process_table[MAX_PROCESSES];
uint32_t current_pid = 0;
uint32_t process_count = 0;
#else
static pcb_t    process_table[MAX_PROCESSES];
static uint32_t current_pid = 0;
static uint32_t process_count = 0;
#endif

/* ============================================================
 * process_init - Register kernel_main as process 0
 *
 * Must be called before create_process() and timer_init().
 * Process 0 uses the bootloader's original stack (ESP=0x90000),
 * so no new stack is allocated. context.esp will be filled
 * naturally when the first context_switch occurs.
 * ============================================================ */
void process_init(void) {
    int i;

    /* Zero-fill the entire process table, marking all slots as UNUSED */
    for (i = 0; i < MAX_PROCESSES; i++) {
        process_table[i].pid = 0;
        process_table[i].state = PROCESS_UNUSED;
        process_table[i].context.eax = 0;
        process_table[i].context.ebx = 0;
        process_table[i].context.ecx = 0;
        process_table[i].context.edx = 0;
        process_table[i].context.esi = 0;
        process_table[i].context.edi = 0;
        process_table[i].context.ebp = 0;
        process_table[i].context.esp = 0;
        process_table[i].context.eip = 0;
        process_table[i].context.eflags = 0;
        process_table[i].kernel_stack_base = 0;
        process_table[i].kernel_stack_size = 0;
        process_table[i].page_directory = 0;
    }

    /* Register kernel_main as process 0 */
    process_table[0].pid = 0;
    process_table[0].state = PROCESS_RUNNING;
    process_table[0].kernel_stack_base = 0;  /* Uses original bootloader stack */
    process_table[0].kernel_stack_size = 0;
    process_table[0].page_directory = 0;     /* Shared kernel page directory */

    current_pid = 0;
    process_count = 1;
}

/* ============================================================
 * create_process - Create a new kernel thread
 *
 * Allocates a PCB slot and 4KB kernel stack, initializes the stack
 * layout to simulate a previous context_switch suspension, and sets
 * all PCB fields.
 *
 * Parameters:
 *   entry_point - Function pointer to the new process's entry point
 *
 * Returns:
 *   >= 0: PID (slot index) on success
 *   -1:   Failure (process table full or memory allocation failed)
 * ============================================================ */
int create_process(void (*entry_point)(void)) {
    int slot = -1;
    int i;

    /* 1. Search for first UNUSED slot in process_table[0..15] */
    for (i = 0; i < MAX_PROCESSES; i++) {
        if (process_table[i].state == PROCESS_UNUSED) {
            slot = i;
            break;
        }
    }
    if (slot == -1) return -1;  /* Process table full */

    /* 2. Allocate 4KB kernel stack */
    void* stack = kmalloc(KERNEL_STACK_SIZE);
    if (stack == (void*)0) return -1;  /* Allocation failed, don't modify process_table */

    /* 3. Initialize stack layout - simulate context_switch suspension
     *
     * Stack grows downward (high address to low address):
     *   stack_top[-1] = entry_point  (ret will pop this as EIP)
     *   stack_top[-2] = 0            (initial EBX)
     *   stack_top[-3] = 0            (initial ESI)
     *   stack_top[-4] = 0            (initial EDI)
     *   stack_top[-5] = 0            (initial EBP)
     *   ← ESP points here (stack_top - 5)
     */
    uint32_t* stack_top = (uint32_t*)((char*)stack + KERNEL_STACK_SIZE);

    stack_top[-1] = (uint32_t)(uintptr_t)entry_point;  /* Return address for ret */
    stack_top[-2] = 0;  /* Initial EBX */
    stack_top[-3] = 0;  /* Initial ESI */
    stack_top[-4] = 0;  /* Initial EDI */
    stack_top[-5] = 0;  /* Initial EBP */

    /* 4. Set PCB fields */
    process_table[slot].pid = (uint32_t)slot;
    process_table[slot].state = PROCESS_READY;
    process_table[slot].context.esp = (uint32_t)(uintptr_t)(stack_top - 5);
    process_table[slot].kernel_stack_base = (uint32_t)(uintptr_t)stack;
    process_table[slot].kernel_stack_size = KERNEL_STACK_SIZE;
    process_table[slot].page_directory = 0;  /* Shared kernel page directory */

    /* 5. Increment process_count and return PID */
    process_count++;
    return slot;
}

/* ============================================================
 * schedule - Round-Robin scheduler
 *
 * Scans the process table starting from (current_pid + 1) % 16,
 * wrapping around circularly, to find the next READY process.
 * If found, performs a context switch. If no other READY process
 * exists, returns without action (current process continues).
 *
 * Safe to call from interrupt context — does not enable interrupts
 * internally.
 * ============================================================ */
void schedule(void) {
    uint32_t i, next_pid;
    pcb_t* old_proc;
    pcb_t* new_proc;

    /* Quick exit: only 0 or 1 process, no scheduling needed */
    if (process_count <= 1) return;

    /* Circular scan from (current_pid+1) % MAX_PROCESSES,
     * checking up to MAX_PROCESSES-1 other slots */
    for (i = 1; i < MAX_PROCESSES; i++) {
        next_pid = (current_pid + i) % MAX_PROCESSES;
        if (process_table[next_pid].state == PROCESS_READY) {
            /* Found a READY process — perform the switch */
            old_proc = &process_table[current_pid];
            new_proc = &process_table[next_pid];

            old_proc->state = PROCESS_READY;
            new_proc->state = PROCESS_RUNNING;
            current_pid = next_pid;

            context_switch(&old_proc->context.esp,
                           new_proc->context.esp);
            return;
        }
    }
    /* No other READY process found, current process continues */
}

/* ============================================================
 * Mock context_switch (TESTING mode only)
 *
 * Records the call parameters without actually switching stacks.
 * Sets *old_esp_ptr to 0xDEADBEEF to simulate saving the ESP.
 * ============================================================ */
#ifdef TESTING
int      mock_context_switch_called = 0;
uint32_t mock_old_esp_ptr_value = 0;
uint32_t mock_new_esp_value = 0;

void context_switch(uint32_t* old_esp_ptr, uint32_t new_esp) {
    mock_context_switch_called = 1;
    mock_old_esp_ptr_value = (uint32_t)(uintptr_t)old_esp_ptr;
    mock_new_esp_value = new_esp;
    /* Simulate saving current ESP with a sentinel value */
    *old_esp_ptr = 0xDEADBEEF;
}
#endif
