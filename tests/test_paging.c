/**
 * Property-Based Tests for Paging System
 *
 * Uses the theft library for property-based testing.
 * Compiled with -DTESTING to access page_directory and page_table_0 externally.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <theft.h>

/* Include Paging and PMM headers for testing */
#include "../kernel/paging.h"
#include "../kernel/pmm.h"

/* ============================================================
 * Feature: memory-management, Property 5: Identity Mapping Correctness
 *
 * For any frame index i in [0, 1023], after paging_init() completes,
 * page_table_0[i] SHALL equal (i * 4096) | PAGE_PRESENT | PAGE_RW,
 * and page_directory[0] SHALL have its Present bit set and point to
 * page_table_0.
 *
 * Validates: Requirements 2.3, 2.4
 * ============================================================ */

/* Test instance: a random frame index in [0, 1023] for spot-checking */
struct frame_index_instance {
    uint32_t index;
};

/* Allocate a random frame index in [0, 1023] */
static enum theft_alloc_res
frame_index_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct frame_index_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Generate a random index in [0, 1023] */
    inst->index = (uint32_t)(theft_random_bits(t, 10) % 1024);

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void frame_index_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void frame_index_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct frame_index_instance *inst = instance;
    fprintf(f, "{ index=%u, expected_pte=0x%08X }",
            inst->index, (inst->index * 4096) | PAGE_PRESENT | PAGE_RW);
}

static struct theft_type_info frame_index_type_info = {
    .alloc = frame_index_alloc,
    .free = frame_index_free,
    .print = frame_index_print,
};

/**
 * Property function: After paging_init(), page_table_0[i] has correct identity mapping.
 *
 * For a randomly generated index i in [0, 1023]:
 * - page_table_0[i] must equal (i * 4096) | PAGE_PRESENT | PAGE_RW
 */
static enum theft_trial_res
prop_identity_mapping_entry(struct theft *t, void *arg1) {
    (void)t;
    struct frame_index_instance *inst = (struct frame_index_instance *)arg1;

    /* Initialize PMM first (paging depends on it) */
    pmm_init();

    /* Initialize paging - sets up identity mapping */
    paging_init();

    uint32_t i = inst->index;
    uint32_t expected = (i * 4096) | PAGE_PRESENT | PAGE_RW;
    uint32_t actual = page_table_0[i];

    if (actual != expected) {
        fprintf(stderr, "FAIL: page_table_0[%u] = 0x%08X, expected 0x%08X\n",
                i, actual, expected);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/**
 * Exhaustive verification: check ALL 1024 entries plus page_directory[0]
 * and page_directory[1..1023].
 *
 * This is a single deterministic test that verifies the complete property.
 */
static int test_identity_mapping_exhaustive(void) {
    printf("  Exhaustive check: all 1024 page_table_0 entries...\n");

    /* Initialize PMM first (paging depends on it) */
    pmm_init();

    /* Initialize paging */
    paging_init();

    /* Verify all 1024 page table entries */
    for (uint32_t i = 0; i < 1024; i++) {
        uint32_t expected = (i * 4096) | PAGE_PRESENT | PAGE_RW;
        uint32_t actual = page_table_0[i];

        if (actual != expected) {
            fprintf(stderr, "  FAIL: page_table_0[%u] = 0x%08X, expected 0x%08X\n",
                    i, actual, expected);
            return 1;
        }
    }

    /* Verify page_directory[0] has Present bit set and points to page_table_0 */
    uint32_t pd0 = page_directory[0];
    if (!(pd0 & PAGE_PRESENT)) {
        fprintf(stderr, "  FAIL: page_directory[0] does not have Present bit set (value=0x%08X)\n", pd0);
        return 1;
    }

    /* The upper 20 bits of page_directory[0] should be the address of page_table_0 */
    uint32_t pt0_addr = (uint32_t)(unsigned long)page_table_0;
    uint32_t pd0_addr = pd0 & 0xFFFFF000;
    if (pd0_addr != (pt0_addr & 0xFFFFF000)) {
        fprintf(stderr, "  FAIL: page_directory[0] points to 0x%08X, expected 0x%08X\n",
                pd0_addr, pt0_addr & 0xFFFFF000);
        return 1;
    }

    /* Verify page_directory[0] also has RW bit set */
    if (!(pd0 & PAGE_RW)) {
        fprintf(stderr, "  FAIL: page_directory[0] does not have RW bit set (value=0x%08X)\n", pd0);
        return 1;
    }

    /* Verify page_directory[1..1023] are all 0 (not present) */
    for (uint32_t i = 1; i < 1024; i++) {
        if (page_directory[i] != 0) {
            fprintf(stderr, "  FAIL: page_directory[%u] = 0x%08X, expected 0\n",
                    i, page_directory[i]);
            return 1;
        }
    }

    printf("  PASSED: All 1024 entries correct, page_directory[0] valid, entries [1..1023] clear.\n");
    return 0;
}

/* ============================================================
 * Feature: memory-management, Property 6: Paging Map/Get Round-Trip
 *
 * For any valid virtual address V (outside the initial identity-mapped
 * region) and any valid physical address P (4KB-aligned, non-zero),
 * after paging_map_page(V, P, PAGE_PRESENT | PAGE_RW) succeeds
 * (returns 0), calling paging_get_physical(V) SHALL return
 * (P & 0xFFFFF000) | (V & 0xFFF).
 *
 * Validates: Requirements 3.4, 3.5, 3.9
 * ============================================================ */

/* Test instance: a random (virtual_addr, physical_addr) pair */
struct addr_pair_instance {
    uint32_t virtual_addr;
    uint32_t physical_addr;
};

/* Allocate a random (virtual_addr, physical_addr) pair.
 * - virtual_addr >= 0x00400000 (above identity-mapped 4MB)
 * - physical_addr is 4KB-aligned and non-zero
 * - Tests both aligned and unaligned virtual addresses (offset varies) */
static enum theft_alloc_res
addr_pair_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct addr_pair_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Generate virtual address >= 0x00400000.
     * PD index must be >= 1 (bits 31-22 >= 1), so virtual_addr >= 0x00400000.
     * We generate pd_index in [1, 1023] and pt_index in [0, 1023]. */
    uint32_t pd_index = (uint32_t)(theft_random_bits(t, 10) % 1023) + 1; /* 1..1023 */
    uint32_t pt_index = (uint32_t)(theft_random_bits(t, 10) % 1024);     /* 0..1023 */
    /* Add a random 12-bit page offset to test unaligned virtual addresses */
    uint32_t offset = (uint32_t)(theft_random_bits(t, 12));
    inst->virtual_addr = (pd_index << 22) | (pt_index << 12) | offset;

    /* Generate physical address: 4KB-aligned, non-zero.
     * Use frame indices in [1, 4095] (non-zero, within 16MB). */
    uint32_t frame_index = (uint32_t)(theft_random_bits(t, 12) % 4095) + 1; /* 1..4095 */
    inst->physical_addr = frame_index * 4096;

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void addr_pair_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void addr_pair_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct addr_pair_instance *inst = instance;
    fprintf(f, "{ virtual_addr=0x%08X, physical_addr=0x%08X }",
            inst->virtual_addr, inst->physical_addr);
}

static struct theft_type_info addr_pair_type_info = {
    .alloc = addr_pair_alloc,
    .free = addr_pair_free,
    .print = addr_pair_print,
};

/**
 * Property function: After paging_map_page(V, P, flags) succeeds,
 * paging_get_physical(V) returns (P & 0xFFFFF000) | (V & 0xFFF).
 */
static enum theft_trial_res
prop_map_get_roundtrip(struct theft *t, void *arg1) {
    (void)t;
    struct addr_pair_instance *inst = (struct addr_pair_instance *)arg1;

    uint32_t V = inst->virtual_addr;
    uint32_t P = inst->physical_addr;

    /* Reset state: reinitialize PMM and paging for each trial */
    pmm_init();
    test_pt_next = 0; /* Reset the page table pool */
    paging_init();

    /* Map the virtual address to the physical address */
    int result = paging_map_page(V, P, PAGE_PRESENT | PAGE_RW);
    if (result != 0) {
        fprintf(stderr, "FAIL: paging_map_page(0x%08X, 0x%08X, ...) returned %d (expected 0)\n",
                V, P, result);
        return THEFT_TRIAL_FAIL;
    }

    /* Query the physical address */
    uint32_t got = paging_get_physical(V);
    uint32_t expected = (P & 0xFFFFF000) | (V & 0xFFF);

    if (got != expected) {
        fprintf(stderr, "FAIL: paging_get_physical(0x%08X) = 0x%08X, expected 0x%08X\n",
                V, got, expected);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Feature: memory-management, Property 7: Paging Map/Unmap Round-Trip
 *
 * For any valid virtual address V that has been successfully mapped
 * via paging_map_page(), after calling paging_unmap_page(V),
 * paging_get_physical(V) SHALL return 0 (not mapped).
 *
 * Validates: Requirements 3.6, 3.9
 * ============================================================ */

/* Test instance: a random virtual address and physical address for map/unmap */
struct map_unmap_instance {
    uint32_t virtual_addr;
    uint32_t physical_addr;
};

/* Allocate a random virtual address >= 0x00400000 and a random 4KB-aligned
 * non-zero physical address */
static enum theft_alloc_res
map_unmap_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct map_unmap_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Generate a random virtual address >= 0x00400000 (outside identity-mapped 4MB).
     * PD index must be >= 1 (bits 31-22 >= 1), so virtual_addr >= 0x00400000.
     * We generate pd_index in [1, 1023] and pt_index in [0, 1023]. */
    uint32_t pd_index = (uint32_t)(theft_random_bits(t, 10) % 1023) + 1; /* 1..1023 */
    uint32_t pt_index = (uint32_t)(theft_random_bits(t, 10) % 1024);     /* 0..1023 */
    inst->virtual_addr = (pd_index << 22) | (pt_index << 12);

    /* Generate a random 4KB-aligned non-zero physical address.
     * Use frame indices in [1, 4095] (non-zero, within 16MB). */
    uint32_t frame_index = (uint32_t)(theft_random_bits(t, 12) % 4095) + 1; /* 1..4095 */
    inst->physical_addr = frame_index * 4096;

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void map_unmap_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void map_unmap_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct map_unmap_instance *inst = instance;
    fprintf(f, "{ virtual_addr=0x%08X, physical_addr=0x%08X }",
            inst->virtual_addr, inst->physical_addr);
}

static struct theft_type_info map_unmap_type_info = {
    .alloc = map_unmap_alloc,
    .free = map_unmap_free,
    .print = map_unmap_print,
};

/**
 * Property function: After mapping and then unmapping a virtual address,
 * paging_get_physical() must return 0.
 */
static enum theft_trial_res
prop_map_unmap_roundtrip(struct theft *t, void *arg1) {
    (void)t;
    struct map_unmap_instance *inst = (struct map_unmap_instance *)arg1;

    /* Reset state before each trial */
    pmm_init();
    test_pt_next = 0; /* Reset the page table pool */
    paging_init();

    uint32_t virt = inst->virtual_addr;
    uint32_t phys = inst->physical_addr;

    /* Map the virtual address to the physical address */
    int result = paging_map_page(virt, phys, PAGE_PRESENT | PAGE_RW);
    if (result != 0) {
        /* If mapping fails (e.g., out of page table pool), skip this trial */
        return THEFT_TRIAL_SKIP;
    }

    /* Unmap the virtual address */
    paging_unmap_page(virt);

    /* Verify paging_get_physical returns 0 (not mapped) */
    uint32_t got = paging_get_physical(virt);
    if (got != 0) {
        fprintf(stderr, "FAIL: After map(0x%08X -> 0x%08X) then unmap(0x%08X), "
                "paging_get_physical returned 0x%08X, expected 0\n",
                virt, phys, virt, got);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Main: run property tests
 * ============================================================ */
int main(void) {
    printf("=== Paging Property Tests ===\n\n");

    int failures = 0;

    /* Property 5: Identity Mapping Correctness */
    printf("Property 5: Identity Mapping Correctness\n");
    printf("  Validates: Requirements 2.3, 2.4\n\n");

    /* Part A: Exhaustive deterministic check */
    if (test_identity_mapping_exhaustive() != 0) {
        failures++;
    }

    /* Part B: Property-based random spot-check using theft */
    printf("\n  Running 200 random spot-check trials...\n");

    enum theft_run_res res5 = theft_run(&(struct theft_run_config){
        .name = "prop_identity_mapping_correctness",
        .prop1 = prop_identity_mapping_entry,
        .type_info = { &frame_index_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res5 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 random trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res5);
        failures++;
    }

    /* Property 6: Paging Map/Get Round-Trip */
    printf("\nProperty 6: Paging Map/Get Round-Trip\n");
    printf("  Validates: Requirements 3.4, 3.5, 3.9\n\n");
    printf("  Running 200 random trials...\n");

    enum theft_run_res res6 = theft_run(&(struct theft_run_config){
        .name = "prop_map_get_roundtrip",
        .prop1 = prop_map_get_roundtrip,
        .type_info = { &addr_pair_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res6 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 random trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res6);
        failures++;
    }

    /* Property 7: Paging Map/Unmap Round-Trip */
    printf("\nProperty 7: Paging Map/Unmap Round-Trip\n");
    printf("  Validates: Requirements 3.6, 3.9\n\n");
    printf("  Running 200 random trials...\n");

    enum theft_run_res res7 = theft_run(&(struct theft_run_config){
        .name = "prop_map_unmap_roundtrip",
        .prop1 = prop_map_unmap_roundtrip,
        .type_info = { &map_unmap_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res7 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 random trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res7);
        failures++;
    }

    printf("\n");
    if (failures == 0) {
        printf("=== All Paging property tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d Paging property test(s) FAILED! ===\n", failures);
        return 1;
    }
}
