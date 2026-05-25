/**
 * Paging System - Two-level page table management
 *
 * Implements x86 two-level paging with identity mapping for the
 * first 4MB. Provides functions to map/unmap virtual addresses
 * and query the current virtual-to-physical translation.
 *
 * Page entry format (both PDE and PTE):
 *   Bits 31-12: Physical address (4KB-aligned)
 *   Bits 11-0:  Flags (Present, Read/Write, User/Supervisor, etc.)
 *
 * Virtual address decomposition:
 *   Bits 31-22: Page Directory index (0-1023)
 *   Bits 21-12: Page Table index (0-1023)
 *   Bits 11-0:  Page offset (0-4095)
 */
#ifndef PAGING_H
#define PAGING_H

#include "types.h"

/* Page entry flags */
#define PAGE_PRESENT    0x001
#define PAGE_RW         0x002
#define PAGE_USER       0x004

void     paging_init(void);
int      paging_map_page(uint32_t virtual_addr, uint32_t physical_addr, uint32_t flags);
void     paging_unmap_page(uint32_t virtual_addr);
uint32_t paging_get_physical(uint32_t virtual_addr);

#ifdef TESTING
extern uint32_t page_directory[1024];
extern uint32_t page_table_0[1024];
extern int test_pt_next;
#endif

#endif /* PAGING_H */
