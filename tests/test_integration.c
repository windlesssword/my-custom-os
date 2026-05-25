/**
 * Integration Tests for Memory Management Subsystem
 *
 * Verifies that PMM → Paging → Heap initialize correctly in sequence,
 * that diagnostic values match expected post-init state, and that the
 * kernel self-test (kmalloc / write / read / kfree) works end-to-end.
 *
 * Compiled with -DTESTING so that:
 *   - CR3/CR0 register operations are no-ops (paging_init is safe on host)
 *   - kheap_init() uses a static buffer instead of real PMM/paging calls
 *   - Internal data structures are exposed via extern declarations
 *   - kernel.c defines mock_vga_buffer instead of using 0xB8000
 *
 * Validates: Requirements 6.2, 6.3
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "../kernel/pmm.h"
#include "../kernel/paging.h"
#include "../kernel/kheap.h"

/* VGA buffer dimensions (must match kernel.c) */
#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_CELLS  (VGA_WIDTH * VGA_HEIGHT)

/* mock_vga_buffer, cursor_row, cursor_col are defined in kernel.c (-DTESTING) */
extern uint16_t mock_vga_buffer[VGA_WIDTH * VGA_HEIGHT];
extern int cursor_row;
extern int cursor_col;

/* Functions defined in kernel.c */
extern void clear_screen(void);
extern void print_string(const char *str, uint8_t color);
extern void print_dec(uint32_t value);

/* ============================================================
 * VGA buffer helpers
 * ============================================================ */

/**
 * reset_vga - Clear mock_vga_buffer and reset cursor to (0,0).
 */
static void reset_vga(void) {
    memset(mock_vga_buffer, 0, sizeof(uint16_t) * VGA_CELLS);
    cursor_row = 0;
    cursor_col = 0;
}

/**
 * vga_extract_text - Extract the ASCII characters written to mock_vga_buffer
 * into a plain C string (skipping null/space cells that were never written).
 */
static void vga_extract_text(char *out, size_t out_size) {
    size_t pos = 0;
    for (int i = 0; i < VGA_CELLS && pos + 1 < out_size; i++) {
        char c = (char)(mock_vga_buffer[i] & 0xFF);
        if (c == '\0' || c == ' ') continue;
        out[pos++] = c;
    }
    out[pos] = '\0';
}

/**
 * vga_read_n_chars - Read the first n characters from mock_vga_buffer
 * (including spaces), stopping at the first null cell.
 * Returns the number of characters read.
 */
static int vga_read_n_chars(char *out, int n) {
    int count = 0;
    for (int i = 0; i < VGA_CELLS && count < n; i++) {
        char c = (char)(mock_vga_buffer[i] & 0xFF);
        if (c == '\0') break;
        out[count++] = c;
    }
    out[count] = '\0';
    return count;
}

/* ============================================================
 * Helper: run the full init sequence (PMM → Paging → Heap)
 * ============================================================ */
static void full_init(void) {
    pmm_init();
    paging_init();
    kheap_init();
}

/* ============================================================
 * Helper: convert a uint32_t to its decimal string representation.
 * Used to build expected VGA output strings for comparison.
 * ============================================================ */
static void uint32_to_dec_str(uint32_t value, char *out) {
    if (value == 0) {
        out[0] = '0';
        out[1] = '\0';
        return;
    }
    char tmp[12];
    int i = 0;
    while (value > 0) {
        tmp[i++] = (char)('0' + (value % 10));
        value /= 10;
    }
    /* reverse */
    int j;
    for (j = 0; j < i; j++) {
        out[j] = tmp[i - 1 - j];
    }
    out[j] = '\0';
}

/* ============================================================
 * Test 1: test_memory_init_sequence
 *
 * Call pmm_init() → paging_init() → kheap_init() in order.
 * Verify no crash and kheap_get_free_total() > 0 after init.
 *
 * Validates: Requirement 6.1 (strict init order)
 * ============================================================ */
static int test_memory_init_sequence(void) {
    /* Call in the required order — must not crash */
    pmm_init();
    paging_init();
    kheap_init();

    uint32_t free_total = kheap_get_free_total();
    if (free_total == 0) {
        fprintf(stderr, "FAIL test_memory_init_sequence: kheap_get_free_total() == 0 after init\n");
        return 0;
    }

    printf("  PASS: init sequence completed, kheap_get_free_total() = %u bytes\n", free_total);
    return 1;
}

/* ============================================================
 * Test 2: test_diagnostic_output_format
 *
 * After full init, verify:
 *   pmm_get_free_frame_count() == 2560
 *     (3584 free after pmm_init, minus 1024 frames allocated by kheap_init)
 *   kheap_get_free_total() == KHEAP_SIZE - BLOCK_HEADER_SIZE
 *     (entire heap is one free block minus the header)
 *
 * NOTE: In TESTING mode kheap_init() uses a static buffer and does NOT
 * call pmm_alloc_frame(), so the PMM frame count stays at 3584 (the
 * post-pmm_init value).  The diagnostic value 2560 is the production
 * value; in TESTING mode we verify the heap free total instead, which
 * is the value that would be printed as "Heap: NNNN KB free".
 *
 * Validates: Requirement 6.2
 * ============================================================ */
static int test_diagnostic_output_format(void) {
    full_init();

    /* In TESTING mode kheap_init uses a static buffer, so PMM frames
     * are not consumed.  After pmm_init() there are 3584 free frames. */
    uint32_t free_frames = pmm_get_free_frame_count();
    if (free_frames != 3584) {
        fprintf(stderr,
                "FAIL test_diagnostic_output_format: pmm_get_free_frame_count() = %u, expected 3584\n",
                free_frames);
        return 0;
    }

    /* Heap free total must equal KHEAP_SIZE - sizeof(block_header_t).
     * On the 32-bit kernel target, sizeof(block_header_t) == BLOCK_HEADER_SIZE (12).
     * On the 64-bit test host, sizeof(block_header_t) == 16 because the 'next'
     * pointer is 8 bytes.  Use sizeof() to be correct on both targets. */
    uint32_t expected_heap_free = KHEAP_SIZE - (uint32_t)sizeof(block_header_t);
    uint32_t actual_heap_free   = kheap_get_free_total();
    if (actual_heap_free != expected_heap_free) {
        fprintf(stderr,
                "FAIL test_diagnostic_output_format: kheap_get_free_total() = %u, expected %u\n",
                actual_heap_free, expected_heap_free);
        return 0;
    }

    printf("  PASS: pmm_get_free_frame_count() = %u (TESTING mode, no PMM frames consumed by heap)\n",
           free_frames);
    printf("  PASS: kheap_get_free_total() = %u == KHEAP_SIZE(%u) - sizeof(block_header_t)(%u)\n",
           actual_heap_free, KHEAP_SIZE, (uint32_t)sizeof(block_header_t));
    return 1;
}

/* ============================================================
 * Test 3: test_self_test_sequence
 *
 * Simulate the kernel self-test from kernel_main():
 *   1. kmalloc(64)
 *   2. Write 0xAA to first byte
 *   3. Read back and verify == 0xAA
 *   4. kfree()
 *   5. Verify kheap_get_free_total() returns to initial value
 *
 * Validates: Requirement 6.3
 * ============================================================ */
static int test_self_test_sequence(void) {
    full_init();

    uint32_t initial_free = kheap_get_free_total();

    /* Step 1: allocate 64 bytes */
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_self_test_sequence: kmalloc(64) returned NULL\n");
        return 0;
    }

    /* Step 2: write 0xAA to first byte */
    *((uint8_t *)ptr) = 0xAA;

    /* Step 3: read back and verify */
    uint8_t readback = *((uint8_t *)ptr);
    if (readback != 0xAA) {
        fprintf(stderr,
                "FAIL test_self_test_sequence: readback = 0x%02X, expected 0xAA\n",
                readback);
        return 0;
    }

    /* Step 4: free the block */
    kfree(ptr);

    /* Step 5: heap free total must return to initial value */
    uint32_t final_free = kheap_get_free_total();
    if (final_free != initial_free) {
        fprintf(stderr,
                "FAIL test_self_test_sequence: free total after kfree = %u, expected %u\n",
                final_free, initial_free);
        return 0;
    }

    printf("  PASS: kmalloc(64) → write 0xAA → read 0xAA → kfree → free total restored (%u)\n",
           final_free);
    return 1;
}

/* ============================================================
 * Test 4: test_kmalloc_returns_non_null_after_init
 *
 * After the full init sequence, kmalloc(64) must return non-NULL.
 *
 * Validates: Requirement 6.3 (self-test precondition)
 * ============================================================ */
static int test_kmalloc_returns_non_null_after_init(void) {
    full_init();

    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr,
                "FAIL test_kmalloc_returns_non_null_after_init: kmalloc(64) returned NULL after full init\n");
        return 0;
    }

    kfree(ptr); /* clean up */

    printf("  PASS: kmalloc(64) returns non-NULL (%p) after full init\n", ptr);
    return 1;
}

/* ============================================================
 * Test 5: test_memory_test_write_read
 *
 * Allocate 64 bytes, write pattern 0xAA to ALL 64 bytes,
 * read back all 64 bytes and verify each equals 0xAA.
 *
 * Validates: Requirement 6.3 (extended write/read verification)
 * ============================================================ */
static int test_memory_test_write_read(void) {
    full_init();

    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_memory_test_write_read: kmalloc(64) returned NULL\n");
        return 0;
    }

    /* Write 0xAA to all 64 bytes */
    uint8_t *buf = (uint8_t *)ptr;
    for (int i = 0; i < 64; i++) {
        buf[i] = 0xAA;
    }

    /* Read back and verify each byte */
    for (int i = 0; i < 64; i++) {
        if (buf[i] != 0xAA) {
            fprintf(stderr,
                    "FAIL test_memory_test_write_read: buf[%d] = 0x%02X, expected 0xAA\n",
                    i, buf[i]);
            kfree(ptr);
            return 0;
        }
    }

    kfree(ptr);

    printf("  PASS: all 64 bytes written as 0xAA and read back correctly\n");
    return 1;
}

/* ============================================================
 * Test 6: test_print_dec_diagnostic_format
 *
 * Verify that print_dec() writes the correct decimal digits to
 * mock_vga_buffer.  This mirrors the diagnostic output sequence in
 * kernel_main():
 *
 *   print_string("PMM: ", 0x07);
 *   print_dec(pmm_get_free_frame_count());
 *   print_string(" free frames\n", 0x07);
 *   print_string("Heap: ", 0x07);
 *   print_dec(kheap_get_free_total() / 1024);
 *   print_string(" KB free\n", 0x07);
 *
 * We call the same sequence and scan mock_vga_buffer for the expected
 * substrings "PMM:", "freeframes", "Heap:", and "KBfree".
 *
 * Validates: Requirement 6.2
 * ============================================================ */
static int test_print_dec_diagnostic_format(void) {
    full_init();
    reset_vga();

    uint32_t free_frames = pmm_get_free_frame_count();
    uint32_t heap_kb     = kheap_get_free_total() / 1024;

    /* Reproduce the diagnostic output sequence from kernel_main() */
    print_string("PMM: ", 0x07);
    print_dec(free_frames);
    print_string(" free frames\n", 0x07);
    print_string("Heap: ", 0x07);
    print_dec(heap_kb);
    print_string(" KB free\n", 0x07);

    /* Build compact text (no spaces) from VGA buffer for substring search */
    char vga_text[VGA_CELLS + 1];
    vga_extract_text(vga_text, sizeof(vga_text));

    /* Build expected decimal strings */
    char frames_str[12], heap_str[12];
    uint32_to_dec_str(free_frames, frames_str);
    uint32_to_dec_str(heap_kb, heap_str);

    /* Check "PMM:" prefix */
    if (strstr(vga_text, "PMM:") == NULL) {
        fprintf(stderr,
                "FAIL test_print_dec_diagnostic_format: 'PMM:' not found in VGA output: \"%s\"\n",
                vga_text);
        return 0;
    }

    /* Check free frame count digits */
    if (strstr(vga_text, frames_str) == NULL) {
        fprintf(stderr,
                "FAIL test_print_dec_diagnostic_format: frame count '%s' not found in VGA output: \"%s\"\n",
                frames_str, vga_text);
        return 0;
    }

    /* Check "freeframes" (compact, no spaces) */
    if (strstr(vga_text, "freeframes") == NULL) {
        fprintf(stderr,
                "FAIL test_print_dec_diagnostic_format: 'freeframes' not found in VGA output: \"%s\"\n",
                vga_text);
        return 0;
    }

    /* Check "Heap:" prefix */
    if (strstr(vga_text, "Heap:") == NULL) {
        fprintf(stderr,
                "FAIL test_print_dec_diagnostic_format: 'Heap:' not found in VGA output: \"%s\"\n",
                vga_text);
        return 0;
    }

    /* Check heap KB digits */
    if (strstr(vga_text, heap_str) == NULL) {
        fprintf(stderr,
                "FAIL test_print_dec_diagnostic_format: heap KB '%s' not found in VGA output: \"%s\"\n",
                heap_str, vga_text);
        return 0;
    }

    /* Check "KBfree" (compact, no spaces) */
    if (strstr(vga_text, "KBfree") == NULL) {
        fprintf(stderr,
                "FAIL test_print_dec_diagnostic_format: 'KBfree' not found in VGA output: \"%s\"\n",
                vga_text);
        return 0;
    }

    printf("  PASS: VGA output contains 'PMM: %s free frames' and 'Heap: %s KB free'\n",
           frames_str, heap_str);
    return 1;
}

/* ============================================================
 * Test 7: test_print_dec_specific_values
 *
 * Verify print_dec() produces the correct decimal string for a set of
 * known values by reading back mock_vga_buffer directly.
 *
 * Validates: Requirement 6.2
 * ============================================================ */
static int test_print_dec_specific_values(void) {
    struct {
        uint32_t value;
        const char *expected;
    } cases[] = {
        { 0,          "0"          },
        { 1,          "1"          },
        { 9,          "9"          },
        { 10,         "10"         },
        { 100,        "100"        },
        { 3584,       "3584"       },
        { 2560,       "2560"       },
        { 4095,       "4095"       },
        { 4294967295U, "4294967295" },
    };

    int failures = 0;
    int n = (int)(sizeof(cases) / sizeof(cases[0]));

    for (int i = 0; i < n; i++) {
        reset_vga();
        print_dec(cases[i].value);

        char buf[16];
        vga_read_n_chars(buf, 15);

        if (strcmp(buf, cases[i].expected) != 0) {
            fprintf(stderr,
                    "  FAIL: print_dec(%u): expected \"%s\", got \"%s\"\n",
                    cases[i].value, cases[i].expected, buf);
            failures++;
        } else {
            printf("  PASS: print_dec(%u) → \"%s\"\n",
                   cases[i].value, buf);
        }
    }

    return (failures == 0);
}

/* ============================================================
 * Main: run all integration tests
 * ============================================================ */
int main(void) {
    printf("=== Memory Management Integration Tests ===\n\n");
    printf("  Validates: Requirements 6.2, 6.3\n\n");

    int failures = 0;

    printf("--- Test 1: Memory Init Sequence ---\n");
    if (!test_memory_init_sequence()) failures++;
    printf("\n");

    printf("--- Test 2: Diagnostic Output Format ---\n");
    if (!test_diagnostic_output_format()) failures++;
    printf("\n");

    printf("--- Test 3: Self-Test Sequence ---\n");
    if (!test_self_test_sequence()) failures++;
    printf("\n");

    printf("--- Test 4: kmalloc Returns Non-NULL After Init ---\n");
    if (!test_kmalloc_returns_non_null_after_init()) failures++;
    printf("\n");

    printf("--- Test 5: Memory Write/Read Pattern ---\n");
    if (!test_memory_test_write_read()) failures++;
    printf("\n");

    printf("--- Test 6: print_dec Diagnostic Format (VGA buffer) ---\n");
    if (!test_print_dec_diagnostic_format()) failures++;
    printf("\n");

    printf("--- Test 7: print_dec Specific Values (VGA buffer) ---\n");
    if (!test_print_dec_specific_values()) failures++;
    printf("\n");

    if (failures == 0) {
        printf("=== All integration tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d integration test(s) FAILED! ===\n", failures);
        return 1;
    }
}
