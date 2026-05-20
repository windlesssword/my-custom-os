#ifndef PIC_H
#define PIC_H

#include "types.h"

/* PIC I/O port addresses */
#define PIC1_CMD   0x20    /* Master PIC command port */
#define PIC1_DATA  0x21    /* Master PIC data port */
#define PIC2_CMD   0xA0    /* Slave PIC command port */
#define PIC2_DATA  0xA1    /* Slave PIC data port */

/* PIC commands */
#define PIC_EOI    0x20    /* End of Interrupt command */

/* ICW (Initialization Command Words) */
#define ICW1_INIT  0x11    /* ICW1: initialization mode, ICW4 needed */
#define ICW4_8086  0x01    /* ICW4: 8086/88 mode */

/* Function declarations */
void pic_init(void);                    /* Remap PIC: master offset 0x20, slave offset 0x28 */
void pic_send_eoi(uint8_t irq);         /* Send End of Interrupt for given IRQ */
void pic_set_mask(uint8_t irq);         /* Mask (disable) a specific IRQ line */
void pic_clear_mask(uint8_t irq);       /* Unmask (enable) a specific IRQ line */

#endif /* PIC_H */
