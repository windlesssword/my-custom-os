/**
 * Kernel Heap - Free-list allocator implementation
 *
 * Manages a 4MB virtual memory region starting at KHEAP_START (0x00400000).
 * Uses a linked list of block headers to track free and allocated regions.
 *
 * In TESTING mode, a static buffer replaces real PMM/paging calls so
 * the allocator logic can be unit-tested on the host machine.
 *
 * Block header layout (12 bytes on both 32-bit kernel and 64-bit host):
 *   offset 0: size        (uint32_t)
 *   offset 4: is_free     (uint32_t)
 *   offset 8: next_offset (uint32_t — byte offset from kheap_heap_base,
 *                          or BH_NULL_OFFSET (0xFFFFFFFF) for NULL)
 *
 * Storing an offset rather than a raw pointer keeps the struct at 12 bytes
 * on both 32-bit production and 64-bit test hosts, and avoids pointer
 * truncation when the test buffer is placed above the 4GB boundary by the
 * host OS (common on macOS ARM64).
 */
#include "kheap.h"
#include "pmm.h"
#include "paging.h"

/**
 * kheap_heap_base - base address of the heap region.
 *
 * All next_offset values in block headers are byte offsets from this pointer.
 * In production: set to (char*)KHEAP_START after paging maps the region.
 * In TESTING:    set to (char*)test_heap_buffer.
 */
char *kheap_heap_base = (char*)0;

/**
 * Head of the free-list. Points to the first block header in the heap.
 * In TESTING mode, this is exposed via extern in kheap.h for test access.
 */
#ifdef TESTING
block_header_t* kheap_free_list = (block_header_t*)0;

/* Static buffer simulating the 4MB heap region for host-side testing.
 * Aligned to 16 bytes to satisfy any platform alignment requirements. */
static uint8_t test_heap_buffer[KHEAP_SIZE] __attribute__((aligned(16)));
#else
static block_header_t* kheap_free_list = (block_header_t*)0;
#endif

/**
 * kheap_init - Initialize the kernel heap.
 *
 * Production mode:
 *   Allocates 1024 physical frames via pmm_alloc_frame() and maps each
 *   to consecutive virtual addresses starting at KHEAP_START using
 *   paging_map_page(). Then initializes a single free block spanning
 *   the entire heap (minus the header).
 *
 * Testing mode:
 *   Points kheap_free_list to the start of a static buffer, avoiding
 *   any hardware or PMM/paging dependencies.
 */
void kheap_init(void) {
#ifdef TESTING
    /* Use static buffer as the heap region */
    kheap_free_list = (block_header_t*)test_heap_buffer;
    kheap_heap_base = (char*)test_heap_buffer;
#else
    uint32_t i;

    /* Allocate 1024 physical frames and map them to the heap region */
    for (i = 0; i < KHEAP_PAGES; i++) {
        uint32_t frame = pmm_alloc_frame();
        if (frame == 0) {
            /* Out of physical memory — cannot initialize heap */
            return;
        }
        paging_map_page(KHEAP_START + i * 4096, frame, PAGE_PRESENT | PAGE_RW);
    }

    /* Point free list to the start of the mapped heap region */
    kheap_free_list = (block_header_t*)KHEAP_START;
    kheap_heap_base = (char*)KHEAP_START;
#endif

    /* Initialize a single free block covering the entire heap */
    kheap_free_list->size    = KHEAP_SIZE - BLOCK_HEADER_SIZE;
    kheap_free_list->is_free = 1;
    BH_SET_NEXT(kheap_free_list, (block_header_t*)0);
}

/**
 * kmalloc - Allocate memory from the kernel heap.
 *
 * Uses a first-fit strategy: traverses the free list and returns a pointer
 * to the first block large enough to satisfy the request. The returned size
 * is rounded up to the nearest multiple of 4 to maintain alignment.
 *
 * If the found block is large enough to split (remaining space after
 * allocation exceeds SPLIT_THRESHOLD), a new free block is created from
 * the remainder to avoid wasting memory.
 *
 * @param size  Number of bytes requested (0 returns NULL).
 * @return      Pointer to usable memory (header_addr + 12), or NULL on failure.
 */
void* kmalloc(uint32_t size) {
    /* Return NULL for zero-size requests */
    if (size == 0) {
        return (void*)0;
    }

    /* Round size up to nearest multiple of 4 for alignment */
    uint32_t rounded = (size + 3) & ~3u;

    /* Traverse the free list looking for the first suitable block */
    block_header_t *block = kheap_free_list;
    while (block != (block_header_t*)0) {
        if (block->is_free && block->size >= rounded) {
            /* Found a suitable block — check if it can be split */
            if (block->size > rounded + SPLIT_THRESHOLD) {
                /* Create a new free block from the remainder */
                block_header_t *new_block = (block_header_t*)((char*)block + BLOCK_HEADER_SIZE + rounded);
                new_block->size    = block->size - rounded - BLOCK_HEADER_SIZE;
                new_block->is_free = 1;
                BH_SET_NEXT(new_block, BH_NEXT(block));

                /* Update current block to point to the new split block */
                block->size = rounded;
                BH_SET_NEXT(block, new_block);
            }

            /* Mark block as allocated and return pointer to usable memory */
            block->is_free = 0;
            return (void*)((char*)block + BLOCK_HEADER_SIZE);
        }
        block = BH_NEXT(block);
    }

    /* No suitable block found */
    return (void*)0;
}

/**
 * kfree - Free a previously allocated block and merge adjacent free blocks.
 *
 * Marks the block at (ptr - BLOCK_HEADER_SIZE) as free, then performs:
 *   1. Forward merge: if the next block is free and physically adjacent,
 *      absorb it into the current block.
 *   2. Backward merge: walk from the list head to find the previous block;
 *      if it is free and physically adjacent to the current block, absorb
 *      the current block into the previous block.
 *
 * @param ptr  Pointer previously returned by kmalloc(), or NULL (no-op).
 */
void kfree(void* ptr) {
    /* Return immediately for NULL pointer */
    if (ptr == (void*)0) {
        return;
    }

    /* Locate the block header immediately before the usable region */
    block_header_t *block = (block_header_t*)((char*)ptr - BLOCK_HEADER_SIZE);

    /* Mark the block as free */
    block->is_free = 1;

    /* Forward merge: absorb the next block if it is free */
    block_header_t *next = BH_NEXT(block);
    if (next != (block_header_t*)0 && next->is_free == 1) {
        block->size += next->size + BLOCK_HEADER_SIZE;
        BH_SET_NEXT(block, BH_NEXT(next));
    }

    /* Backward merge: find the previous block in the list */
    block_header_t *prev = kheap_free_list;
    while (prev != (block_header_t*)0 && BH_NEXT(prev) != block) {
        prev = BH_NEXT(prev);
    }

    /* If a previous block exists, check if it is free and physically adjacent */
    if (prev != (block_header_t*)0 && prev->is_free == 1) {
        /* Physical adjacency: prev's usable region ends exactly where block starts */
        if ((char*)prev + BLOCK_HEADER_SIZE + prev->size == (char*)block) {
            prev->size += block->size + BLOCK_HEADER_SIZE;
            BH_SET_NEXT(prev, BH_NEXT(block));
        }
    }
}

/**
 * kheap_get_free_total - Return total free bytes in the heap.
 *
 * Traverses the entire free list and sums the usable size of every block
 * whose is_free flag is set to 1.
 *
 * @return  Total number of free usable bytes (excluding block headers).
 */
uint32_t kheap_get_free_total(void) {
    uint32_t total = 0;
    block_header_t *block = kheap_free_list;
    while (block != (block_header_t*)0) {
        if (block->is_free == 1) {
            total += block->size;
        }
        block = BH_NEXT(block);
    }
    return total;
}
