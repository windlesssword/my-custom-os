#ifndef TIMER_H
#define TIMER_H

#include "types.h"

/* PIT constants */
#define PIT_FREQUENCY       1193182   /* PIT internal clock frequency (Hz) */
#define TIMER_HZ            100       /* Target interrupt frequency: 100Hz = every 10ms */
#define PIT_DIVISOR         (PIT_FREQUENCY / TIMER_HZ)  /* = 11932 */

/* PIT I/O ports */
#define PIT_CHANNEL0_DATA   0x40      /* Channel 0 data port */
#define PIT_COMMAND         0x43      /* Command register */

/* PIT command byte: Channel 0, lobyte/hibyte, Mode 3 (square wave) */
#define PIT_CMD_BYTE        0x36

/* Public interface */
void timer_init(void);

#ifdef TESTING
extern uint32_t timer_ticks;
#endif

#endif /* TIMER_H */
