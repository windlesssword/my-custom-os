#include "types.h"
#include "idt.h"
#include "pic.h"
#include "keyboard.h"
#include "pmm.h"
#include "paging.h"
#include "kheap.h"
#include "process.h"
#include "timer.h"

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
void print_dec(uint32_t value);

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

/*
 * print_dec - Print an unsigned 32-bit integer in decimal using put_char.
 * Uses color 0x07 (light grey on black) for all digits.
 * Handles the special case of zero explicitly.
 */
void print_dec(uint32_t value) {
    if (value == 0) { put_char('0', 0x07); return; }
    char buf[10];
    int i = 0;
    while (value > 0) { buf[i++] = '0' + (value % 10); value /= 10; }
    while (i > 0) { put_char(buf[--i], 0x07); }
}

#ifndef TESTING

/* Assembly IRQ0 stub defined in isr.asm */
extern void irq0(void);

/*
 * process_a - Test process that repeatedly prints 'A' with a busy-wait delay.
 * Demonstrates multitasking by interleaving output with process_b.
 */
static void process_a(void) {
    __asm__ volatile("sti");  /* 新进程首次运行时中断是禁用的，需要手动启用 */
    while (1) {
        print_string("A", 0x0E);  /* Yellow 'A' */
        volatile int i;
        for (i = 0; i < 500000; i++) { }
    }
}

/*
 * process_b - Test process that repeatedly prints 'B' with a busy-wait delay.
 * Demonstrates multitasking by interleaving output with process_a.
 */
static void process_b(void) {
    __asm__ volatile("sti");  /* 新进程首次运行时中断是禁用的，需要手动启用 */
    while (1) {
        print_string("B", 0x0B);  /* Cyan 'B' */
        volatile int i;
        for (i = 0; i < 500000; i++) { }
    }
}

/*
 * kernel_main - Entry point for the kernel.
 * Called by kernel_entry.asm after the bootloader transfers control.
 * Initializes all subsystems and enters the main loop.
 */
void kernel_main(void) {
    clear_screen();
    print_string("Welcome to CustomOS!\n", 0x0A);

    /* Phase 3: Memory Management */
    pmm_init();
    paging_init();
    kheap_init();

    /* Diagnostic output */
    print_string("PMM: ", 0x07);
    print_dec(pmm_get_free_frame_count());
    print_string(" free frames\n", 0x07);
    print_string("Heap: ", 0x07);
    print_dec(kheap_get_free_total() / 1024);
    print_string(" KB free\n", 0x07);

    /* Self-test: allocate 64 bytes, write 0xAA, read back, free */
    void* test_ptr = kmalloc(64);
    if (test_ptr) {
        *((uint8_t*)test_ptr) = 0xAA;
        if (*((uint8_t*)test_ptr) == 0xAA) {
            kfree(test_ptr);
            print_string("Memory test passed!\n", 0x0A);
        }
    } else {
        print_string("MEMORY INIT FAILED: Heap\n", 0x0C);
        __asm__ volatile("cli");
        __asm__ volatile("hlt");
    }

    /* Phase 2: Interrupts */
    idt_init();
    pic_init();
    keyboard_init();

    /* Phase 4: Process Management */
    process_init();

    /* Create two test processes to demonstrate multitasking */
    create_process(process_a);
    create_process(process_b);

    /* Start PIT timer — must be AFTER process creation so schedule() has processes */
    timer_init();

    /* Register IRQ0 handler in IDT (vector 32) */
    idt_set_gate(32, (uint32_t)irq0);

    /* Enable interrupts — timer will now trigger preemptive scheduling */
    __asm__ volatile("sti");

    /* Process 0 idle loop: halt CPU until next interrupt */
    while (1) {
        __asm__ volatile("hlt");
    }
}
#endif
