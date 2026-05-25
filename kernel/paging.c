/**
 * Paging System - Two-level page table implementation
 *
 * Sets up identity mapping for the first 4MB of physical memory
 * so the kernel continues to execute correctly after paging is enabled.
 *
 * The page directory and initial page table are statically allocated
 * with 4KB alignment (required by x86 hardware). CR3/CR0 hardware
 * operations are guarded by #ifndef TESTING so that page table logic
 * can be unit-tested on the host machine.
 */
#include "paging.h"
#include "pmm.h"

/**
 * Page directory: 1024 entries, each pointing to a page table.
 * Page table 0: covers virtual addresses 0x00000000 - 0x003FFFFF (first 4MB).
 *
 * In TESTING mode, these are non-static so tests can inspect them.
 * In production mode, they are static (internal linkage).
 */
#ifdef TESTING
uint32_t page_directory[1024] __attribute__((aligned(4096)));
uint32_t page_table_0[1024] __attribute__((aligned(4096)));

/**
 * Pool of page tables for testing.
 *
 * On a 64-bit host, we cannot cast a uint32_t physical address to a
 * pointer (addresses are 8 bytes). Instead, we use a static pool of
 * page tables indexed sequentially. The page directory entry stores
 * the actual pointer to the test page table (cast to uint32_t on
 * 32-bit, or we use the pool index approach).
 *
 * We store the real host pointer in a lookup table keyed by the
 * physical address returned by pmm_alloc_frame().
 */
#define TEST_PT_POOL_SIZE 16
static uint32_t test_page_tables[TEST_PT_POOL_SIZE][1024] __attribute__((aligned(4096)));
int test_pt_next = 0;

/* Mapping from physical address (from pmm_alloc_frame) to pool index */
static uint32_t test_pt_phys_addrs[TEST_PT_POOL_SIZE];
#else
static uint32_t page_directory[1024] __attribute__((aligned(4096)));
static uint32_t page_table_0[1024] __attribute__((aligned(4096)));
#endif

/**
 * paging_init - Set up identity mapping and enable paging.
 *
 * 1. Clears the page directory (all entries not present).
 * 2. Fills page_table_0 with identity mapping for frames 0-1023
 *    (virtual address == physical address for first 4MB).
 * 3. Sets page_directory[0] to point to page_table_0.
 * 4. Loads CR3 with the page directory address.
 * 5. Sets CR0.PG (bit 31) to enable paging.
 *
 * After this function returns, all memory accesses go through
 * the MMU. The identity mapping ensures the kernel, VGA buffer,
 * stack, and other low-memory structures remain accessible.
 */
void paging_init(void) {
    uint32_t i;

#ifdef TESTING
    /* Reset the page table pool so tests can reinitialize cleanly */
    test_pt_next = 0;
#endif

    /* Clear page directory: all entries not present */
    for (i = 0; i < 1024; i++) {
        page_directory[i] = 0;
    }

    /* Fill page_table_0 with identity mapping for first 4MB.
     * Each entry maps virtual page i to physical frame i.
     * Flags: Present + Read/Write (kernel can read and write). */
    for (i = 0; i < 1024; i++) {
        page_table_0[i] = (i * 4096) | PAGE_PRESENT | PAGE_RW;
    }

    /* Point page_directory[0] to page_table_0 with Present + RW flags.
     * The upper 20 bits hold the 4KB-aligned physical address of the table.
     * Cast through unsigned long to avoid truncation warnings on 64-bit hosts. */
    page_directory[0] = ((uint32_t)(unsigned long)page_table_0) | PAGE_PRESENT | PAGE_RW;

#ifndef TESTING
    /* Load page directory address into CR3 */
    __asm__ volatile("mov %%eax, %%cr3" :: "a"(page_directory));

    /* Enable paging: set bit 31 (PG) of CR0 */
    uint32_t cr0;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000;
    __asm__ volatile("mov %0, %%cr0" :: "r"(cr0));
#endif
}

/**
 * get_page_table_ptr - Get a usable pointer to a page table.
 *
 * In production mode (32-bit kernel with identity mapping), the physical
 * address stored in the PDE can be used directly as a pointer.
 *
 * In TESTING mode (64-bit host), physical addresses from pmm_alloc_frame()
 * are just uint32_t values that cannot be dereferenced. We look up the
 * corresponding test pool entry instead.
 */
#ifdef TESTING
static uint32_t* get_page_table_ptr(uint32_t pde_value) {
    uint32_t phys_addr = pde_value & 0xFFFFF000;

    /* Check if this is page_table_0 (PD entry 0) */
    if (phys_addr == ((uint32_t)(unsigned long)page_table_0)) {
        return page_table_0;
    }

    /* Look up in the test pool */
    for (int i = 0; i < test_pt_next; i++) {
        if (test_pt_phys_addrs[i] == phys_addr) {
            return test_page_tables[i];
        }
    }

    return (uint32_t*)0;
}
#endif

/**
 * paging_map_page - Map a virtual address to a physical address.
 *
 * Extracts the page directory index (bits 31-22) and page table index
 * (bits 21-12) from the virtual address. If no page table exists for
 * the target 4MB region, allocates a new one via pmm_alloc_frame().
 * Sets the page table entry to establish the mapping.
 *
 * Both virtual_addr and physical_addr are masked to 4KB alignment
 * internally, so callers do not need to pre-align addresses.
 *
 * Returns 0 on success, -1 on failure (out of physical memory).
 */
int paging_map_page(uint32_t virtual_addr, uint32_t physical_addr, uint32_t flags) {
    uint32_t pd_index;
    uint32_t pt_index;
    uint32_t *page_table;

    /* Extract page directory and page table indices */
    pd_index = virtual_addr >> 22;
    pt_index = (virtual_addr >> 12) & 0x3FF;

    /* Mask lower 12 bits for alignment tolerance */
    virtual_addr &= 0xFFFFF000;
    physical_addr &= 0xFFFFF000;

    (void)virtual_addr; /* virtual_addr not needed after index extraction */

    /* If no page table exists for this 4MB region, allocate one */
    if (!(page_directory[pd_index] & PAGE_PRESENT)) {
        uint32_t frame_addr = pmm_alloc_frame();
        if (frame_addr == 0) {
            return -1; /* Out of physical memory */
        }

#ifdef TESTING
        /* In testing mode, use the static pool instead of the physical address */
        if (test_pt_next >= TEST_PT_POOL_SIZE) {
            return -1; /* Pool exhausted */
        }
        page_table = test_page_tables[test_pt_next];
        test_pt_phys_addrs[test_pt_next] = frame_addr;
        test_pt_next++;
#else
        /* In production mode, identity mapping allows direct pointer use */
        page_table = (uint32_t*)frame_addr;
#endif

        /* Zero-fill all 1024 entries of the new page table */
        uint32_t i;
        for (i = 0; i < 1024; i++) {
            page_table[i] = 0;
        }

        /* Set page directory entry to point to the new page table */
        page_directory[pd_index] = frame_addr | PAGE_PRESENT | PAGE_RW;
    }

    /* Get the page table pointer */
#ifdef TESTING
    page_table = get_page_table_ptr(page_directory[pd_index]);
    if (!page_table) {
        return -1;
    }
#else
    page_table = (uint32_t*)(page_directory[pd_index] & 0xFFFFF000);
#endif

    /* Set the page table entry */
    page_table[pt_index] = physical_addr | flags | PAGE_PRESENT;

    return 0;
}

/**
 * paging_unmap_page - Remove a virtual-to-physical mapping.
 *
 * Clears the page table entry for the given virtual address to 0,
 * effectively removing the mapping. Executes invlpg to invalidate
 * the TLB entry (guarded by #ifndef TESTING).
 *
 * If the page directory entry is not present (no page table exists
 * for this 4MB region), returns immediately without action.
 */
void paging_unmap_page(uint32_t virtual_addr) {
    uint32_t pd_index;
    uint32_t pt_index;
    uint32_t *page_table;

    /* Extract page directory and page table indices */
    pd_index = virtual_addr >> 22;
    pt_index = (virtual_addr >> 12) & 0x3FF;

    /* If no page table exists for this region, nothing to unmap */
    if (!(page_directory[pd_index] & PAGE_PRESENT)) {
        return;
    }

    /* Get the page table pointer */
#ifdef TESTING
    page_table = get_page_table_ptr(page_directory[pd_index]);
    if (!page_table) {
        return;
    }
#else
    page_table = (uint32_t*)(page_directory[pd_index] & 0xFFFFF000);
#endif

    /* Clear the page table entry */
    page_table[pt_index] = 0;

    /* Invalidate TLB entry for this virtual address */
#ifndef TESTING
    __asm__ volatile("invlpg (%0)" :: "r"(virtual_addr) : "memory");
#endif
}

/**
 * paging_get_physical - Query the physical address for a virtual address.
 *
 * Walks the two-level page table structure:
 *   1. Check if the page directory entry is present
 *   2. Check if the page table entry is present
 *   3. Return the physical address (PTE upper 20 bits | page offset)
 *
 * Returns 0 if the page is not mapped (PDE or PTE not present).
 */
uint32_t paging_get_physical(uint32_t virtual_addr) {
    uint32_t pd_index;
    uint32_t pt_index;
    uint32_t *page_table;

    /* Extract page directory and page table indices */
    pd_index = virtual_addr >> 22;
    pt_index = (virtual_addr >> 12) & 0x3FF;

    /* Check if page directory entry is present */
    if (!(page_directory[pd_index] & PAGE_PRESENT)) {
        return 0;
    }

    /* Get the page table pointer */
#ifdef TESTING
    page_table = get_page_table_ptr(page_directory[pd_index]);
    if (!page_table) {
        return 0;
    }
#else
    page_table = (uint32_t*)(page_directory[pd_index] & 0xFFFFF000);
#endif

    /* Check if page table entry is present */
    if (!(page_table[pt_index] & PAGE_PRESENT)) {
        return 0;
    }

    /* Return physical address with page offset */
    return (page_table[pt_index] & 0xFFFFF000) | (virtual_addr & 0xFFF);
}
