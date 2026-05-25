#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../kernel/kheap.h"
#include "../kernel/pmm.h"
#include "../kernel/paging.h"

extern uint16_t mock_vga_buffer[80*25];
extern int cursor_row;
extern int cursor_col;

int main(void) {
    pmm_init();
    paging_init();
    kheap_init();
    
    printf("kheap_free_list = %p\n", (void*)kheap_free_list);
    fflush(stdout);
    
    void *ptr = kmalloc(64);
    printf("ptr = %p\n", ptr);
    printf("kheap_free_list = %p (after kmalloc)\n", (void*)kheap_free_list);
    fflush(stdout);
    
    *((uint8_t*)ptr) = 0xAA;
    printf("wrote 0xAA\n");
    printf("kheap_free_list = %p (after write)\n", (void*)kheap_free_list);
    fflush(stdout);
    
    kfree(ptr);
    printf("kfree done\n");
    fflush(stdout);
    
    return 0;
}
