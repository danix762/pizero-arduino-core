#ifndef VC_PLATFORM_H
#define VC_PLATFORM_H

// CPU barriers and cache maintenance for the ARM1176 (ARMv6) in the BCM2835.

#include <stdint.h>
#include "VcConfig.h"

#if defined(__arm__)

static inline void vcDmb() {
    // ARMv6 has no DMB instruction; this is the CP15 data memory barrier.
    asm volatile("mcr p15, 0, %0, c7, c10, 5" :: "r"(0) : "memory");
}

static inline void vcDsb() {
    // CP15 data synchronisation barrier / drain write buffer.
    asm volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");
}

static inline void vcCacheCleanInvalidateAll() {
    // Full D-cache clean + invalidate (single core, so this is safe).
    asm volatile("mcr p15, 0, %0, c7, c14, 0" :: "r"(0) : "memory");
    vcDsb();
}

#else   // building on a PC just to check syntax

static inline void vcDmb() {}
static inline void vcDsb() {}
static inline void vcCacheCleanInvalidateAll() {}

#endif

// Call before the VideoCore reads what we wrote, and before we read what it wrote.
static inline void vcShmSync() {
#if VC_SHM_FULL_FLUSH
    vcCacheCleanInvalidateAll();
#endif
    vcDsb();
}

#endif
