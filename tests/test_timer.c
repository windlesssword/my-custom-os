/**
 * Unit Tests for Timer (PIT) - timer_init() and irq_handler_0()
 *
 * Verifies that:
 *   - timer_init() resets timer_ticks to 0
 *   - irq_handler_0() increments timer_ticks by 1 each call
 *   - Multiple irq_handler_0() calls increment timer_ticks correctly
 *
 * Compiled with -DTESTING so that:
 *   - PIT/PIC I/O operations are no-ops (outb goes to mock log)
 *   - context_switch is a mock (records calls, doesn't switch stacks)
 *   - timer_ticks is extern-visible
 *   - process_table, current_pid, process_count are extern-visible
 *
 * Validates: Requirements 7.1, 7.2, 7.3, 7.4, 7.5
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "../kernel/timer.h"
#include "../kernel/process.h"
#include "../kernel/kheap.h"
#include "../kernel/pmm.h"
#include "../kernel/paging.h"
#include "../kernel/idt.h"

/* irq_handler_0 is defined in timer.c but not declared in timer.h */
extern void irq_handler_0(void);

/*
 * Stub definitions for ISR/IRQ assembly symbols referenced by idt_init().
 * In TESTING mode on the host machine, idt_init() is never called by our
 * tests, but the linker still needs these symbols to be defined.
 */
void isr0(void)  {}
void isr6(void)  {}
void isr8(void)  {}
void isr13(void) {}
void isr14(void) {}
void irq0(void)  {}
void irq1(void)  {}

/* ============================================================
 * Helper: Initialize memory and process subsystems for tests
 * ============================================================ */
static void init_all(void) {
    pmm_init();
    paging_init();
    kheap_init();
    process_init();
}

/* ============================================================
 * Test 1: test_timer_ticks_initial
 *
 * After timer_init(), timer_ticks should be 0.
 *
 * Validates: Requirements 2.8, 7.1
 * ============================================================ */
static int test_timer_ticks_initial(void) {
    init_all();

    /* Set timer_ticks to a non-zero value to ensure timer_init resets it */
    timer_ticks = 42;

    timer_init();

    if (timer_ticks != 0) {
        fprintf(stderr, "FAIL test_timer_ticks_initial: timer_ticks=%u after timer_init(), expected 0\n",
                timer_ticks);
        return 0;
    }

    printf("  PASS: timer_ticks == 0 after timer_init()\n");
    return 1;
}

/* ============================================================
 * Test 2: test_irq_handler_0_increments_ticks
 *
 * Call irq_handler_0() once, verify timer_ticks == 1.
 *
 * Validates: Requirements 2.8, 7.1
 * ============================================================ */
static int test_irq_handler_0_increments_ticks(void) {
    init_all();
    timer_init();

    irq_handler_0();

    if (timer_ticks != 1) {
        fprintf(stderr, "FAIL test_irq_handler_0_increments_ticks: timer_ticks=%u, expected 1\n",
                timer_ticks);
        return 0;
    }

    printf("  PASS: timer_ticks == 1 after one irq_handler_0() call\n");
    return 1;
}

/* ============================================================
 * Test 3: test_irq_handler_0_multiple
 *
 * Call irq_handler_0() N times, verify timer_ticks == N.
 *
 * Validates: Requirements 2.8, 7.1
 * ============================================================ */
static int test_irq_handler_0_multiple(void) {
    init_all();
    timer_init();

    int N = 100;
    int i;
    for (i = 0; i < N; i++) {
        irq_handler_0();
    }

    if (timer_ticks != (uint32_t)N) {
        fprintf(stderr, "FAIL test_irq_handler_0_multiple: timer_ticks=%u after %d calls, expected %d\n",
                timer_ticks, N, N);
        return 0;
    }

    printf("  PASS: timer_ticks == %d after %d irq_handler_0() calls\n", N, N);
    return 1;
}

/* ============================================================
 * Main: run all timer unit tests
 * ============================================================ */
int main(void) {
    printf("=== Timer Unit Tests ===\n\n");
    printf("  Validates: Requirements 2.8, 7.1, 7.2, 7.3, 7.4, 7.5\n\n");

    int failures = 0;

    printf("--- Test 1: timer_ticks initial value after timer_init() ---\n");
    if (!test_timer_ticks_initial()) failures++;
    printf("\n");

    printf("--- Test 2: irq_handler_0 increments ticks ---\n");
    if (!test_irq_handler_0_increments_ticks()) failures++;
    printf("\n");

    printf("--- Test 3: irq_handler_0 multiple calls ---\n");
    if (!test_irq_handler_0_multiple()) failures++;
    printf("\n");

    if (failures == 0) {
        printf("=== All timer tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d timer test(s) FAILED! ===\n", failures);
        return 1;
    }
}
