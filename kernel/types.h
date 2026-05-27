#ifndef TYPES_H
#define TYPES_H

typedef unsigned char      uint8_t;
typedef unsigned short     uint16_t;
typedef unsigned int       uint32_t;

/* uintptr_t: unsigned integer type capable of holding a pointer value.
 * On 32-bit i686 (production): same as uint32_t.
 * On 64-bit host (TESTING): provided by <stdint.h> included separately. */
#ifndef TESTING
typedef uint32_t           uintptr_t;
#endif

#endif /* TYPES_H */
