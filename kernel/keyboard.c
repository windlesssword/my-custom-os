#include "keyboard.h"
#include "types.h"
#include "ports.h"
#include "pic.h"

/* Forward declarations of functions from kernel.c */
void put_char(char c, uint8_t color);

/* External cursor position variables from kernel.c */
extern int cursor_row;
extern int cursor_col;

/* VGA constants (must match kernel.c) */
#define VGA_WIDTH  80

#ifdef TESTING
extern uint16_t mock_vga_buffer[];
#define VGA_BUFFER mock_vga_buffer
#else
#define VGA_BUFFER ((uint16_t*)0xB8000)
#endif

/*
 * US QWERTY keyboard scancode to ASCII lookup table (Set 1).
 * Index = scancode (0x00 - 0x7F), value = ASCII character.
 * Unmapped keys (Ctrl, Alt, Shift, function keys, etc.) are set to 0.
 */
static const char scancode_to_ascii[128] = {
    0,    0,    '1',  '2',  '3',  '4',  '5',  '6',   /* 0x00 - 0x07 */
    '7',  '8',  '9',  '0',  '-',  '=',  0,    0,     /* 0x08 - 0x0F */
    'q',  'w',  'e',  'r',  't',  'y',  'u',  'i',   /* 0x10 - 0x17 */
    'o',  'p',  '[',  ']',  '\n', 0,    'a',  's',   /* 0x18 - 0x1F */
    'd',  'f',  'g',  'h',  'j',  'k',  'l',  ';',   /* 0x20 - 0x27 */
    '\'', '`',  0,    '\\', 'z',  'x',  'c',  'v',   /* 0x28 - 0x2F */
    'b',  'n',  'm',  ',',  '.',  '/',  0,    '*',   /* 0x30 - 0x37 */
    0,    ' ',  0,    0,    0,    0,    0,    0,     /* 0x38 - 0x3F */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x40 - 0x47 */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x48 - 0x4F */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x50 - 0x57 */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x58 - 0x5F */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x60 - 0x67 */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x68 - 0x6F */
    0,    0,    0,    0,    0,    0,    0,    0,     /* 0x70 - 0x77 */
    0,    0,    0,    0,    0,    0,    0,    0      /* 0x78 - 0x7F */
};

/*
 * irq_handler_1 - IRQ1 (keyboard) interrupt handler.
 * Called from the IRQ assembly stub in isr.asm.
 *
 * Flow:
 * 1. Read scancode from port 0x60
 * 2. If bit 7 set (>= 0x80): key release, skip to EOI
 * 3. If bit 7 clear (< 0x80): key press
 *    a. If scancode == 0x0E (backspace): handle backspace
 *    b. Else: lookup ASCII from table
 *       - If ASCII != 0: call put_char(ascii, 0x07)
 *       - If ASCII == 0: unmapped key, do nothing
 * 4. Send EOI via pic_send_eoi(1)
 */
void irq_handler_1(void) {
    uint8_t scancode;
    char ascii;

    /* Step 1: Read scancode from keyboard data port */
    scancode = inb(0x60);

    /* Step 2: Check if this is a key release event (bit 7 set) */
    if (scancode & 0x80) {
        /* Key release - skip processing, just send EOI */
        pic_send_eoi(1);
        return;
    }

    /* Step 3: Key press event (bit 7 clear) */
    if (scancode == 0x0E) {
        /* Step 3a: Backspace key */
        if (cursor_col > 0) {
            /* Move cursor back by one column */
            cursor_col--;
            /* Write a space at the new cursor position to erase the character */
            int offset = cursor_row * VGA_WIDTH + cursor_col;
            VGA_BUFFER[offset] = (uint16_t)((0x07 << 8) | 0x20);
        }
    } else {
        /* Step 3b: Look up ASCII from scancode table */
        ascii = scancode_to_ascii[scancode];
        if (ascii != 0) {
            /* Mapped key - display the character */
            put_char(ascii, 0x07);
        }
        /* If ascii == 0: unmapped key, do nothing */
    }

    /* Step 4: Send End of Interrupt to PIC */
    pic_send_eoi(1);
}

/*
 * keyboard_handler - Wrapper/alias for irq_handler_1.
 * Provided for API consistency with keyboard.h declaration.
 */
void keyboard_handler(void) {
    irq_handler_1();
}

/*
 * keyboard_init - Initialize keyboard interrupt handling.
 *
 * The IRQ1 handler is already registered in idt.c's idt_init() at vector 33.
 * This function ensures the keyboard controller is ready by reading and
 * discarding any pending scancode in the buffer.
 */
void keyboard_init(void) {
    /* Flush any pending scancode from the keyboard buffer */
    inb(0x60);
}
