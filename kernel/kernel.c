#include "types.h"
#include "idt.h"
#include "pic.h"
#include "keyboard.h"

/* VGA Text Mode constants */
#define VGA_WIDTH  80
#define VGA_HEIGHT 25

#ifdef TESTING
/* Mock VGA buffer for testing on host machine */
uint16_t mock_vga_buffer[VGA_WIDTH * VGA_HEIGHT];
#define VGA_BUFFER mock_vga_buffer
#else
/* Real VGA text mode buffer at physical address 0xB8000 */
#define VGA_BUFFER ((uint16_t*)0xB8000)
#endif

/* Global cursor position (non-static for access from other modules like keyboard.c) */
int cursor_row = 0;
int cursor_col = 0;

/* Forward declarations */
void clear_screen(void);
void put_char(char c, uint8_t color);
void print_string(const char* str, uint8_t color);

/*
 * clear_screen - Fill the entire VGA buffer with spaces and black-on-black color.
 * This effectively clears the screen by writing 0x0020 (space with color 0x00)
 * to all 2000 character cells.
 */
void clear_screen(void) {
    int i;
    for (i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        VGA_BUFFER[i] = (uint16_t)((0x00 << 8) | 0x20);
    }
    cursor_row = 0;
    cursor_col = 0;
}

/*
 * scroll_screen - Scroll the screen up by one row.
 * Copies rows 1-24 to rows 0-23, then clears row 24 with spaces + color 0x07.
 */
static void scroll_screen(void) {
    int i;

    /* Copy rows 1-24 to rows 0-23 */
    for (i = 0; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) {
        VGA_BUFFER[i] = VGA_BUFFER[i + VGA_WIDTH];
    }

    /* Clear the last row (row 24) with space + color 0x07 (light grey on black) */
    for (i = VGA_WIDTH * (VGA_HEIGHT - 1); i < VGA_WIDTH * VGA_HEIGHT; i++) {
        VGA_BUFFER[i] = (uint16_t)((0x07 << 8) | 0x20);
    }
}

/*
 * put_char - Write a single character to the VGA buffer at the current cursor position.
 *
 * Handles:
 * - '\n': moves cursor to beginning of next line
 * - Printable characters: writes char + color to VGA buffer, advances cursor
 * - Line wrap: when cursor_col >= 80, wraps to next line
 * - Scrolling: when cursor_row >= 25, scrolls screen up
 */
void put_char(char c, uint8_t color) {
    if (c == '\n') {
        cursor_col = 0;
        cursor_row++;
    } else {
        int offset = cursor_row * VGA_WIDTH + cursor_col;
        VGA_BUFFER[offset] = (uint16_t)((color << 8) | (uint8_t)c);
        cursor_col++;
    }

    /* Handle line wrap */
    if (cursor_col >= VGA_WIDTH) {
        cursor_col = 0;
        cursor_row++;
    }

    /* Handle scrolling when cursor goes past the last row */
    if (cursor_row >= VGA_HEIGHT) {
        scroll_screen();
        cursor_row = VGA_HEIGHT - 1;
    }
}

/*
 * print_string - Print a null-terminated string to the screen.
 * Iterates through each character and calls put_char.
 */
void print_string(const char* str, uint8_t color) {
    while (*str) {
        put_char(*str, color);
        str++;
    }
}

#ifndef TESTING
/*
 * kernel_main - Entry point for the kernel.
 * Called by kernel_entry.asm after the bootloader transfers control.
 * Initializes all subsystems and enters the main loop.
 */
void kernel_main(void) {
    clear_screen();
    print_string("Welcome to CustomOS!\n", 0x0A);

    /* Initialize interrupt descriptor table */
    idt_init();

    /* Remap PIC and configure IRQ masks */
    pic_init();

    /* Register keyboard interrupt handler */
    keyboard_init();

    /* Enable interrupts */
    __asm__ volatile("sti");

    /* Main loop: halt CPU until next interrupt */
    while (1) {
        __asm__ volatile("hlt");
    }
}
#endif
