#include "pic.h"
#include "ports.h"

/*
 * pic_init - Remap the PIC to avoid conflict with CPU exceptions.
 *
 * By default, the master PIC uses vectors 0-7 and the slave PIC uses
 * vectors 8-15, which overlap with CPU exception vectors 0-31.
 * We remap master to vectors 32-39 (offset 0x20) and slave to
 * vectors 40-47 (offset 0x28).
 *
 * ICW1-ICW4 initialization sequence:
 *   ICW1 = 0x11: initialization mode, ICW4 needed
 *   ICW2 = vector offset (0x20 for master, 0x28 for slave)
 *   ICW3 = cascade configuration (master: slave on IRQ2, slave: cascade identity)
 *   ICW4 = 0x01: 8086/88 mode
 */
void pic_init(void) {
    /* ICW1: Start initialization sequence on both PICs */
    outb(PIC1_CMD, ICW1_INIT);
    outb(PIC2_CMD, ICW1_INIT);

    /* ICW2: Set vector offsets */
    outb(PIC1_DATA, 0x20);    /* Master PIC: vectors start at 32 */
    outb(PIC2_DATA, 0x28);    /* Slave PIC: vectors start at 40 */

    /* ICW3: Configure cascade */
    outb(PIC1_DATA, 0x04);    /* Master: slave is connected on IRQ2 (bit 2) */
    outb(PIC2_DATA, 0x02);    /* Slave: connected to master's IRQ2 (cascade identity = 2) */

    /* ICW4: Set 8086/88 mode */
    outb(PIC1_DATA, ICW4_8086);
    outb(PIC2_DATA, ICW4_8086);

    /* Mask all IRQs on both PICs */
    outb(PIC1_DATA, 0xFF);    /* Master: mask all IRQ0-IRQ7 */
    outb(PIC2_DATA, 0xFF);    /* Slave: mask all IRQ8-IRQ15 */

    /* Unmask IRQ1 (keyboard) on master PIC */
    pic_clear_mask(1);
}

/*
 * pic_send_eoi - Send End of Interrupt signal.
 *
 * If the IRQ came from the slave PIC (irq >= 8), we must send EOI
 * to the slave first, then to the master. For master IRQs (irq < 8),
 * we only send EOI to the master.
 */
void pic_send_eoi(uint8_t irq) {
    if (irq >= 8) {
        outb(PIC2_CMD, PIC_EOI);  /* Send EOI to slave PIC first */
    }
    outb(PIC1_CMD, PIC_EOI);      /* Always send EOI to master PIC */
}

/*
 * pic_set_mask - Mask (disable) a specific IRQ line.
 *
 * For IRQ 0-7: use master PIC data port (0x21)
 * For IRQ 8-15: use slave PIC data port (0xA1), adjust IRQ by subtracting 8
 */
void pic_set_mask(uint8_t irq) {
    uint16_t port;
    uint8_t value;

    if (irq < 8) {
        port = PIC1_DATA;
    } else {
        port = PIC2_DATA;
        irq -= 8;
    }

    value = inb(port);
    value |= (1 << irq);
    outb(port, value);
}

/*
 * pic_clear_mask - Unmask (enable) a specific IRQ line.
 *
 * For IRQ 0-7: use master PIC data port (0x21)
 * For IRQ 8-15: use slave PIC data port (0xA1), adjust IRQ by subtracting 8
 */
void pic_clear_mask(uint8_t irq) {
    uint16_t port;
    uint8_t value;

    if (irq < 8) {
        port = PIC1_DATA;
    } else {
        port = PIC2_DATA;
        irq -= 8;
    }

    value = inb(port);
    value &= ~(1 << irq);
    outb(port, value);
}
