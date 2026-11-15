#ifndef VC_MEMORY_H
#define VC_MEMORY_H

#include <stdint.h>

// A block of VideoCore-owned memory that the ARM can also touch.
//   arm  : address the ARM uses (identity mapped)
//   bus  : address the VideoCore uses, exactly as the firmware returned it
struct VcMemBlock {
    uint32_t handle;
    uint32_t arm;
    uint32_t bus;
    uint32_t size;
};

class VcMemory {
public:
    // direct | coherent | zero -- what the working sketch used
    static const uint32_t FlagsDefault = 0x1C;

    static bool allocate(VcMemBlock &block, uint32_t size,
                         uint32_t align = 4096, uint32_t flags = FlagsDefault);
    static void release(VcMemBlock &block);
};

#endif
