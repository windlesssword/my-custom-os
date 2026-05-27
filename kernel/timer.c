/**
 * kernel/timer.c - PIT Timer and IRQ0 handler
 *
 * Configures the Programmable Interval Timer (PIT) to fire at 100Hz,
 * providing the heartbeat for preemptive multitasking. The IRQ0 handler
 * increments the system tick counter, acknowledges the interrupt, and
 * invokes the round-robin scheduler.
 */

#include "timer.h"
#include "process.h"
#include "pic.h"
#include "ports.h"

/* Assembly IRQ0 stub defined in isr.asm (used by integration task 7.1) */
extern void irq0(void);

/* Global tick counter — incremented on every timer interrupt (100Hz) */
uint32_t timer_ticks = 0;

/**
 * irq_handler_0 - Timer interrupt handler (IRQ0, vector 32)
 *
 * Called by the irq0 assembly stub in isr.asm via pushad/call/popad/iret.
 * Increments the tick counter, sends EOI before scheduling (so the PIC
 * isn't blocked during a potential context switch), then calls schedule()
 * to potentially switch to another ready process.
 */
void irq_handler_0(void) {
    timer_ticks++;
    pic_send_eoi(0);
    schedule();
}

/**
 * timer_init - Initialize the PIT and enable timer interrupts
 *
 * Programs PIT Channel 0 in Mode 3 (square wave) at 100Hz.
 * Unmasks IRQ0 on the PIC so timer interrupts reach the CPU.
 * Resets the tick counter to zero.
 *
 * Note: IDT vector 32 registration (idt_set_gate) is deferred to the
 * integration task when the irq0 assembly stub exists.
 */
void timer_init(void) {
#ifndef TESTING
    /* Program PIT: Channel 0, Mode 3, 16-bit counter */
    outb(PIT_COMMAND, PIT_CMD_BYTE);
    outb(PIT_CHANNEL0_DATA, (uint8_t)(PIT_DIVISOR & 0xFF));
    outb(PIT_CHANNEL0_DATA, (uint8_t)(PIT_DIVISOR >> 8));

    /* Unmask IRQ0 on the master PIC */
    pic_clear_mask(0);
#endif

    /* Reset tick counter */
    timer_ticks = 0;
}
