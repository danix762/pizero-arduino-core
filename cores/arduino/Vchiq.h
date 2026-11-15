#ifndef VCHIQ_H
#define VCHIQ_H

#include <stdint.h>
#include <stddef.h>
#include "VcConfig.h"
#include "VcMemory.h"

// VCHIQ service codes pack the FIRST character into the HIGH byte.
// (MMAL's own message magic packs the other way round -- see Mmal.h.)
#define VC_FOURCC(a, b, c, d) \
    (((uint32_t)(uint8_t)(a) << 24) | ((uint32_t)(uint8_t)(b) << 16) | \
     ((uint32_t)(uint8_t)(c) << 8)  |  (uint32_t)(uint8_t)(d))

struct VchiqSlotZero;   // shared-memory layout, private to Vchiq.cpp

struct VchiqStats {
    uint32_t messagesReceived;
    uint32_t bulkTxStarted, bulkTxDone;
    uint32_t bulkRxStarted, bulkRxDone;
};

// Transport to the VideoCore firmware.
//
//   Vchiq link;
//   link.begin();                                   // once
//   int8_t svc = link.openService(VC_FOURCC('m','m','a','l'), 15, 10, onData, ctx);
//   link.sendData(svc, msg, len);
//   for (;;) link.poll();                           // replies arrive in the callbacks
//
// Cooperative: nothing happens unless poll() is called.
class Vchiq {
public:
    typedef void (*DataFn)(void *ctx, const uint8_t *data, uint32_t size);
    typedef void (*BulkDoneFn)(void *ctx, bool receive, uint32_t context, uint32_t actual);

    static const int8_t  InvalidService = -1;
    static const uint8_t BulkDepth      = 4;    // bulk transfers in flight per service and direction

    Vchiq();

    // Allocates the shared block, starts the firmware side, waits for CONNECT.
    bool begin();
    bool isUp() const { return up_; }

    // Returns a service id, or InvalidService.
    int8_t openService(uint32_t serviceFourcc, int16_t version, int16_t versionMin,
                       DataFn onData, void *dataCtx,
                       BulkDoneFn onBulkDone = nullptr, void *bulkCtx = nullptr);
    bool   serviceOpen(int8_t id) const;
    int16_t peerVersion(int8_t id) const;

    bool sendData(int8_t id, const void *data, uint32_t size);

    // Ask the firmware to DMA 'length' bytes (multiple of 4) to/from 'address'.
    // 'context' comes back in the BulkDoneFn. Completion order per direction is FIFO.
    bool bulk(int8_t id, bool receive, uint32_t address, uint32_t length, uint32_t context);
    bool bulkSlotFree(int8_t id, bool receive) const;
    uint32_t bulkInFlight(int8_t id, bool receive) const;

    void poll();

    const VchiqStats &stats() const { return stats_; }

private:
    enum SvcState { SvcFree = 0, SvcOpening, SvcOpen, SvcClosed };

    struct BulkSlot  { uint32_t address, length, context; };
    struct BulkQueue { BulkSlot slot[BulkDepth]; uint32_t head, tail; };
    struct Service {
        uint8_t     state;
        uint16_t    localPort;
        uint16_t    remotePort;
        int16_t     peerVersion;
        DataFn      onData;
        void       *dataCtx;
        BulkDoneFn  onBulk;
        void       *bulkCtx;
        BulkQueue   bulkQ[2];           // [0] = to firmware, [1] = from firmware
    };

    bool allocateSharedMemory();
    void initFragments();
    void initSlotZero();
    bool requestFirmwareInit();
    bool waitForMaster();
    void resetTransport();
    bool connect();

    void signalTrigger();
    void signalRecycle();
    volatile void *reserveSpace(uint32_t space, uint32_t timeoutUs);
    bool queueMessage(uint32_t msgid, const void *data, uint32_t size);
    void releaseRxSlot();
    void handleMessage(uint32_t msgid, volatile uint8_t *payload, uint32_t size);
    void parseRxSlots();

    Service *serviceByPort(uint32_t localPort);
    Service *serviceById(int8_t id);
    const Service *serviceById(int8_t id) const;

    VcMemBlock           mem_;
    volatile VchiqSlotZero *slotZero_;
    volatile uint8_t    *slotBase_;
    uint32_t             busAlias_;
    bool                 up_;

    uint32_t             localTxPos_;
    volatile uint8_t    *txData_;
    uint32_t             slotQueueAvailable_;

    uint32_t             rxPos_;
    volatile uint8_t    *rxData_;
    uint32_t             rxIndex_;
    bool                 connectRx_;

    Service              svc_[VC_MAX_SERVICES];
    VchiqStats           stats_;
};

#endif
