/**
 * Physical Memory Manager (PMM) - Bitmap Allocator Implementation
 *
 * Manages 16MB of physical memory as 4096 frames of 4KB each.
 * A static bitmap (512 bytes) tracks allocation state.
 *
 * Bitmap operations:
 *   byte_index = frame_index / 8
 *   bit_offset = frame_index % 8
 *   Set (allocate):  bitmap[byte_index] |=  (1 << bit_offset)
 *   Clear (free):    bitmap[byte_index] &= ~(1 << bit_offset)
 *   Test (is_used):  bitmap[byte_index] &   (1 << bit_offset)
 */
#include "pmm.h"

/* Bitmap: 512 bytes, each bit = one 4KB frame.
 * When TESTING is defined, remove 'static' so the bitmap is
 * accessible externally for host-side unit tests. */
#ifdef TESTING
uint8_t pmm_bitmap[PMM_BITMAP_SIZE];
#else
static uint8_t pmm_bitmap[PMM_BITMAP_SIZE];
#endif

/**
 * pmm_init - Initialize the physical memory manager.
 *
 * Clears all bitmap bits to 0 (all frames free), then marks
 * the first 2MB (frames 0-511) as reserved by setting their bits to 1.
 * After init, pmm_get_free_frame_count() returns 3584.
 */
void pmm_init(void) {
    uint32_t i;

    /* Clear entire bitmap: all frames free */
    for (i = 0; i < PMM_BITMAP_SIZE; i++) {
        pmm_bitmap[i] = 0;
    }

    /* Mark first 2MB as reserved (frames 0-511).
     * 512 frames / 8 bits per byte = 64 bytes to set to 0xFF */
    for (i = 0; i < PMM_RESERVED_FRAMES / 8; i++) {
        pmm_bitmap[i] = 0xFF;
    }
}

/**
 * pmm_alloc_frame - Allocate a single physical frame.
 *
 * Scans the bitmap byte-by-byte from the lowest index to find
 * the first 0-bit (free frame). Sets that bit to 1 and returns
 * the physical address (frame_index * 4096).
 *
 * Returns 0 if no free frame is available.
 */
uint32_t pmm_alloc_frame(void) {
    uint32_t i;
    uint32_t bit;

    for (i = 0; i < PMM_BITMAP_SIZE; i++) {
        /* Skip fully allocated bytes */
        if (pmm_bitmap[i] == 0xFF) {
            continue;
        }

        /* Find the first 0-bit in this byte */
        for (bit = 0; bit < 8; bit++) {
            if (!(pmm_bitmap[i] & (1 << bit))) {
                /* Mark frame as allocated */
                pmm_bitmap[i] |= (1 << bit);

                /* Calculate frame index and return physical address */
                uint32_t frame_index = i * 8 + bit;
                return frame_index * PMM_FRAME_SIZE;
            }
        }
    }

    /* No free frame found */
    return 0;
}

/**
 * pmm_free_frame - Free a previously allocated physical frame.
 *
 * Validates the address:
 *   - Must be 4KB-aligned
 *   - Must be within valid range (0 to 16MB - 4KB)
 *   - Must not be in the reserved region (frame index < 512)
 *   - Must not already be free (bit already 0)
 *
 * If any validation fails, takes no action.
 */
void pmm_free_frame(uint32_t physical_addr) {
    uint32_t frame_index;
    uint32_t byte_index;
    uint32_t bit_offset;

    /* Check 4KB alignment */
    if (physical_addr & (PMM_FRAME_SIZE - 1)) {
        return;
    }

    /* Check within valid range */
    if (physical_addr >= PMM_TOTAL_MEMORY) {
        return;
    }

    /* Calculate frame index */
    frame_index = physical_addr / PMM_FRAME_SIZE;

    /* Check not in reserved region */
    if (frame_index < PMM_RESERVED_FRAMES) {
        return;
    }

    /* Calculate bitmap position */
    byte_index = frame_index / 8;
    bit_offset = frame_index % 8;

    /* Check not already free */
    if (!(pmm_bitmap[byte_index] & (1 << bit_offset))) {
        return;
    }

    /* Clear the bit to mark frame as free */
    pmm_bitmap[byte_index] &= ~(1 << bit_offset);
}

/**
 * pmm_get_free_frame_count - Count all free frames.
 *
 * Iterates through the entire bitmap and counts bits set to 0.
 * After pmm_init(), returns 3584 (4096 total - 512 reserved).
 */
uint32_t pmm_get_free_frame_count(void) {
    uint32_t count = 0;
    uint32_t i;
    uint32_t bit;

    for (i = 0; i < PMM_BITMAP_SIZE; i++) {
        /* If byte is 0x00, all 8 frames are free */
        if (pmm_bitmap[i] == 0x00) {
            count += 8;
            continue;
        }
        /* If byte is 0xFF, no frames are free */
        if (pmm_bitmap[i] == 0xFF) {
            continue;
        }
        /* Count individual free bits */
        for (bit = 0; bit < 8; bit++) {
            if (!(pmm_bitmap[i] & (1 << bit))) {
                count++;
            }
        }
    }

    return count;
}
