#ifndef KEYBOARD_H
#define KEYBOARD_H

/* Public interface */
void keyboard_init(void);
void keyboard_handler(void);

/* The actual IRQ1 handler called from isr.asm */
void irq_handler_1(void);

#endif /* KEYBOARD_H */
