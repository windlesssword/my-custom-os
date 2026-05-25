/**
 * Property-Based Tests for print_hex
 *
 * Feature: memory-management, Property 9: print_hex Formatting Correctness
 *
 * For any uint32_t value V, print_hex(V) SHALL output exactly 10 characters:
 * "0x" followed by 8 uppercase hex digits representing V (zero-padded).
 * Each digit at position i (0-indexed from MSB) SHALL equal
 * "0123456789ABCDEF"[(V >> (28 - i*4)) & 0xF].
 *
 * Validates: Requirements 4.5
 *
 * Approach:
 *   Compiled with -DTESTING so put_char writes to mock_vga_buffer instead of
 *   0xB8000. After calling print_hex(value) we read back the 10 characters
 *   from mock_vga_buffer and verify format and content.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <theft.h>

/* Kernel headers */
#include "../kernel/idt.h"
#include "../kernel/types.h"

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
void irq1(void)  {}

/* VGA buffer dimensions (must match kernel.c) */
#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_CELLS  (VGA_WIDTH * VGA_HEIGHT)

/* mock_vga_buffer is defined in kernel.c (compiled with -DTESTING) */
extern uint16_t mock_vga_buffer[VGA_WIDTH * VGA_HEIGHT];

/* cursor_row / cursor_col are also in kernel.c */
extern int cursor_row;
extern int cursor_col;

/* -----------------------------------------------------------------------
 * Helper: reset the VGA buffer and cursor before each trial.
 * ----------------------------------------------------------------------- */
static void reset_vga(void) {
    memset(mock_vga_buffer, 0, sizeof(uint16_t) * VGA_CELLS);
    cursor_row = 0;
    cursor_col = 0;
}

/* -----------------------------------------------------------------------
 * Helper: read back exactly `n` characters written to mock_vga_buffer
 * starting from cell 0, extracting the ASCII byte from each VGA cell.
 * Returns the number of non-zero cells read (up to n).
 * ----------------------------------------------------------------------- */
static int read_vga_chars(char *out, int n) {
    int count = 0;
    for (int i = 0; i < VGA_CELLS && count < n; i++) {
        char c = (char)(mock_vga_buffer[i] & 0xFF);
        if (c == '\0') break;
        out[count++] = c;
    }
    out[count] = '\0';
    return count;
}

/* -----------------------------------------------------------------------
 * Helper: verify that print_hex(value) produced exactly 10 correct chars.
 * Returns 1 on success, 0 on failure (with diagnostic to stderr).
 * ----------------------------------------------------------------------- */
static int check_print_hex(uint32_t value) {
    static const char hex_chars[] = "0123456789ABCDEF";

    /* Read back the characters written to the VGA buffer */
    char buf[16];
    int n = read_vga_chars(buf, 15);

    /* Must be exactly 10 characters */
    if (n != 10) {
        fprintf(stderr,
            "FAIL: print_hex(0x%08X): expected 10 chars, got %d: \"%s\"\n",
            value, n, buf);
        return 0;
    }

    /* First two chars must be '0' and 'x' */
    if (buf[0] != '0' || buf[1] != 'x') {
        fprintf(stderr,
            "FAIL: print_hex(0x%08X): expected \"0x\" prefix, got \"%c%c\"\n",
            value, buf[0], buf[1]);
        return 0;
    }

    /* Each of the 8 hex digits must match the expected nibble */
    for (int i = 0; i < 8; i++) {
        char expected = hex_chars[(value >> (28 - i * 4)) & 0xF];
        if (buf[2 + i] != expected) {
            fprintf(stderr,
                "FAIL: print_hex(0x%08X): digit[%d] expected '%c', got '%c' (full: \"%s\")\n",
                value, i, expected, buf[2 + i], buf);
            return 0;
        }
    }

    return 1;
}

/* -----------------------------------------------------------------------
 * Property 9 test instance: a random uint32_t value
 * ----------------------------------------------------------------------- */
struct hex_value_instance {
    uint32_t value;
};

static enum theft_alloc_res
hex_value_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct hex_value_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Generate a full 32-bit random value */
    inst->value = (uint32_t)theft_random_bits(t, 32);

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void hex_value_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void hex_value_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct hex_value_instance *inst = instance;
    fprintf(f, "{ value=0x%08X }", inst->value);
}

static struct theft_type_info hex_value_type_info = {
    .alloc = hex_value_alloc,
    .free  = hex_value_free,
    .print = hex_value_print,
};

/**
 * Property function: print_hex(V) outputs exactly 10 characters with the
 * correct "0x" prefix and 8 uppercase zero-padded hex digits.
 *
 * **Validates: Requirements 4.5**
 */
static enum theft_trial_res
prop_print_hex_formatting(struct theft *t, void *arg1) {
    (void)t;
    struct hex_value_instance *inst = (struct hex_value_instance *)arg1;
    uint32_t v = inst->value;

    /* Reset VGA state before each trial */
    reset_vga();

    /* Call print_hex */
    print_hex(v);

    /* Verify the output */
    if (!check_print_hex(v)) {
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* -----------------------------------------------------------------------
 * Deterministic spot-checks: boundary and representative values
 * ----------------------------------------------------------------------- */
static int test_spot_checks(void) {
    printf("  Spot checks: boundary and representative values...\n");

    struct {
        uint32_t value;
        const char *expected;
    } cases[] = {
        { 0x00000000, "0x00000000" },
        { 0xFFFFFFFF, "0xFFFFFFFF" },
        { 0xDEADBEEF, "0xDEADBEEF" },
        { 0x0000000F, "0x0000000F" },
        { 0xF0000000, "0xF0000000" },
        { 0x12345678, "0x12345678" },
        { 0xABCDEF01, "0xABCDEF01" },
        { 0x00000001, "0x00000001" },
    };

    int failures = 0;
    int n = (int)(sizeof(cases) / sizeof(cases[0]));

    for (int i = 0; i < n; i++) {
        reset_vga();
        print_hex(cases[i].value);

        char buf[16];
        read_vga_chars(buf, 15);

        if (strcmp(buf, cases[i].expected) != 0) {
            fprintf(stderr,
                "  FAIL: print_hex(0x%08X): expected \"%s\", got \"%s\"\n",
                cases[i].value, cases[i].expected, buf);
            failures++;
        } else {
            printf("  PASSED: print_hex(0x%08X) → \"%s\"\n",
                   cases[i].value, buf);
        }
    }

    return failures;
}

/* -----------------------------------------------------------------------
 * Main
 * ----------------------------------------------------------------------- */
int main(void) {
    printf("=== print_hex Property Tests ===\n\n");

    int failures = 0;

    /* Property 9: print_hex Formatting Correctness */
    printf("Property 9: print_hex Formatting Correctness\n");
    printf("  Validates: Requirements 4.5\n\n");

    /* Part A: Deterministic spot checks */
    failures += test_spot_checks();

    /* Part B: Property-based random trials using theft */
    printf("\n  Running 200 random trials...\n");

    enum theft_run_res res9 = theft_run(&(struct theft_run_config){
        .name    = "prop_print_hex_formatting",
        .prop1   = prop_print_hex_formatting,
        .type_info = { &hex_value_type_info },
        .trials  = 200,
        .hooks   = {
            .trial_post    = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res9 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 random trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", (int)res9);
        failures++;
    }

    printf("\n");
    if (failures == 0) {
        printf("=== All print_hex property tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d print_hex property test(s) FAILED! ===\n", failures);
        return 1;
    }
}
