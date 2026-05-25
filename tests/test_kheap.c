/**
 * Unit and Property-Based Tests for Kernel Heap Allocator (kmalloc)
 *
 * Uses the theft library for property-based testing.
 * Compiled with -DTESTING to access kheap_free_list externally.
 *
 * Covers task 6.2: kmalloc() with first-fit and block splitting.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <theft.h>

#include "../kernel/kheap.h"

/* ============================================================
 * Unit Tests for kmalloc()
 * ============================================================ */

/**
 * Test: kmalloc(0) returns NULL.
 */
static int test_kmalloc_zero_returns_null(void) {
    kheap_init();
    void *ptr = kmalloc(0);
    if (ptr != NULL) {
        fprintf(stderr, "FAIL test_kmalloc_zero_returns_null: expected NULL, got %p\n", ptr);
        return 0;
    }
    printf("  PASS: kmalloc(0) returns NULL\n");
    return 1;
}

/**
 * Test: kmalloc returns a non-NULL pointer for a valid size.
 */
static int test_kmalloc_basic_alloc(void) {
    kheap_init();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_basic_alloc: expected non-NULL\n");
        return 0;
    }
    printf("  PASS: kmalloc(64) returns non-NULL pointer %p\n", ptr);
    return 1;
}

/**
 * Test: returned pointer is 4-byte aligned.
 */
static int test_kmalloc_alignment(void) {
    kheap_init();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_alignment: got NULL\n");
        return 0;
    }
    if ((uintptr_t)ptr % 4 != 0) {
        fprintf(stderr, "FAIL test_kmalloc_alignment: pointer %p is not 4-byte aligned\n", ptr);
        return 0;
    }
    printf("  PASS: kmalloc(64) returns 4-byte aligned pointer\n");
    return 1;
}

/**
 * Test: returned pointer points to memory after the block header (header + 12).
 */
static int test_kmalloc_pointer_offset(void) {
    kheap_init();
    block_header_t *initial_block = kheap_free_list;
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_pointer_offset: got NULL\n");
        return 0;
    }
    /* The returned pointer should be exactly BLOCK_HEADER_SIZE bytes after the header */
    void *expected = (void*)((char*)initial_block + BLOCK_HEADER_SIZE);
    if (ptr != expected) {
        fprintf(stderr, "FAIL test_kmalloc_pointer_offset: expected %p, got %p\n", expected, ptr);
        return 0;
    }
    printf("  PASS: kmalloc(64) returns pointer at header + %d\n", BLOCK_HEADER_SIZE);
    return 1;
}

/**
 * Test: allocated block is marked as not free (is_free == 0).
 */
static int test_kmalloc_marks_allocated(void) {
    kheap_init();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_marks_allocated: got NULL\n");
        return 0;
    }
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    if (header->is_free != 0) {
        fprintf(stderr, "FAIL test_kmalloc_marks_allocated: is_free=%u, expected 0\n", header->is_free);
        return 0;
    }
    printf("  PASS: allocated block has is_free == 0\n");
    return 1;
}

/**
 * Test: block splitting occurs when remaining space > SPLIT_THRESHOLD.
 * After allocating 64 bytes from a 4MB heap, there should be a second
 * free block in the list.
 */
static int test_kmalloc_splits_block(void) {
    kheap_init();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_splits_block: got NULL\n");
        return 0;
    }
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    if (BH_NEXT(header) == (block_header_t*)0) {
        fprintf(stderr, "FAIL test_kmalloc_splits_block: no split block created\n");
        return 0;
    }
    if (BH_NEXT(header)->is_free != 1) {
        fprintf(stderr, "FAIL test_kmalloc_splits_block: split block is_free=%u, expected 1\n",
                BH_NEXT(header)->is_free);
        return 0;
    }
    printf("  PASS: block split correctly, remainder block is free\n");
    return 1;
}

/**
 * Test: allocated block size equals rounded-up request size.
 * Requesting 63 bytes should result in a block of size 64 (rounded to multiple of 4).
 */
static int test_kmalloc_size_rounding(void) {
    kheap_init();
    void *ptr = kmalloc(63);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_size_rounding: got NULL\n");
        return 0;
    }
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    uint32_t expected_size = (63 + 3) & ~3u; /* = 64 */
    if (header->size != expected_size) {
        fprintf(stderr, "FAIL test_kmalloc_size_rounding: size=%u, expected %u\n",
                header->size, expected_size);
        return 0;
    }
    printf("  PASS: kmalloc(63) allocates block of size %u (rounded up)\n", expected_size);
    return 1;
}

/**
 * Test: split block has correct size.
 * After allocating 64 bytes from a fresh heap:
 *   split_block->size == KHEAP_SIZE - BLOCK_HEADER_SIZE - 64 - BLOCK_HEADER_SIZE
 */
static int test_kmalloc_split_block_size(void) {
    kheap_init();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_split_block_size: got NULL\n");
        return 0;
    }
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    if (BH_NEXT(header) == (block_header_t*)0) {
        fprintf(stderr, "FAIL test_kmalloc_split_block_size: no split block\n");
        return 0;
    }
    uint32_t expected_split_size = KHEAP_SIZE - BLOCK_HEADER_SIZE - 64 - BLOCK_HEADER_SIZE;
    if (BH_NEXT(header)->size != expected_split_size) {
        fprintf(stderr, "FAIL test_kmalloc_split_block_size: split size=%u, expected %u\n",
                BH_NEXT(header)->size, expected_split_size);
        return 0;
    }
    printf("  PASS: split block has correct size %u\n", expected_split_size);
    return 1;
}

/**
 * Test: no split when remaining space <= SPLIT_THRESHOLD.
 * Allocate a block that leaves exactly SPLIT_THRESHOLD bytes remaining.
 * The block should NOT be split.
 */
static int test_kmalloc_no_split_when_small_remainder(void) {
    kheap_init();
    /* Initial free size = KHEAP_SIZE - BLOCK_HEADER_SIZE */
    uint32_t initial_free = KHEAP_SIZE - BLOCK_HEADER_SIZE;
    /* Allocate so that remainder == SPLIT_THRESHOLD (not > SPLIT_THRESHOLD, so no split) */
    uint32_t alloc_size = initial_free - SPLIT_THRESHOLD;
    void *ptr = kmalloc(alloc_size);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_no_split_when_small_remainder: got NULL\n");
        return 0;
    }
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    /* The block should NOT have been split — next should be NULL (original next) */
    if (BH_NEXT(header) != (block_header_t*)0) {
        fprintf(stderr, "FAIL test_kmalloc_no_split_when_small_remainder: unexpected split occurred\n");
        return 0;
    }
    printf("  PASS: no split when remainder == SPLIT_THRESHOLD\n");
    return 1;
}

/**
 * Test: multiple sequential allocations use first-fit order.
 * Second allocation should come from the split block left by the first.
 */
static int test_kmalloc_sequential_allocations(void) {
    kheap_init();
    void *ptr1 = kmalloc(64);
    void *ptr2 = kmalloc(64);
    if (ptr1 == NULL || ptr2 == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_sequential_allocations: got NULL\n");
        return 0;
    }
    /* ptr2 should be immediately after ptr1's block (ptr1 + 64 + BLOCK_HEADER_SIZE) */
    void *expected_ptr2 = (void*)((char*)ptr1 + 64 + BLOCK_HEADER_SIZE);
    if (ptr2 != expected_ptr2) {
        fprintf(stderr, "FAIL test_kmalloc_sequential_allocations: ptr2=%p, expected %p\n",
                ptr2, expected_ptr2);
        return 0;
    }
    printf("  PASS: sequential allocations are contiguous in memory\n");
    return 1;
}

/**
 * Test: kmalloc returns NULL when heap is exhausted.
 */
static int test_kmalloc_returns_null_when_full(void) {
    kheap_init();
    /* Allocate the entire heap in one shot */
    uint32_t max_size = KHEAP_SIZE - BLOCK_HEADER_SIZE;
    void *ptr = kmalloc(max_size);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kmalloc_returns_null_when_full: first alloc failed\n");
        return 0;
    }
    /* Now the heap is full — next allocation should return NULL */
    void *ptr2 = kmalloc(1);
    if (ptr2 != NULL) {
        fprintf(stderr, "FAIL test_kmalloc_returns_null_when_full: expected NULL, got %p\n", ptr2);
        return 0;
    }
    printf("  PASS: kmalloc returns NULL when heap is exhausted\n");
    return 1;
}

/* ============================================================
 * Feature: memory-management, Property 10: Heap kmalloc First-Fit with Alignment
 *
 * For any allocation size S > 0, kmalloc(S) SHALL return a pointer P where:
 * (a) P is 4-byte aligned (P % 4 == 0),
 * (b) P points to the usable region of the first free block in the list
 *     whose size >= round_up_4(S), and
 * (c) that block is marked as allocated (is_free = 0).
 *
 * Validates: Requirements 5.4, 5.10
 * ============================================================ */

/* Test instance: a random allocation size in [1, 4096] */
struct alloc_size_instance {
    uint32_t size;
};

static enum theft_alloc_res
alloc_size_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct alloc_size_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* Generate a random size in [1, 4096] */
    inst->size = (uint32_t)(theft_random_bits(t, 12) % 4096) + 1;

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void alloc_size_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void alloc_size_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct alloc_size_instance *inst = instance;
    fprintf(f, "{ size=%u, rounded=%u }", inst->size, (inst->size + 3) & ~3u);
}

static struct theft_type_info alloc_size_type_info = {
    .alloc = alloc_size_alloc,
    .free = alloc_size_free,
    .print = alloc_size_print,
};

/**
 * Property 10: Heap kmalloc First-Fit with Alignment
 *
 * For a randomly generated size S in [1, 4096]:
 * (a) kmalloc(S) returns a 4-byte aligned pointer
 * (b) The pointer comes from the first free block with size >= round_up_4(S)
 * (c) The block is marked as allocated (is_free = 0)
 */
static enum theft_trial_res
prop_kmalloc_first_fit_alignment(struct theft *t, void *arg1) {
    (void)t;
    struct alloc_size_instance *inst = (struct alloc_size_instance *)arg1;

    /* Re-initialize heap for each trial */
    kheap_init();

    uint32_t rounded = (inst->size + 3) & ~3u;

    /* Find the first free block that would satisfy this request (manual first-fit) */
    block_header_t *expected_block = NULL;
    block_header_t *cur = kheap_free_list;
    while (cur != NULL) {
        if (cur->is_free && cur->size >= rounded) {
            expected_block = cur;
            break;
        }
        cur = BH_NEXT(cur);
    }

    /* Perform the allocation */
    void *ptr = kmalloc(inst->size);

    /* If no suitable block existed, kmalloc should return NULL */
    if (expected_block == NULL) {
        if (ptr != NULL) {
            fprintf(stderr, "FAIL: no suitable block but kmalloc returned non-NULL\n");
            return THEFT_TRIAL_FAIL;
        }
        return THEFT_TRIAL_PASS;
    }

    /* kmalloc should have returned non-NULL */
    if (ptr == NULL) {
        fprintf(stderr, "FAIL: suitable block existed but kmalloc returned NULL (size=%u)\n",
                inst->size);
        return THEFT_TRIAL_FAIL;
    }

    /* (a) Pointer must be 4-byte aligned */
    if ((uintptr_t)ptr % 4 != 0) {
        fprintf(stderr, "FAIL: pointer %p is not 4-byte aligned (size=%u)\n", ptr, inst->size);
        return THEFT_TRIAL_FAIL;
    }

    /* (b) Pointer must come from the expected first-fit block */
    void *expected_ptr = (void*)((char*)expected_block + BLOCK_HEADER_SIZE);
    if (ptr != expected_ptr) {
        fprintf(stderr, "FAIL: ptr=%p, expected first-fit ptr=%p (size=%u)\n",
                ptr, expected_ptr, inst->size);
        return THEFT_TRIAL_FAIL;
    }

    /* (c) Block must be marked as allocated */
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    if (header->is_free != 0) {
        fprintf(stderr, "FAIL: block is_free=%u after allocation (size=%u)\n",
                header->is_free, inst->size);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Unit Tests for kfree()
 * ============================================================ */

/**
 * Test: kfree(NULL) does not crash.
 */
static int test_kfree_null_no_crash(void) {
    kheap_init();
    kfree(NULL); /* must not crash */
    printf("  PASS: kfree(NULL) does not crash\n");
    return 1;
}

/**
 * Test: kfree marks the block as free (is_free == 1).
 */
static int test_kfree_marks_free(void) {
    kheap_init();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kfree_marks_free: kmalloc returned NULL\n");
        return 0;
    }
    kfree(ptr);
    block_header_t *header = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);
    if (header->is_free != 1) {
        fprintf(stderr, "FAIL test_kfree_marks_free: is_free=%u, expected 1\n", header->is_free);
        return 0;
    }
    printf("  PASS: kfree marks block as free\n");
    return 1;
}

/**
 * Test: forward merge — freeing two adjacent blocks in order (first, then second)
 * should merge them into one block.
 */
static int test_kfree_forward_merge(void) {
    kheap_init();
    void *ptr1 = kmalloc(64);
    void *ptr2 = kmalloc(64);
    if (ptr1 == NULL || ptr2 == NULL) {
        fprintf(stderr, "FAIL test_kfree_forward_merge: kmalloc returned NULL\n");
        return 0;
    }

    /* Free first block, then second — forward merge should absorb ptr2's block */
    kfree(ptr1);
    kfree(ptr2);

    /* After both frees, the heap should be fully recovered */
    uint32_t expected = KHEAP_SIZE - BLOCK_HEADER_SIZE;
    uint32_t actual   = kheap_get_free_total();
    if (actual != expected) {
        fprintf(stderr, "FAIL test_kfree_forward_merge: free_total=%u, expected=%u\n",
                actual, expected);
        return 0;
    }
    printf("  PASS: forward merge recovers full heap\n");
    return 1;
}

/**
 * Test: backward merge — freeing second block first, then first block
 * should merge them via backward merge.
 */
static int test_kfree_backward_merge(void) {
    kheap_init();
    void *ptr1 = kmalloc(64);
    void *ptr2 = kmalloc(64);
    if (ptr1 == NULL || ptr2 == NULL) {
        fprintf(stderr, "FAIL test_kfree_backward_merge: kmalloc returned NULL\n");
        return 0;
    }

    /* Free second block first, then first — backward merge should absorb ptr1 into prev */
    kfree(ptr2);
    kfree(ptr1);

    /* After both frees, the heap should be fully recovered */
    uint32_t expected = KHEAP_SIZE - BLOCK_HEADER_SIZE;
    uint32_t actual   = kheap_get_free_total();
    if (actual != expected) {
        fprintf(stderr, "FAIL test_kfree_backward_merge: free_total=%u, expected=%u\n",
                actual, expected);
        return 0;
    }
    printf("  PASS: backward merge recovers full heap\n");
    return 1;
}

/**
 * Test: kheap_get_free_total() returns KHEAP_SIZE - BLOCK_HEADER_SIZE after init.
 */
static int test_kheap_get_free_total_initial(void) {
    kheap_init();
    uint32_t expected = KHEAP_SIZE - BLOCK_HEADER_SIZE;
    uint32_t actual   = kheap_get_free_total();
    if (actual != expected) {
        fprintf(stderr, "FAIL test_kheap_get_free_total_initial: got=%u, expected=%u\n",
                actual, expected);
        return 0;
    }
    printf("  PASS: kheap_get_free_total() == %u after init\n", expected);
    return 1;
}

/**
 * Test: kheap_get_free_total() decreases after allocation.
 */
static int test_kheap_get_free_total_after_alloc(void) {
    kheap_init();
    uint32_t before = kheap_get_free_total();
    void *ptr = kmalloc(64);
    if (ptr == NULL) {
        fprintf(stderr, "FAIL test_kheap_get_free_total_after_alloc: kmalloc returned NULL\n");
        return 0;
    }
    uint32_t after = kheap_get_free_total();
    /* After allocating 64 bytes (+ header overhead from split), free total must decrease */
    if (after >= before) {
        fprintf(stderr, "FAIL test_kheap_get_free_total_after_alloc: after=%u >= before=%u\n",
                after, before);
        return 0;
    }
    printf("  PASS: kheap_get_free_total() decreases after allocation (%u -> %u)\n",
           before, after);
    return 1;
}


/* ============================================================
 * Feature: memory-management, Property 11: Heap Alloc/Free Size Conservation
 *
 * For any sequence of N allocations (each with random valid sizes) followed
 * by freeing all N blocks in any order, after all frees complete,
 * kheap_get_free_total() SHALL return the same value as before any
 * allocations were made (all memory recovered via merging).
 *
 * Validates: Requirements 5.5, 5.8, 5.11
 * ============================================================ */

#define MAX_ALLOCS 16

/* Test instance: N random sizes and a random permutation for free order */
struct alloc_free_instance {
    uint32_t n;
    uint32_t sizes[MAX_ALLOCS];
    uint32_t order[MAX_ALLOCS]; /* permutation indices */
};

static enum theft_alloc_res
alloc_free_alloc(struct theft *t, void *env, void **output) {
    (void)env;

    struct alloc_free_instance *inst = malloc(sizeof(*inst));
    if (!inst) return THEFT_ALLOC_ERROR;

    /* N in [1, MAX_ALLOCS] */
    inst->n = (uint32_t)(theft_random_bits(t, 4) % MAX_ALLOCS) + 1;

    /* Random sizes in [1, 256] — small enough to fit many in the 4MB heap */
    for (uint32_t i = 0; i < inst->n; i++) {
        inst->sizes[i] = (uint32_t)(theft_random_bits(t, 8) % 256) + 1;
    }

    /* Build identity permutation then Fisher-Yates shuffle */
    for (uint32_t i = 0; i < inst->n; i++) {
        inst->order[i] = i;
    }
    for (uint32_t i = inst->n - 1; i > 0; i--) {
        uint32_t j = (uint32_t)(theft_random_bits(t, 4) % (i + 1));
        uint32_t tmp = inst->order[i];
        inst->order[i] = inst->order[j];
        inst->order[j] = tmp;
    }

    *output = inst;
    return THEFT_ALLOC_OK;
}

static void alloc_free_free(void *instance, void *env) {
    (void)env;
    free(instance);
}

static void alloc_free_print(FILE *f, const void *instance, void *env) {
    (void)env;
    const struct alloc_free_instance *inst = instance;
    fprintf(f, "{ n=%u, sizes=[", inst->n);
    for (uint32_t i = 0; i < inst->n; i++) {
        fprintf(f, "%u%s", inst->sizes[i], i + 1 < inst->n ? "," : "");
    }
    fprintf(f, "], order=[");
    for (uint32_t i = 0; i < inst->n; i++) {
        fprintf(f, "%u%s", inst->order[i], i + 1 < inst->n ? "," : "");
    }
    fprintf(f, "] }");
}

static struct theft_type_info alloc_free_type_info = {
    .alloc = alloc_free_alloc,
    .free  = alloc_free_free,
    .print = alloc_free_print,
};

/**
 * Property 11: Heap Alloc/Free Size Conservation
 *
 * Allocate N random-sized blocks, free all in random order, verify
 * kheap_get_free_total() returns the initial value (all memory recovered).
 */
static enum theft_trial_res
prop_alloc_free_conservation(struct theft *t, void *arg1) {
    (void)t;
    struct alloc_free_instance *inst = (struct alloc_free_instance *)arg1;

    kheap_init();
    uint32_t initial_free = kheap_get_free_total();

    void *ptrs[MAX_ALLOCS];

    /* Allocate all blocks */
    for (uint32_t i = 0; i < inst->n; i++) {
        ptrs[i] = kmalloc(inst->sizes[i]);
        if (ptrs[i] == NULL) {
            /* Heap exhausted — skip this trial (not a property violation) */
            return THEFT_TRIAL_SKIP;
        }
    }

    /* Free all blocks in the shuffled order */
    for (uint32_t i = 0; i < inst->n; i++) {
        kfree(ptrs[inst->order[i]]);
    }

    /* After all frees, total free memory must equal the initial value */
    uint32_t final_free = kheap_get_free_total();
    if (final_free != initial_free) {
        fprintf(stderr,
                "FAIL prop_alloc_free_conservation: initial=%u, final=%u (n=%u)\n",
                initial_free, final_free, inst->n);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Feature: memory-management, Property 12: Heap Free Total Invariant
 *
 * For any heap state, kheap_get_free_total() SHALL return a value exactly
 * equal to the sum of header->size for all blocks where header->is_free == 1
 * in the free list.
 *
 * Validates: Requirements 5.11
 * ============================================================ */

/**
 * Property 12: Heap Free Total Invariant
 *
 * After random alloc/free operations, verify kheap_get_free_total() equals
 * a manual traversal sum of free block sizes.
 */
static enum theft_trial_res
prop_free_total_invariant(struct theft *t, void *arg1) {
    (void)t;
    struct alloc_free_instance *inst = (struct alloc_free_instance *)arg1;

    kheap_init();

    void *ptrs[MAX_ALLOCS];

    /* Allocate all blocks */
    for (uint32_t i = 0; i < inst->n; i++) {
        ptrs[i] = kmalloc(inst->sizes[i]);
        if (ptrs[i] == NULL) {
            return THEFT_TRIAL_SKIP;
        }
    }

    /* Free only the even-indexed blocks (creates a mixed allocated/free state) */
    for (uint32_t i = 0; i < inst->n; i += 2) {
        kfree(ptrs[i]);
        ptrs[i] = NULL;
    }

    /* Manual traversal: sum sizes of all free blocks */
    uint32_t manual_sum = 0;
    block_header_t *cur = kheap_free_list;
    while (cur != NULL) {
        if (cur->is_free == 1) {
            manual_sum += cur->size;
        }
        cur = BH_NEXT(cur);
    }

    /* kheap_get_free_total() must match the manual sum */
    uint32_t reported = kheap_get_free_total();
    if (reported != manual_sum) {
        fprintf(stderr,
                "FAIL prop_free_total_invariant: reported=%u, manual_sum=%u (n=%u)\n",
                reported, manual_sum, inst->n);
        return THEFT_TRIAL_FAIL;
    }

    return THEFT_TRIAL_PASS;
}

/* ============================================================
 * Main: run unit tests and property tests
 * ============================================================ */
int main(void) {
    printf("=== Kernel Heap (kmalloc) Tests ===\n\n");

    int failures = 0;

    /* --- Unit Tests --- */
    printf("--- Unit Tests ---\n");

    if (!test_kmalloc_zero_returns_null())       failures++;
    if (!test_kmalloc_basic_alloc())             failures++;
    if (!test_kmalloc_alignment())               failures++;
    if (!test_kmalloc_pointer_offset())          failures++;
    if (!test_kmalloc_marks_allocated())         failures++;
    if (!test_kmalloc_splits_block())            failures++;
    if (!test_kmalloc_size_rounding())           failures++;
    if (!test_kmalloc_split_block_size())        failures++;
    if (!test_kmalloc_no_split_when_small_remainder()) failures++;
    if (!test_kmalloc_sequential_allocations())  failures++;
    if (!test_kmalloc_returns_null_when_full())  failures++;

    printf("\n");

    /* --- kfree Unit Tests --- */
    printf("--- kfree Unit Tests ---\n");

    if (!test_kfree_null_no_crash())             failures++;
    if (!test_kfree_marks_free())                failures++;
    if (!test_kfree_forward_merge())             failures++;
    if (!test_kfree_backward_merge())            failures++;
    if (!test_kheap_get_free_total_initial())    failures++;
    if (!test_kheap_get_free_total_after_alloc()) failures++;

    printf("\n");

    /* --- Property Tests --- */
    printf("--- Property Tests ---\n");

    /* Property 10: Heap kmalloc First-Fit with Alignment */
    printf("Property 10: Heap kmalloc First-Fit with Alignment\n");
    printf("  Validates: Requirements 5.4, 5.10\n");
    printf("  Running 200 trials...\n");

    enum theft_run_res res10 = theft_run(&(struct theft_run_config){
        .name = "prop_kmalloc_first_fit_alignment",
        .prop1 = prop_kmalloc_first_fit_alignment,
        .type_info = { &alloc_size_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res10 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res10);
        failures++;
    }

    printf("\n");

    /* Property 11: Heap Alloc/Free Size Conservation */
    printf("Property 11: Heap Alloc/Free Size Conservation\n");
    printf("  Validates: Requirements 5.5, 5.8, 5.11\n");
    printf("  Running 200 trials...\n");

    enum theft_run_res res11 = theft_run(&(struct theft_run_config){
        .name = "prop_alloc_free_conservation",
        .prop1 = prop_alloc_free_conservation,
        .type_info = { &alloc_free_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res11 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res11);
        failures++;
    }

    printf("\n");

    /* Property 12: Heap Free Total Invariant */
    printf("Property 12: Heap Free Total Invariant\n");
    printf("  Validates: Requirements 5.11\n");
    printf("  Running 200 trials...\n");

    enum theft_run_res res12 = theft_run(&(struct theft_run_config){
        .name = "prop_free_total_invariant",
        .prop1 = prop_free_total_invariant,
        .type_info = { &alloc_free_type_info },
        .trials = 200,
        .hooks = {
            .trial_post = theft_hook_trial_post_print_result,
            .counterexample = theft_print_counterexample,
        },
    });

    printf("\n");

    if (res12 == THEFT_RUN_PASS) {
        printf("  PASSED: All 200 trials passed.\n");
    } else {
        printf("  FAILED: Property violated! (result=%d)\n", res12);
        failures++;
    }

    printf("\n");
    if (failures == 0) {
        printf("=== All kheap tests passed! ===\n");
        return 0;
    } else {
        printf("=== %d kheap test(s) FAILED! ===\n", failures);
        return 1;
    }
}
