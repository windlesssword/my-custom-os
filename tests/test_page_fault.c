/**
 * Property-Based Tests for Page Fault Handler
 *
 * Feature: memory-management, Property 8: Page Fault Diagnostic Output Correctness
 *
 * For any error_code value (uint32_t), the page fault handler SHALL produce a
 * diagnostic string containing the correct reason:
 *   - if bit 1 is set   → contains "write",              else "read"
 *   - if bit 0 is set   → contains "protection violation", else "non-present page"
 *
 * Validates: Requirements 4.3, 4.4
 *
 * Approach:
 *   Compiled with -DTESTING so isr_handler_14 uses test_cr2_value instead of
 *   real CR2, and put_char writes to mock_vga_buffer instead of 0xB8000.
 *   After calling isr_handler_14(error_code) we scan mock_vga_buffer for the
 *   expected reason string.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <theft.h>

/* Kernel headers */
#include "../kernel/idt.h"
#include "../kernel/types.h"

/* isr_handler_14 is defined in idt.c but not declared in idt.h */
void isr_handler_14(uint32_t error_code);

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

/* test_cr2_value is defined in idt.c (compiled with -DTESTING) */
/* already declared in idt.h via #ifdef TESTING */

/* -----------------------------------------------------------------------
 * Helper: extract the ASCII text written to mock_vga_buffer into a plain
 * C string.  Each VGA cell is (color << 8) | char; we only keep the char.
 * ----------------------------------------------------------------------- */
static void vga_to_string(char *out, size_t out_size) {
    size_t pos = 0;
    for (int i = 0; i < VGA_CELLS && pos + 1 < out_size; i++) {
        char c = (char)(mock_vga_buffer[i] & 0xFF);
        /* Skip null / space cells that were never written */
        if (c == '\0' || c == ' ') continue;
        out[pos++] = c;
    }
    out[pos] = '\0';
}

/* -----------------------------------------------------------------------
 * Helper: reset the VGA buffer and cursor before each trial.
 * ----------------------------------------------------------------------- */
static void reset_vga(void) {
    memset(mock_vga_buffer, 0, sizeof(uint16_t) * VGA_CELLS);
    cursor_row = 0;
    cursor_col = 0;
}

/* -----------------------------------------------------------------------
 * Helper: determine the expected reason string for a given error_code.
 * Mirrors the switch in isr_handler_14.
 * ----------------------------------------------------------------------- */
static const char *expected_reason(uint32_t error_code) {
    switch (error_code & 0x03) {
        case 0x00: return "readnon-presentpage";
        case 0x01: return "readprotectionviolation";
        case 0x02: return "writenon-presentpage";
        case 0x03: return "writeprotectionviolation";
        default:   return "unknown";
    }
}

/* -----------------------------------------------------------------------
 * Helper: check that the VGA output contains the expected substrings.
 *
 * We scan the raw VGA buffer for the expected characters in order.
 * Because put_char writes one character at a time (including spaces),
 * we build a compact string (no spaces) from the buffer and check for
 * the expected compact substrings.
 * ----------------------------------------------------------------------- */
static int check_output_contains_reason(uint32_t error_code) {
    /* Build compact string from VGA buffer */
    char vga_text[VGA_CELLS + 1];
    vga_to_string(vga_text, sizeof(vga_text));

    /* Determine expected substrings based on bits 0-1 */
    const char *expected_rw   = (error_code & 0x02) ? "write" : "read";
    const char *expected_prot = (error_code & 0x01) ? "protectionviolation" : "non-presentpage";

    /* Check that both substrings appear in the output */
    if (strstr(vga_text, expected_rw) == NULL) {
        fprintf(stderr,
            "FAIL: error_code=0x%08X: expected '%s' in VGA output, got: \"%s\"\n",
            error_code, expected_rw, vga_text);
        return 0;
    }

    if (strstr(vga_text, expected_prot) == NULL) {
        fprintf(stderr,
            "FAIL: error_code=0x%08X: expected '%s' in VGA output, got: \"%s\"\n",
            error_code, expected_prot, vga_text);
        return 0;
    }

    return 1;
}

/* -----------------------------------------------------------------------
 * Property 8 test instance: a random uint32_t error_code
 * ----------------------------------------------------------------------- */
struct error_code_instance {
    uint32_t error_code;
};

static enum theft_alloc_res
error_code_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct error_code_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Generate a full 32-bit random error_code */
    inst->error_code = (uint32_t)theft_random_bits(t, 32);

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void error_code_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void error_code_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct error_code_instance *inst = instance;
    fprintf(f, "{ error_code=0x%08X (bits[1:0]=%u) }",
            inst->error_code, inst->error_code & 0x03);
}

static struct theft_type_info error_code_type_info = {
    .alloc = error_code_alloc,
    .free  = error_code_free,
    .print = error_code_print,
};

/**
 * Property function: isr_handler_14(error_code) writes the correct reason
 * string to the VGA buffer.
 *
 * **Validates: Requirements 4.3, 4.4**
 */
static enum theft_trial_res
prop_page_fault_diagnostic_output(struct theft *t, void *arg1) {
    (void)t;
    struct error_code_instance *inst = (struct error_code_instance *)arg1;
    uint32_t ec = inst->error_code;

    /* Reset VGA state before each trial */
    reset_vga();

    /* Set a known CR2 value (any value is fine; we only check the reason) */
    test_cr2_value = 0xDEADBEEF;

    /* Call the page fault handler */
    isr_handler_14(ec);

    /* Verify the output contains the correct reason strings */
    if (!check_output_contains_reason(ec)) {
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* -----------------------------------------------------------------------
 * Deterministic exhaustive check: all 4 combinations of bits 0-1
 * ----------------------------------------------------------------------- */
static int test_all_four_combinations(void) {
    printf("  Exhaustive check: all 4 error_code bit[1:0] combinations...\n");

    uint32_t test_cases[4] = { 0x00, 0x01, 0x02, 0x03 };
    const char *expected_rw[4]   = { "read",  "read",  "write", "write" };
    const char *expected_prot[4] = { "non-presentpage", "protectionviolation",
                                     "non-presentpage", "protectionviolation" };

    int failures = 0;

    for (int i = 0; i < 4; i++) {
        reset_vga();
        test_cr2_value = 0x00001000;
        isr_handler_14(test_cases[i]);

        char vga_text[VGA_CELLS + 1];
        vga_to_string(vga_text, sizeof(vga_text));

        int ok = 1;
        if (strstr(vga_text, expected_rw[i]) == NULL) {
            fprintf(stderr,
                "  FAIL: error_code=0x%02X: expected '%s' in output, got: \"%s\"\n",
                test_cases[i], expected_rw[i], vga_text);
            ok = 0;
        }
        if (strstr(vga_text, expected_prot[i]) == NULL) {
            fprintf(stderr,
                "  FAIL: error_code=0x%02X: expected '%s' in output, got: \"%s\"\n",
                test_cases[i], expected_prot[i], vga_text);
            ok = 0;
        }
        if (ok) {
            printf("  PASSED: error_code=0x%02X → \"%s\" + \"%s\"\n",
                   test_cases[i], expected_rw[i], expected_prot[i]);
        } else {
            failures++;
        }
    }

    return failures;
}

/* -----------------------------------------------------------------------
 * Main
 * ----------------------------------------------------------------------- */
int main(void) {
    printf("=== Page Fault Handler Property Tests ===\n\n");

    int failures = 0;

    /* Property 8: Page Fault Diagnostic Output Correctness */
    printf("Property 8: Page Fault Diagnostic Output Correctness\n");
    printf("  Validates: Requirements 4.3, 4.4\n\n");

    /* Part A: Exhaustive deterministic check of all 4 bit combinations */
    failures += test_all_four_combinations();

    /* Part B: Property-based random trials using theft */
    printf("\n  Running 200 random trials...\n");

    enum theft_run_res res8 = theft_run(&(struct theft_run_config){
        .name    = "prop_page_fault_diagnostic_output",
        .prop1   = prop_page_fault_diagnostic_output,
        .type_info = { &error_code_type_info },
        .trials  = 200,
        .hooks   = {
            .trial_post    = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res8 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 random trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", (int)res8);
        failures++;
    }

    printf("\n");
    if (failures == 0) {
        printf("=== All Page Fault property tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d Page Fault property test(s) FAILED! ===\n", failures);
        return 1;
    }
}
