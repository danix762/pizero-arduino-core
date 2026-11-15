#include "VcMemory.h"
#include "VcLog.h"
#include "mailbox.h"
#include <string.h>

namespace {
const uint32_t kTagAllocate = 0x0003000C;
const uint32_t kTagLock     = 0x0003000D;
const uint32_t kTagUnlock   = 0x0003000E;
const uint32_t kTagRelease  = 0x0003000F;
}

bool VcMemory::allocate(VcMemBlock &block, uint32_t size, uint32_t align, uint32_t flags) {
    memset(&block, 0, sizeof(block));

    uint32_t request[3]  = { size, align, flags };
    uint32_t response[1] = { 0 };
    if (mbox_tag(kTagAllocate, request, 3, response, 1) != 0 || response[0] == 0) {
        vcLog(VC_LOG_ERROR, "vcmem: allocate failed");
        return false;
    }
    uint32_t handle = response[0];

    uint32_t lockRequest[1]  = { handle };
    uint32_t lockResponse[1] = { 0 };
    if (mbox_tag(kTagLock, lockRequest, 1, lockResponse, 1) != 0 || lockResponse[0] == 0) {
        vcLog(VC_LOG_ERROR, "vcmem: lock failed");
        uint32_t relResponse[1] = { 0 };
        mbox_tag(kTagRelease, lockRequest, 1, relResponse, 1);
        return false;
    }

    block.handle = handle;
    block.bus    = lockResponse[0];
    block.arm    = lockResponse[0] & 0x3FFFFFFFu;
    block.size   = size;
    return true;
}

void VcMemory::release(VcMemBlock &block) {
    if (block.handle == 0) return;
    uint32_t request[1]  = { block.handle };
    uint32_t response[1] = { 0 };
    mbox_tag(kTagUnlock, request, 1, response, 1);
    response[0] = 0;
    mbox_tag(kTagRelease, request, 1, response, 1);
    memset(&block, 0, sizeof(block));
}
