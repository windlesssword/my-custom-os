#ifndef IDT_H
#define IDT_H

#include "types.h"

/* IDT entry structure - 8 bytes, packed */
struct idt_entry {
    uint16_t offset_low;    /* Handler address low 16 bits */
    uint16_t selector;      /* Code segment selector (0x08) */
    uint8_t  zero;          /* Reserved, must be 0 */
    uint8_t  type_attr;     /* Type and attributes (0x8E = 32-bit interrupt gate) */
    uint16_t offset_high;   /* Handler address high 16 bits */
} __attribute__((packed));

/* IDT descriptor structure - 6 bytes, packed */
struct idt_descriptor {
    uint16_t limit;         /* IDT size - 1 (256*8 - 1 = 2047) */
    uint32_t base;          /* IDT array base address */
} __attribute__((packed));

#define IDT_ENTRIES 256

/* Public interface */
void idt_init(void);
void idt_set_gate(uint8_t num, uint32_t handler_addr);
void idt_load(void);
void print_hex(uint32_t value);

#ifdef TESTING
/* Expose IDT array for testing */
extern struct idt_entry idt[IDT_ENTRIES];
extern struct idt_descriptor idt_desc;
/* Test-mode CR2 substitute */
extern uint32_t test_cr2_value;
#endif

#endif /* IDT_H */
