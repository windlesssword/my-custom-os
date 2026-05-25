#include "idt.h"

/* Forward declaration of print_string from kernel.c */
void print_string(const char* str, uint8_t color);

/* Forward declaration of put_char from kernel.c */
void put_char(char c, uint8_t color);

/* Test-mode CR2 substitute */
#ifdef TESTING
uint32_t test_cr2_value = 0;
#endif

/* External ISR assembly stubs (defined in isr.asm) */
extern void isr0(void);
extern void isr6(void);
extern void isr8(void);
extern void isr13(void);
extern void isr14(void);

/* External IRQ assembly stub (defined in isr.asm) */
extern void irq1(void);

/* IDT array - 256 entries */
struct idt_entry idt[IDT_ENTRIES];

/* IDT descriptor for LIDT instruction */
struct idt_descriptor idt_desc;

/*
 * isr_default_handler - Default interrupt handler that does nothing.
 * The actual IRET is handled by the ISR assembly stubs.
 * This C function simply returns; for vectors without assembly stubs,
 * this serves as a placeholder.
 */
static void isr_default_handler(void) {
    /* Do nothing - just return */
}

/*
 * Exception handler functions - called from ISR assembly stubs.
 * Each displays the exception name and halts the CPU.
 * These must NOT be static - they need to be visible to the assembly stubs.
 */

/* Vector 0: Division by Zero */
void isr_handler_0(void) {
    print_string("EXCEPTION: Division by Zero", 0x0C);
#ifndef TESTING
    __asm__ volatile("cli");
    __asm__ volatile("hlt");
#endif
}

/* Vector 6: Invalid Opcode */
void isr_handler_6(void) {
    print_string("EXCEPTION: Invalid Opcode", 0x0C);
#ifndef TESTING
    __asm__ volatile("cli");
    __asm__ volatile("hlt");
#endif
}

/* Vector 8: Double Fault */
void isr_handler_8(void) {
    print_string("EXCEPTION: Double Fault", 0x0C);
#ifndef TESTING
    __asm__ volatile("cli");
    __asm__ volatile("hlt");
#endif
}

/* Vector 13: General Protection Fault */
void isr_handler_13(void) {
    print_string("EXCEPTION: General Protection Fault", 0x0C);
#ifndef TESTING
    __asm__ volatile("cli");
    __asm__ volatile("hlt");
#endif
}

/* Vector 14: Page Fault */
void isr_handler_14(uint32_t error_code) {
    uint32_t faulting_addr;
    const char* reason;

    /* Read the faulting address from CR2 */
#ifndef TESTING
    __asm__ volatile("mov %%cr2, %0" : "=r"(faulting_addr));
#else
    faulting_addr = test_cr2_value;
#endif

    /* Print "PAGE FAULT at " in red */
    print_string("PAGE FAULT at ", 0x0C);

    /* Print the faulting address in hex */
    print_hex(faulting_addr);

    /* Print newline */
    put_char('\n', 0x0C);

    /* Decode error_code bits 0-1 to select reason string */
    switch (error_code & 0x03) {
        case 0x00:
            reason = "read non-present page";
            break;
        case 0x01:
            reason = "read protection violation";
            break;
        case 0x02:
            reason = "write non-present page";
            break;
        case 0x03:
            reason = "write protection violation";
            break;
        default:
            reason = "unknown";
            break;
    }

    /* Print the reason string in red */
    print_string(reason, 0x0C);

    /* Halt the CPU (unrecoverable kernel page fault) */
#ifndef TESTING
    __asm__ volatile("cli");
    __asm__ volatile("hlt");
#endif
}

/*
 * print_hex - Print a 32-bit value as a hexadecimal string.
 * Output format: "0x" followed by 8 uppercase hex digits, zero-padded.
 * Uses put_char for output with color 0x0C (red, matching page fault context).
 */
void print_hex(uint32_t value) {
    const char hex_chars[] = "0123456789ABCDEF";
    int i;

    /* Print "0x" prefix */
    put_char('0', 0x0C);
    put_char('x', 0x0C);

    /* Print 8 hex digits, MSB first */
    for (i = 0; i < 8; i++) {
        put_char(hex_chars[(value >> (28 - i * 4)) & 0xF], 0x0C);
    }
}

/*
 * idt_set_gate - Fill in one IDT entry with the given handler address.
 *
 * Parameters:
 *   num          - Interrupt vector number (0-255)
 *   handler_addr - 32-bit address of the handler function
 *
 * Sets:
 *   offset_low  = lower 16 bits of handler address
 *   offset_high = upper 16 bits of handler address
 *   selector    = 0x08 (kernel code segment in GDT)
 *   zero        = 0 (reserved)
 *   type_attr   = 0x8E (present, ring 0, 32-bit interrupt gate)
 */
void idt_set_gate(uint8_t num, uint32_t handler_addr) {
    idt[num].offset_low  = (uint16_t)(handler_addr & 0xFFFF);
    idt[num].offset_high = (uint16_t)((handler_addr >> 16) & 0xFFFF);
    idt[num].selector    = 0x08;
    idt[num].zero        = 0;
    idt[num].type_attr   = 0x8E;
}

/*
 * idt_init - Initialize the IDT with default handlers for all 256 vectors,
 * then register specific exception handlers and IRQ stubs.
 */
void idt_init(void) {
    int i;
    uint32_t default_handler_addr = (uint32_t)isr_default_handler;

    /* Register default handler for all 256 vectors */
    for (i = 0; i < IDT_ENTRIES; i++) {
        idt_set_gate((uint8_t)i, default_handler_addr);
    }

    /* Register specific exception handlers (ISR assembly stubs) */
    idt_set_gate(0,  (uint32_t)isr0);   /* Division by Zero */
    idt_set_gate(6,  (uint32_t)isr6);   /* Invalid Opcode */
    idt_set_gate(8,  (uint32_t)isr8);   /* Double Fault */
    idt_set_gate(13, (uint32_t)isr13);  /* General Protection Fault */
    idt_set_gate(14, (uint32_t)isr14);  /* Page Fault */

    /* Register IRQ1 (keyboard) at vector 33 (32 + 1) */
    idt_set_gate(33, (uint32_t)irq1);

    /* Set up the IDT descriptor */
    idt_desc.limit = (uint16_t)(sizeof(struct idt_entry) * IDT_ENTRIES - 1);
    idt_desc.base  = (uint32_t)&idt;

    /* Load the IDT */
    idt_load();
}

/*
 * idt_load - Load the IDT descriptor into the CPU using the LIDT instruction.
 * In TESTING mode, this is a no-op to avoid executing privileged instructions
 * on the host machine.
 */
void idt_load(void) {
#ifndef TESTING
    __asm__ volatile("lidt (%0)" : : "r"(&idt_desc));
#endif
}
