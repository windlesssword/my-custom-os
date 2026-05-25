/**
 * Property-Based Tests for Physical Memory Manager (PMM)
 *
 * Uses the theft library for property-based testing.
 * Compiled with -DTESTING to access pmm_bitmap externally.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <theft.h>

/* Include PMM implementation directly for testing */
#include "../kernel/pmm.h"

/* ============================================================
 * Feature: memory-management, Property 2: PMM Free Ignores Invalid Addresses
 *
 * For any physical address that is not 4KB-aligned, or is outside
 * the range [0, 16MB-4KB], or corresponds to a reserved frame
 * (index 0-511), or corresponds to an already-free frame, calling
 * pmm_free_frame() SHALL leave the bitmap completely unchanged.
 *
 * Validates: Requirements 1.7
 * ============================================================ */

/* Categories of invalid addresses */
enum invalid_addr_category {
    INVALID_NON_ALIGNED = 0,
    INVALID_OUT_OF_RANGE = 1,
    INVALID_RESERVED = 2,
    INVALID_ALREADY_FREE = 3,
    INVALID_CATEGORY_COUNT = 4
};

/* Test instance: an invalid address with its category */
struct invalid_addr_instance {
    uint32_t address;
    enum invalid_addr_category category;
};

/* Allocate a random invalid address */
static enum theft_alloc_res
invalid_addr_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct invalid_addr_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Pick a random category */
    inst->category = (enum invalid_addr_category)(theft_random_bits(t, 2) % INVALID_CATEGORY_COUNT);

    switch (inst->category) {
    case INVALID_NON_ALIGNED: {
        /* Generate an address that is NOT 4KB-aligned (lower 12 bits != 0) */
        uint32_t base = (uint32_t)theft_random_bits(t, 32);
        /* Ensure at least one of the lower 12 bits is set */
        uint32_t offset = (uint32_t)(theft_random_bits(t, 12) | 1); /* at least bit 0 set */
        inst->address = (base & 0xFFFFF000) | (offset & 0xFFF);
        break;
    }
    case INVALID_OUT_OF_RANGE: {
        /* Generate an address >= 16MB (0x1000000), 4KB-aligned */
        uint32_t frame_above = (uint32_t)(theft_random_bits(t, 20));
        /* Ensure it's at least PMM_TOTAL_FRAMES (4096) */
        frame_above = frame_above + PMM_TOTAL_FRAMES;
        inst->address = frame_above * PMM_FRAME_SIZE;
        /* Handle overflow: if it wraps around, just use a large value */
        if (inst->address < PMM_TOTAL_MEMORY) {
            inst->address = PMM_TOTAL_MEMORY; /* exactly 16MB, which is out of range */
        }
        break;
    }
    case INVALID_RESERVED: {
        /* Generate an address in the reserved region (frame index 0-511) */
        uint32_t frame_idx = (uint32_t)(theft_random_bits(t, 9) % PMM_RESERVED_FRAMES);
        inst->address = frame_idx * PMM_FRAME_SIZE;
        break;
    }
    case INVALID_ALREADY_FREE: {
        /* Generate a valid-looking address (aligned, in range, non-reserved)
         * but ensure the corresponding frame is already free */
        uint32_t frame_idx = (uint32_t)(theft_random_bits(t, 12) % (PMM_TOTAL_FRAMES - PMM_RESERVED_FRAMES));
        frame_idx += PMM_RESERVED_FRAMES; /* shift to non-reserved range */
        inst->address = frame_idx * PMM_FRAME_SIZE;
        /* We'll ensure the bit is 0 (free) in the property function */
        break;
    }
    default:
        inst->category = INVALID_NON_ALIGNED;
        inst->address = 1; /* simplest non-aligned address */
        break;
    }

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void invalid_addr_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void invalid_addr_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct invalid_addr_instance *inst = instance;
    const char *cat_names[] = {
        "NON_ALIGNED", "OUT_OF_RANGE", "RESERVED", "ALREADY_FREE"
    };
    fprintf(f, "{ address=0x%08X, category=%s }",
            inst->address, cat_names[inst->category]);
}

static struct theft_type_info invalid_addr_type_info = {
    .alloc = invalid_addr_alloc,
    .free = invalid_addr_free,
    .print = invalid_addr_print,
};

/* Property function: pmm_free_frame with invalid address leaves bitmap unchanged */
static enum theft_trial_res
prop_free_ignores_invalid(struct theft *t, void *arg1) {
    (void)t;
    struct invalid_addr_instance *inst = (struct invalid_addr_instance *)arg1;

    /* Initialize PMM to a known state */
    pmm_init();

    /* For INVALID_ALREADY_FREE category, ensure the target frame bit is 0 (free) */
    if (inst->category == INVALID_ALREADY_FREE) {
        uint32_t frame_idx = inst->address / PMM_FRAME_SIZE;
        uint32_t byte_idx = frame_idx / 8;
        uint32_t bit_off = frame_idx % 8;
        /* Clear the bit to ensure it's free */
        pmm_bitmap[byte_idx] &= ~(1 << bit_off);
    }

    /* Also set some random bits in the non-reserved area to make the test more interesting */
    /* Allocate a few frames to create a non-trivial bitmap state */
    for (int i = 0; i < 5; i++) {
        pmm_alloc_frame();
    }

    /* For INVALID_ALREADY_FREE, re-ensure the target is free after allocations */
    if (inst->category == INVALID_ALREADY_FREE) {
        uint32_t frame_idx = inst->address / PMM_FRAME_SIZE;
        uint32_t byte_idx = frame_idx / 8;
        uint32_t bit_off = frame_idx % 8;
        pmm_bitmap[byte_idx] &= ~(1 << bit_off);
    }

    /* Save a copy of the bitmap before the call */
    uint8_t bitmap_before[PMM_BITMAP_SIZE];
    memcpy(bitmap_before, pmm_bitmap, PMM_BITMAP_SIZE);

    /* Call pmm_free_frame with the invalid address */
    pmm_free_frame(inst->address);

    /* Verify bitmap is unchanged */
    if (memcmp(bitmap_before, pmm_bitmap, PMM_BITMAP_SIZE) != 0) {
        fprintf(stderr, "FAIL: bitmap changed after pmm_free_frame(0x%08X) [category=%d]\n",
                inst->address, inst->category);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Feature: memory-management, Property 3: PMM Free Frame Count Invariant
 *
 * For any bitmap state, pmm_get_free_frame_count() SHALL return a
 * value exactly equal to the number of bits set to 0 in the bitmap array.
 *
 * Validates: Requirements 1.8
 * ============================================================ */

/* Test instance: a random bitmap state (512 bytes of random data) */
struct random_bitmap_instance {
    uint8_t bitmap[PMM_BITMAP_SIZE];
};

/* Allocate a random bitmap state by filling 512 bytes with random data */
static enum theft_alloc_res
random_bitmap_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct random_bitmap_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Fill the entire bitmap with random bytes */
    for (uint32_t i = 0; i < PMM_BITMAP_SIZE; i++) {
        inst->bitmap[i] = (uint8_t)theft_random_bits(t, 8);
    }

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void random_bitmap_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void random_bitmap_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct random_bitmap_instance *inst = instance;
    /* Print first few bytes for debugging */
    fprintf(f, "{ bitmap[0..7]=[%02X %02X %02X %02X %02X %02X %02X %02X], ... }",
            inst->bitmap[0], inst->bitmap[1], inst->bitmap[2], inst->bitmap[3],
            inst->bitmap[4], inst->bitmap[5], inst->bitmap[6], inst->bitmap[7]);
}

static struct theft_type_info random_bitmap_type_info = {
    .alloc = random_bitmap_alloc,
    .free = random_bitmap_free,
    .print = random_bitmap_print,
};

/* Manually count the number of 0-bits in a bitmap */
static uint32_t manual_count_free_bits(const uint8_t *bitmap, uint32_t size) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < size; i++) {
        for (uint32_t bit = 0; bit < 8; bit++) {
            if (!(bitmap[i] & (1 << bit))) {
                count++;
            }
        }
    }
    return count;
}

/* Property function: pmm_get_free_frame_count() equals manual count of 0-bits */
static enum theft_trial_res
prop_free_frame_count_invariant(struct theft *t, void *arg1) {
    (void)t;
    struct random_bitmap_instance *inst = (struct random_bitmap_instance *)arg1;

    /* Set the pmm_bitmap to the random state */
    memcpy(pmm_bitmap, inst->bitmap, PMM_BITMAP_SIZE);

    /* Get the count from the PMM function */
    uint32_t pmm_count = pmm_get_free_frame_count();

    /* Manually count 0-bits */
    uint32_t manual_count = manual_count_free_bits(inst->bitmap, PMM_BITMAP_SIZE);

    /* Verify they match */
    if (pmm_count != manual_count) {
        fprintf(stderr, "FAIL: pmm_get_free_frame_count()=%u, manual count=%u\n",
                pmm_count, manual_count);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Feature: memory-management, Property 4: PMM Alloc/Free Round-Trip
 *
 * For any bitmap state with at least one free frame, if
 * pmm_alloc_frame() returns address A (A != 0), then calling
 * pmm_free_frame(A) SHALL restore the bitmap to its original state
 * (the bit for frame A/4096 returns to 0).
 *
 * Validates: Requirements 1.4, 1.6
 * ============================================================ */

/* Generator: random bitmap state with at least one free frame in non-reserved area */
struct bitmap_state_instance {
    uint8_t bitmap[PMM_BITMAP_SIZE];
};

static enum theft_alloc_res
bitmap_state_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct bitmap_state_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Fill reserved region (bytes 0-63) with 0xFF (all reserved) */
    for (int i = 0; i < (int)(PMM_RESERVED_FRAMES / 8); i++) {
        inst->bitmap[i] = 0xFF;
    }

    /* Fill non-reserved region with random bits */
    for (int i = (int)(PMM_RESERVED_FRAMES / 8); i < PMM_BITMAP_SIZE; i++) {
        inst->bitmap[i] = (uint8_t)theft_random_bits(t, 8);
    }

    /* Ensure at least one free frame exists in non-reserved area:
     * Pick a random byte in non-reserved area and clear at least one bit */
    int target_byte = (int)(PMM_RESERVED_FRAMES / 8) +
        (int)(theft_random_bits(t, 9) % (PMM_BITMAP_SIZE - PMM_RESERVED_FRAMES / 8));
    int target_bit = (int)(theft_random_bits(t, 3));
    inst->bitmap[target_byte] &= ~(1 << target_bit);

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void bitmap_state_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void bitmap_state_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct bitmap_state_instance *inst = instance;
    /* Print a summary: count free frames in non-reserved area */
    int free_count = 0;
    for (int i = (int)(PMM_RESERVED_FRAMES / 8); i < PMM_BITMAP_SIZE; i++) {
        for (int bit = 0; bit < 8; bit++) {
            if (!(inst->bitmap[i] & (1 << bit))) {
                free_count++;
            }
        }
    }
    fprintf(f, "{ bitmap_state: %d free frames in non-reserved area }", free_count);
}

static struct theft_type_info bitmap_state_type_info = {
    .alloc = bitmap_state_alloc,
    .free = bitmap_state_free,
    .print = bitmap_state_print,
};

/* Property function: alloc then free restores bitmap to original state */
static enum theft_trial_res
prop_alloc_free_round_trip(struct theft *t, void *arg1) {
    (void)t;
    struct bitmap_state_instance *inst = (struct bitmap_state_instance *)arg1;

    /* Set up the PMM bitmap to the generated state */
    memcpy(pmm_bitmap, inst->bitmap, PMM_BITMAP_SIZE);

    /* Save a copy of the bitmap before allocation */
    uint8_t bitmap_before[PMM_BITMAP_SIZE];
    memcpy(bitmap_before, pmm_bitmap, PMM_BITMAP_SIZE);

    /* Allocate a frame */
    uint32_t addr = pmm_alloc_frame();

    /* If allocation failed (shouldn't happen since we ensured a free frame), skip */
    if (addr == 0) {
        return THEFT_TRIAL_SKIP;
    }

    /* Free the allocated frame */
    pmm_free_frame(addr);

    /* Verify bitmap matches the saved copy */
    if (memcmp(bitmap_before, pmm_bitmap, PMM_BITMAP_SIZE) != 0) {
        uint32_t frame_idx = addr / PMM_FRAME_SIZE;
        fprintf(stderr, "FAIL: bitmap not restored after alloc(0x%08X, frame %u) + free\n",
                addr, frame_idx);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Main: run property tests
 * ============================================================ */
int main(void) {
    printf("=== PMM Property Tests ===\n\n");

    int failures = 0;

    /* Property 2: PMM Free Ignores Invalid Addresses */
    printf("Property 2: PMM Free Ignores Invalid Addresses\n");
    printf("  Validates: Requirements 1.7\n");
    printf("  Running 200 trials...\n");

    enum theft_run_res res2 = theft_run(&(struct theft_run_config){
        .name = "prop_free_ignores_invalid_addresses",
        .prop1 = prop_free_ignores_invalid,
        .type_info = { &invalid_addr_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res2 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res2);
        failures++;
    }

    /* Property 3: PMM Free Frame Count Invariant */
    printf("\nProperty 3: PMM Free Frame Count Invariant\n");
    printf("  Validates: Requirements 1.8\n");
    printf("  Running 200 trials...\n");

    enum theft_run_res res3 = theft_run(&(struct theft_run_config){
        .name = "prop_free_frame_count_invariant",
        .prop1 = prop_free_frame_count_invariant,
        .type_info = { &random_bitmap_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res3 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res3);
        failures++;
    }

    /* Property 4: PMM Alloc/Free Round-Trip */
    printf("\nProperty 4: PMM Alloc/Free Round-Trip\n");
    printf("  Validates: Requirements 1.4, 1.6\n");
    printf("  Running 200 trials...\n");

    enum theft_run_res res4 = theft_run(&(struct theft_run_config){
        .name = "prop_alloc_free_round_trip",
        .prop1 = prop_alloc_free_round_trip,
        .type_info = { &bitmap_state_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res4 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res4);
        failures++;
    }

    printf("\n");
    if (failures == 0) {
        printf("=== All PMM property tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d PMM property test(s) FAILED! ===\n", failures);
        return 1;
    }
}
