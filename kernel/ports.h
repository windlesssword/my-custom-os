#ifndef PORTS_H
#define PORTS_H

#include "types.h"

#ifdef TESTING
/* Mock I/O for testing */
typedef struct {
    uint16_t port;
    uint8_t value;
} io_record_t;

static io_record_t io_log[256];
static int io_log_count = 0;

static inline void outb(uint16_t port, uint8_t val) {
    io_log[io_log_count++] = (io_record_t){port, val};
}

static inline uint8_t inb(uint16_t port) {
    (void)port;
    return 0;
}
#else
/* Real hardware I/O */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
#endif

#endif /* PORTS_H */
