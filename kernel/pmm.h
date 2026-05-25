/**
 * Physical Memory Manager (PMM) - Bitmap Allocator
 *
 * Tracks 4096 physical frames (4KB each) across 16MB of memory.
 * Uses a bitmap where each bit represents one frame:
 *   0 = free, 1 = allocated/reserved.
 *
 * The first 2MB (frames 0-511) are reserved for bootloader, kernel,
 * VGA buffer, stack, and other hardware-reserved areas.
 */
#ifndef PMM_H
#define PMM_H

#include "types.h"

#define PMM_TOTAL_MEMORY    0x1000000   /* 16MB */
#define PMM_FRAME_SIZE      0x1000      /* 4KB */
#define PMM_TOTAL_FRAMES    4096        /* 16MB / 4KB */
#define PMM_BITMAP_SIZE     512         /* 4096 / 8 */
#define PMM_RESERVED_FRAMES 512         /* First 2MB reserved */

void     pmm_init(void);
uint32_t pmm_alloc_frame(void);
void     pmm_free_frame(uint32_t physical_addr);
uint32_t pmm_get_free_frame_count(void);

#ifdef TESTING
extern uint8_t pmm_bitmap[PMM_BITMAP_SIZE];
#endif

#endif /* PMM_H */
