#include "Vchiq.h"
#include "VcPlatform.h"
#include "VcLog.h"
#include "mailbox.h"
#include <Arduino.h>
#include <string.h>

// ----------------------------------------------------------------------------
// Constants
// ----------------------------------------------------------------------------

namespace {

const uint32_t kSlotSize        = 4096;
const uint32_t kSlotMask        = 4095;
const uint32_t kNumSlots        = 65;     // slot 0 = slot zero, 1..32 VideoCore, 33..64 ARM
const uint32_t kFragmentArea    = 4096;
const uint32_t kPageListOffset  = kNumSlots * kSlotSize + kFragmentArea;
const uint32_t kPageListSize    = 64;
const uint32_t kSharedSize      = kPageListOffset + 4096;

const uint32_t kMaxSlots        = 128;    // advertised in slot zero, whatever we really use
const uint32_t kMaxSlotsPerSide = 64;
const uint32_t kQueueSize       = 64;
const uint32_t kQueueMask       = 63;
const uint32_t kNumFragments    = 64;
const uint32_t kFragmentStride  = 64;

const uint32_t kTagVchiqInit    = 0x00048010;
const uint32_t kMagic           = 0x56434849u;   // 'V','C','H','I'
const uint16_t kVersion         = 8;
const uint16_t kVersionMin      = 3;

enum {
    MSG_PADDING      = 0,
    MSG_CONNECT      = 1,
    MSG_OPEN         = 2,
    MSG_OPENACK      = 3,
    MSG_CLOSE        = 4,
    MSG_DATA         = 5,
    MSG_BULK_RX      = 6,
    MSG_BULK_TX      = 7,
    MSG_BULK_RX_DONE = 8,
    MSG_BULK_TX_DONE = 9
};

inline uint32_t makeMsg(uint32_t type, uint32_t src, uint32_t dst) {
    return (type << 24) | (src << 12) | dst;
}
inline uint32_t msgType(uint32_t id) { return (id >> 24) & 0x3Fu; }
inline uint32_t msgSrc(uint32_t id)  { return (id >> 12) & 0xFFFu; }
inline uint32_t msgDst(uint32_t id)  { return id & 0xFFFu; }

// ARM doorbells. BELL0 = VideoCore -> ARM, BELL2 = ARM -> VideoCore.
inline volatile uint32_t *bell0() { return (volatile uint32_t *)(uintptr_t)(VC_PERIPHERAL_BASE + 0xB840u); }
inline volatile uint32_t *bell2() { return (volatile uint32_t *)(uintptr_t)(VC_PERIPHERAL_BASE + 0xB848u); }

void zeroWords(volatile uint8_t *base, uint32_t bytes) {
    volatile uint32_t *p = (volatile uint32_t *)base;
    for (uint32_t i = 0; i < bytes / 4; i++) p[i] = 0;
}

}  // namespace

// ----------------------------------------------------------------------------
// Shared-memory layout (must match the firmware's view exactly)
// ----------------------------------------------------------------------------

struct VchiqRemoteEvent {
    int32_t  armed;
    int32_t  fired;
    uint32_t unused;
};

struct VchiqSharedState {
    int32_t initialised;
    int32_t slot_first;
    int32_t slot_last;
    int32_t slot_sync;

    VchiqRemoteEvent trigger;
    int32_t tx_pos;

    VchiqRemoteEvent recycle;
    int32_t slot_queue_recycle;

    VchiqRemoteEvent sync_trigger;
    VchiqRemoteEvent sync_release;

    int32_t slot_queue[kQueueSize];
    int32_t debug[11];
};

struct VchiqSlotInfo {
    int16_t use_count;
    int16_t release_count;
};

struct VchiqSlotZero {
    int32_t  magic;
    uint16_t version;
    uint16_t version_min;
    int32_t  slot_zero_size;
    int32_t  slot_size;
    int32_t  max_slots;
    int32_t  max_slots_per_side;
    int32_t  platform_data[2];

    VchiqSharedState master;   // VideoCore
    VchiqSharedState slave;    // ARM (us)

    VchiqSlotInfo slots[kMaxSlots];
};

struct VchiqMsgHeader {
    int32_t  msgid;
    uint32_t size;             // payload bytes; the payload follows
};

struct VchiqOpenPayload {
    int32_t fourcc;
    int32_t client_id;
    int16_t version;
    int16_t version_min;
};

static_assert(sizeof(VchiqSharedState) == 372, "VCHIQ shared state layout changed");
static_assert(sizeof(VchiqSlotZero) == 1288, "VCHIQ slot zero layout changed");
static_assert(VC_MAX_SERVICES >= 1 && VC_MAX_SERVICES <= 4, "VC_MAX_SERVICES must be 1..4");
static_assert(VC_MAX_SERVICES * 2 * Vchiq::BulkDepth * kPageListSize <= 4096,
              "bulk page lists do not fit in the shared block");

// ----------------------------------------------------------------------------
// Construction / bring-up
// ----------------------------------------------------------------------------

Vchiq::Vchiq()
    : slotZero_(nullptr), slotBase_(nullptr), busAlias_(0), up_(false),
      localTxPos_(0), txData_(nullptr), slotQueueAvailable_(0),
      rxPos_(0), rxData_(nullptr), rxIndex_(0), connectRx_(false) {
    memset(&mem_, 0, sizeof(mem_));
    memset(svc_, 0, sizeof(svc_));
    memset(&stats_, 0, sizeof(stats_));
}

bool Vchiq::begin() {
    if (up_) return true;

    if (!allocateSharedMemory()) return false;
    initFragments();
    initSlotZero();

    if (!requestFirmwareInit()) return false;
    if (!waitForMaster()) return false;

    resetTransport();
    if (!connect()) return false;

    up_ = true;
    return true;
}

bool Vchiq::allocateSharedMemory() {
    if (!VcMemory::allocate(mem_, kSharedSize, kSlotSize)) {
        vcLog(VC_LOG_ERROR, "vchiq: shared memory allocation failed");
        return false;
    }
    slotZero_ = (volatile VchiqSlotZero *)(uintptr_t)mem_.arm;
    slotBase_ = (volatile uint8_t *)(uintptr_t)mem_.arm;
    busAlias_ = mem_.bus & 0xC0000000u;

    zeroWords(slotBase_, kSharedSize);
    vcShmSync();
    vcLogHex(VC_LOG_DEBUG, "vchiq: shared block bus address ", mem_.bus);
    return true;
}

void Vchiq::initFragments() {
    // The fragment list lives right after the last slot; each entry's first
    // word points at the next one (ARM addresses).
    uint32_t fragArm = mem_.arm + kNumSlots * kSlotSize;
    for (uint32_t i = 0; i < kNumFragments; i++) {
        volatile uint32_t *f = (volatile uint32_t *)(uintptr_t)(fragArm + i * kFragmentStride);
        *f = (i + 1 < kNumFragments) ? fragArm + (i + 1) * kFragmentStride : 0;
    }
    vcShmSync();
}

void Vchiq::initSlotZero() {
    slotZero_->magic              = (int32_t)kMagic;
    slotZero_->version            = kVersion;
    slotZero_->version_min        = kVersionMin;
    slotZero_->slot_zero_size     = sizeof(VchiqSlotZero);
    slotZero_->slot_size          = kSlotSize;
    slotZero_->max_slots          = kMaxSlots;
    slotZero_->max_slots_per_side = kMaxSlotsPerSide;

    slotZero_->platform_data[0]   = mem_.bus + kNumSlots * kSlotSize;   // fragments (bus address)
    slotZero_->platform_data[1]   = kNumFragments;

    // VideoCore = master: sync slot 1, data slots 2..32
    slotZero_->master.slot_sync   = 1;
    slotZero_->master.slot_first  = 2;
    slotZero_->master.slot_last   = 32;

    // ARM = slave: sync slot 33, data slots 34..64
    slotZero_->slave.slot_sync    = 33;
    slotZero_->slave.slot_first   = 34;
    slotZero_->slave.slot_last    = 64;

    slotZero_->slave.tx_pos       = 0;

    // 31 data slots available to the ARM side.
    slotZero_->slave.slot_queue_recycle = 31;
    for (uint32_t i = 0; i < 31; i++) {
        slotZero_->slave.slot_queue[i] = 34 + i;
    }

    // The sync slot starts as an empty PADDING message; sync_release starts fired.
    volatile VchiqMsgHeader *sync = (volatile VchiqMsgHeader *)(slotBase_ + 33 * kSlotSize);
    sync->msgid = (int32_t)makeMsg(MSG_PADDING, 0, 0);
    sync->size  = 0;
    slotZero_->slave.sync_release.fired = 1;

    slotZero_->slave.initialised  = 1;      // last
    vcShmSync();
}

bool Vchiq::requestFirmwareInit() {
    uint32_t request[1]  = { mem_.bus };
    uint32_t response[1] = { 0x12345678u };

    vcShmSync();
    int result = mbox_tag(kTagVchiqInit, request, 1, response, 1);

    if (result != 0) {
        vcLog(VC_LOG_ERROR, "vchiq: firmware init mailbox call failed");
        return false;
    }
    if (response[0] != 0) {
        vcLogHex(VC_LOG_ERROR, "vchiq: firmware rejected init, response ", response[0]);
        return false;
    }
    return true;
}

bool Vchiq::waitForMaster() {
    uint32_t start = micros();
    while ((uint32_t)(micros() - start) < 2000000u) {
        vcShmSync();
        if (slotZero_->master.initialised != 0) return true;
    }
    vcLog(VC_LOG_ERROR, "vchiq: timeout waiting for the VideoCore master");
    return false;
}

void Vchiq::resetTransport() {
    localTxPos_         = 0;
    txData_             = nullptr;
    slotQueueAvailable_ = (uint32_t)slotZero_->slave.slot_queue_recycle;
    rxPos_              = 0;
    rxData_             = nullptr;
    connectRx_          = false;
}

bool Vchiq::connect() {
    if (!queueMessage(makeMsg(MSG_CONNECT, 0, 0), nullptr, 0)) {
        vcLog(VC_LOG_ERROR, "vchiq: could not queue CONNECT");
        return false;
    }

    uint32_t start    = micros();
    uint32_t lastRing = start;

    while (!connectRx_) {
        poll();

        uint32_t now = micros();
        if ((uint32_t)(now - lastRing) > 200000u) {
            lastRing = now;
            // Re-publish and re-ring. Harmless, and covers a missed doorbell.
            slotZero_->slave.tx_pos = (int32_t)localTxPos_;
            vcShmSync();
            signalTrigger();
            volatile uint32_t b0 = *bell0();      // reading BELL0 acknowledges it
            (void)b0;
        }
        if ((uint32_t)(now - start) > 5000000u) {
            vcLog(VC_LOG_ERROR, "vchiq: timeout, no CONNECT from the VideoCore");
            return false;
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Signalling
// ----------------------------------------------------------------------------

void Vchiq::signalTrigger() {
    vcDmb();
    slotZero_->master.trigger.fired = 1;
    vcDsb();
    *bell2() = 0;
}

void Vchiq::signalRecycle() {
    vcDmb();
    slotZero_->master.recycle.fired = 1;
    vcDsb();
    *bell2() = 0;
}

// ----------------------------------------------------------------------------
// Transmit
// ----------------------------------------------------------------------------

volatile void *Vchiq::reserveSpace(uint32_t space, uint32_t timeoutUs) {
    uint32_t slotSpace = kSlotSize - (localTxPos_ & kSlotMask);

    if (space > slotSpace) {
        // Pad out the rest of this slot.
        volatile VchiqMsgHeader *pad =
            (volatile VchiqMsgHeader *)(txData_ + (localTxPos_ & kSlotMask));
        pad->msgid = (int32_t)makeMsg(MSG_PADDING, 0, 0);
        pad->size  = slotSpace - sizeof(VchiqMsgHeader);
        localTxPos_ += slotSpace;
        vcShmSync();
    }

    if ((localTxPos_ & kSlotMask) == 0) {
        // Need a fresh slot. Entry N of our queue is valid once N < available.
        uint32_t start = micros();
        for (;;) {
            vcShmSync();
            slotQueueAvailable_ = (uint32_t)slotZero_->slave.slot_queue_recycle;
            if ((int32_t)(slotQueueAvailable_ - (localTxPos_ >> 12)) > 0) break;
            if ((uint32_t)(micros() - start) > timeoutUs) return nullptr;
        }
        uint32_t idx = (uint32_t)slotZero_->slave.slot_queue[(localTxPos_ >> 12) & kQueueMask];
        if (idx < 1 || idx >= kNumSlots) return nullptr;
        txData_ = slotBase_ + idx * kSlotSize;
    }

    return (volatile void *)(txData_ + (localTxPos_ & kSlotMask));
}

bool Vchiq::queueMessage(uint32_t msgid, const void *data, uint32_t size) {
    uint32_t stride = (size + sizeof(VchiqMsgHeader) + 7u) & ~7u;
    if (stride > kSlotSize) return false;

    volatile VchiqMsgHeader *h = (volatile VchiqMsgHeader *)reserveSpace(stride, 1000000u);
    if (!h) return false;

    // Payload first...
    volatile uint8_t *dst = (volatile uint8_t *)h + sizeof(VchiqMsgHeader);
    const uint8_t *src = (const uint8_t *)data;
    for (uint32_t i = 0; i < size; i++) dst[i] = src[i];

    // ...then the header.
    h->size  = size;
    h->msgid = (int32_t)msgid;

    // Make the whole message visible before publishing the new tx_pos.
    vcDmb();
    localTxPos_ += stride;
    vcShmSync();

    slotZero_->slave.tx_pos = (int32_t)localTxPos_;
    vcShmSync();

    signalTrigger();
    return true;
}

// ----------------------------------------------------------------------------
// Receive
// ----------------------------------------------------------------------------

void Vchiq::releaseRxSlot() {
    // We never claim messages (callbacks copy what they need), so use_count is
    // still the initial 1 and a single release frees the slot.
    volatile VchiqSlotInfo *info = &slotZero_->slots[rxIndex_];
    info->release_count = info->release_count + 1;

    if (info->release_count == info->use_count) {
        uint32_t r = (uint32_t)slotZero_->master.slot_queue_recycle;
        slotZero_->master.slot_queue[r & kQueueMask] = (int32_t)rxIndex_;
        vcShmSync();
        slotZero_->master.slot_queue_recycle = (int32_t)(r + 1);
        signalRecycle();
    }
}

Vchiq::Service *Vchiq::serviceByPort(uint32_t localPort) {
    if (localPort >= 1 && localPort <= VC_MAX_SERVICES) {
        Service &s = svc_[localPort - 1];
        if (s.state != SvcFree) return &s;
    }
    return nullptr;
}

Vchiq::Service *Vchiq::serviceById(int8_t id) {
    if (id < 0 || id >= VC_MAX_SERVICES) return nullptr;
    return &svc_[id];
}

const Vchiq::Service *Vchiq::serviceById(int8_t id) const {
    if (id < 0 || id >= VC_MAX_SERVICES) return nullptr;
    return &svc_[id];
}

void Vchiq::handleMessage(uint32_t msgid, volatile uint8_t *payload, uint32_t size) {
    uint32_t type = msgType(msgid);
    uint32_t src  = msgSrc(msgid);
    uint32_t dst  = msgDst(msgid);

    stats_.messagesReceived++;

    switch (type) {
    case MSG_CONNECT:
        connectRx_ = true;
        break;

    case MSG_OPENACK: {
        Service *s = serviceByPort(dst);
        if (s && s->state == SvcOpening) {
            s->remotePort = (uint16_t)src;
            if (size >= 2) s->peerVersion = (int16_t)(payload[0] | (payload[1] << 8));
            s->state = SvcOpen;
        }
        break;
    }

    case MSG_CLOSE: {
        Service *s = serviceByPort(dst);
        if (s) s->state = SvcClosed;
        break;
    }

    case MSG_DATA: {
        Service *s = serviceByPort(dst);
        if (s && s->onData) s->onData(s->dataCtx, (const uint8_t *)payload, size);
        break;
    }

    case MSG_BULK_TX_DONE:
    case MSG_BULK_RX_DONE: {
        bool rx = (type == MSG_BULK_RX_DONE);
        Service *s = serviceByPort(dst);
        if (!s) break;
        BulkQueue &q = s->bulkQ[rx ? 1 : 0];
        if (q.tail == q.head) break;
        BulkSlot b = q.slot[q.head % BulkDepth];
        q.head++;

        int32_t actual = (size >= 4) ? *(volatile int32_t *)payload : 0;
        if (actual < 0) actual = 0;

        if (rx) {
            stats_.bulkRxDone++;
            vcCacheCleanInvalidateAll();      // the firmware just wrote to RAM behind the cache
        } else {
            stats_.bulkTxDone++;
        }
        if (s->onBulk) s->onBulk(s->bulkCtx, rx, b.context, (uint32_t)actual);
        break;
    }

    default:
        break;
    }
}

void Vchiq::parseRxSlots() {
    uint32_t remoteTx = (uint32_t)slotZero_->master.tx_pos;

    while (rxPos_ != remoteTx) {
        if (!rxData_) {
            rxIndex_ = (uint32_t)slotZero_->master.slot_queue[(rxPos_ >> 12) & kQueueMask];
            if (rxIndex_ < 1 || rxIndex_ >= kNumSlots) {
                vcLog(VC_LOG_ERROR, "vchiq: bad receive slot index");
                return;
            }
            rxData_ = slotBase_ + rxIndex_ * kSlotSize;
            slotZero_->slots[rxIndex_].use_count = 1;
            slotZero_->slots[rxIndex_].release_count = 0;
        }

        volatile VchiqMsgHeader *h =
            (volatile VchiqMsgHeader *)(rxData_ + (rxPos_ & kSlotMask));
        uint32_t msgid = (uint32_t)h->msgid;
        uint32_t size  = h->size;

        if (size > kSlotSize - sizeof(VchiqMsgHeader)) {
            vcLog(VC_LOG_ERROR, "vchiq: bad receive message size");
            return;
        }

        handleMessage(msgid, (volatile uint8_t *)h + sizeof(VchiqMsgHeader), size);

        rxPos_ += (size + sizeof(VchiqMsgHeader) + 7u) & ~7u;

        if ((rxPos_ & kSlotMask) == 0) {
            releaseRxSlot();
            rxData_ = nullptr;
        }
    }
}

void Vchiq::poll() {
    if (!slotZero_) return;
    vcShmSync();
    parseRxSlots();
}

// ----------------------------------------------------------------------------
// Services
// ----------------------------------------------------------------------------

int8_t Vchiq::openService(uint32_t serviceFourcc, int16_t version, int16_t versionMin,
                          DataFn onData, void *dataCtx,
                          BulkDoneFn onBulkDone, void *bulkCtx) {
    if (!up_) return InvalidService;

    int8_t id = InvalidService;
    for (int8_t i = 0; i < VC_MAX_SERVICES; i++) {
        if (svc_[i].state == SvcFree) { id = i; break; }
    }
    if (id == InvalidService) {
        vcLog(VC_LOG_ERROR, "vchiq: no free service slot");
        return InvalidService;
    }

    Service &s = svc_[id];
    memset(&s, 0, sizeof(s));
    s.state     = SvcOpening;
    s.localPort = (uint16_t)(id + 1);
    s.onData    = onData;
    s.dataCtx   = dataCtx;
    s.onBulk    = onBulkDone;
    s.bulkCtx   = bulkCtx;

    VchiqOpenPayload p;
    p.fourcc      = (int32_t)serviceFourcc;
    p.client_id   = 0;
    p.version     = version;
    p.version_min = versionMin;

    if (!queueMessage(makeMsg(MSG_OPEN, s.localPort, 0), &p, sizeof(p))) {
        vcLog(VC_LOG_ERROR, "vchiq: could not queue OPEN");
        s.state = SvcFree;
        return InvalidService;
    }

    uint32_t start = micros();
    while (s.state == SvcOpening) {
        poll();
        if ((uint32_t)(micros() - start) > 3000000u) {
            vcLog(VC_LOG_ERROR, "vchiq: timeout, no OPENACK");
            s.state = SvcFree;
            return InvalidService;
        }
    }
    if (s.state != SvcOpen) {
        vcLog(VC_LOG_ERROR, "vchiq: service refused (CLOSE received)");
        s.state = SvcFree;
        return InvalidService;
    }
    return id;
}

bool Vchiq::serviceOpen(int8_t id) const {
    const Service *s = serviceById(id);
    return s && s->state == SvcOpen;
}

int16_t Vchiq::peerVersion(int8_t id) const {
    const Service *s = serviceById(id);
    return s ? s->peerVersion : 0;
}

bool Vchiq::sendData(int8_t id, const void *data, uint32_t size) {
    Service *s = serviceById(id);
    if (!s || s->state != SvcOpen) return false;
    return queueMessage(makeMsg(MSG_DATA, s->localPort, s->remotePort), data, size);
}

// ----------------------------------------------------------------------------
// Bulk transfers
// ----------------------------------------------------------------------------

bool Vchiq::bulkSlotFree(int8_t id, bool receive) const {
    const Service *s = serviceById(id);
    if (!s || s->state != SvcOpen) return false;
    const BulkQueue &q = s->bulkQ[receive ? 1 : 0];
    return (q.tail - q.head) < BulkDepth;
}

uint32_t Vchiq::bulkInFlight(int8_t id, bool receive) const {
    const Service *s = serviceById(id);
    if (!s) return 0;
    const BulkQueue &q = s->bulkQ[receive ? 1 : 0];
    return q.tail - q.head;
}

bool Vchiq::bulk(int8_t id, bool receive, uint32_t address, uint32_t length, uint32_t context) {
    Service *s = serviceById(id);
    if (!s || s->state != SvcOpen) return false;

    BulkQueue &q = s->bulkQ[receive ? 1 : 0];
    if (q.tail - q.head >= BulkDepth) {
        vcLog(VC_LOG_ERROR, "vchiq: bulk queue full");
        return false;
    }
    uint32_t n = q.tail % BulkDepth;

    // Page lists live in the shared (uncached) block: for each service, 4 for
    // transfers to the firmware, then 4 for transfers from it.
    uint32_t listIndex = ((uint32_t)id * 2u + (receive ? 1u : 0u)) * BulkDepth + n;
    uint32_t listOff   = kPageListOffset + listIndex * kPageListSize;
    volatile uint32_t *pl = (volatile uint32_t *)(slotBase_ + listOff);

    uint32_t offset = address & 4095u;
    uint32_t pages  = (length + offset + 4095u) / 4096u;

    pl[0] = length;
    pl[1] = (receive ? 1u : 0u) | (offset << 16);                       // kind | offset
    pl[2] = ((address & 0x3FFFFFFFu & ~4095u) | busAlias_) | (pages - 1u);  // bus addr | (pages-1)

    uint32_t payload[2] = { mem_.bus + listOff, length };

    // queueMessage() cleans the whole D-cache, so the data is in RAM by now.
    if (!queueMessage(makeMsg(receive ? MSG_BULK_RX : MSG_BULK_TX, s->localPort, s->remotePort),
                      payload, 8)) {
        return false;
    }

    // Only record the transfer once the request really went out.
    q.slot[n].address = address;
    q.slot[n].length  = length;
    q.slot[n].context = context;
    q.tail++;
    if (receive) stats_.bulkRxStarted++; else stats_.bulkTxStarted++;
    return true;
}
