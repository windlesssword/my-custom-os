/**
 * Kernel Heap - Free-list allocator (kmalloc/kfree)
 *
 * Manages a 4MB virtual memory region starting at 0x00400000 (4MB mark).
 * Uses a linked list of block headers to track free and allocated regions.
 *
 * Block layout:
 *   [block_header_t (12 bytes)][usable memory (size bytes)]
 *
 * kmalloc() returns a pointer to the usable memory region (header + 12).
 * kfree() locates the header at (ptr - 12) and marks it free.
 */
#ifndef KHEAP_H
#define KHEAP_H

#include "types.h"

#define KHEAP_START     0x00400000  /* 4MB mark */
#define KHEAP_SIZE      0x00400000  /* 4MB initial */
#define KHEAP_PAGES     1024        /* 4MB / 4KB */

/* Block header: 12 bytes on both 32-bit kernel and 64-bit test host.
 *
 * The 'next_offset' field uses uint32_t (not a pointer) so that the struct is
 * exactly 12 bytes on both 32-bit x86 (production) and 64-bit x86_64/ARM64
 * (host-side testing).  It stores a byte offset from kheap_heap_base rather
 * than a raw pointer, so it works correctly even when the test buffer is
 * placed above the 4GB boundary by the host OS (e.g. macOS ARM64).
 *
 * kmalloc() returns a pointer to the usable memory region (header + 12).
 * kfree() locates the header at (ptr - 12) and marks it free.
 */
typedef struct block_header {
    uint32_t size;                  /* Usable size (excluding header) */
    uint32_t is_free;              /* 1 = free, 0 = allocated */
    uint32_t next_offset;          /* Byte offset from kheap_heap_base, or BH_NULL_OFFSET */
} block_header_t;

/* Accessor macros: convert between the uint32_t next_offset field and a
 * real pointer.
 *
 * next_offset stores a byte offset from the heap base (kheap_heap_base).
 * The sentinel value BH_NULL_OFFSET (0xFFFFFFFF) represents NULL.
 *
 * In production (32-bit), kheap_heap_base == KHEAP_START (0x00400000) and
 * the offset fits comfortably in 32 bits (heap is only 4MB).
 * In TESTING (64-bit), kheap_heap_base points to the static test buffer
 * which may be anywhere in the address space — the offset is still small
 * (< 4MB) so it fits in uint32_t.
 */
#define BH_NULL_OFFSET      0xFFFFFFFFu

/* kheap_heap_base is defined in kheap.c and used by the BH_NEXT/BH_SET_NEXT macros */
extern char *kheap_heap_base;

#define BH_NEXT(hdr) \
    ((hdr)->next_offset == BH_NULL_OFFSET \
        ? (block_header_t*)0 \
        : (block_header_t*)(kheap_heap_base + (hdr)->next_offset))

#define BH_SET_NEXT(hdr, p) \
    ((hdr)->next_offset = ((p) == (block_header_t*)0 \
        ? BH_NULL_OFFSET \
        : (uint32_t)((char*)(p) - kheap_heap_base)))

#define BLOCK_HEADER_SIZE  12       /* sizeof(block_header_t) */
#define SPLIT_THRESHOLD    28       /* BLOCK_HEADER_SIZE + 16 (minimum useful block) */

void     kheap_init(void);
void*    kmalloc(uint32_t size);
void     kfree(void* ptr);
uint32_t kheap_get_free_total(void);

#ifdef TESTING
extern block_header_t* kheap_free_list;
#endif

#endif /* KHEAP_H */
