#ifndef MMAL_H
#define MMAL_H

#include <stdint.h>
#include "VcConfig.h"
#include "Vchiq.h"

// MMAL packs four-character codes LITTLE-endian (first character in the LOW
// byte). That is the opposite of VC_FOURCC, which VCHIQ service codes use.
#define MMAL_FOURCC(a, b, c, d) \
    ((uint32_t)(uint8_t)(a) | ((uint32_t)(uint8_t)(b) << 8) | \
     ((uint32_t)(uint8_t)(c) << 16) | ((uint32_t)(uint8_t)(d) << 24))

#define MMAL_ENCODING_H264 MMAL_FOURCC('H', '2', '6', '4')
#define MMAL_ENCODING_I420 MMAL_FOURCC('I', '4', '2', '0')

enum { MMAL_PORT_CONTROL = 1, MMAL_PORT_INPUT = 2, MMAL_PORT_OUTPUT = 3 };
enum { MMAL_ES_VIDEO = 3 };
enum { MMAL_BUFFER_FLAG_EOS = 1 };

// Human readable name of an MMAL status code (names from memory of the Linux
// header; 0 = success, 3 = invalid argument).
const char *mmalStatusName(uint32_t status);

// One port of a component, as the firmware describes it. Read it with
// Mmal::getPort(), change the fields you care about, write it back with
// Mmal::setPort(). Never build one from scratch.
struct MmalPort {
    uint32_t component;                 // component handle
    uint32_t handle;                    // port handle
    uint32_t type;                      // MMAL_PORT_INPUT / OUTPUT / CONTROL
    uint32_t index;
    bool     enabled;
    uint32_t bufferNumMin, bufferSizeMin, bufferAlignMin;
    uint32_t bufferNumRec, bufferSizeRec;
    uint32_t bufferNum, bufferSize;     // what we ask for / what is in effect
    uint32_t esType, encoding, variant, bitrate, flags;
    uint32_t width, height, cropX, cropY, cropWidth, cropHeight;
    uint32_t frameRateNum, frameRateDen, aspectNum, aspectDen, colorSpace;
};

// A buffer the caller owns and lends to a port.
//
//   Free          nobody is using it
//   WithFirmware  queued on a port (or being consumed)
//   Receiving     the firmware returned it filled and the data is being DMA'd in
//   Filled        output data is ready: 'length' bytes, 'flags', 'sequence'
//
// Input buffers go Free -> WithFirmware -> Free. Output buffers go
// Free -> WithFirmware -> Receiving -> Filled, and the caller sets them Free again
// (or hands them straight back with sendBuffer()).
struct MmalBuffer {
    enum State { Free = 0, WithFirmware, Receiving, Filled };

    uint32_t addr;          // ARM address; identity mapped, 4-byte aligned
    uint32_t size;          // capacity in bytes
    uint32_t length;        // valid bytes
    uint32_t flags;         // MMAL_BUFFER_FLAG_*
    uint32_t sequence;      // order in which output buffers became Filled
    volatile uint8_t state;
    bool     onInputPort;   // true while queued on an input port
    int8_t   index;         // slot in the Mmal table (set by attachBuffer)

    void init(uint32_t a, uint32_t s) {
        addr = a; size = s; length = 0; flags = 0; sequence = 0;
        state = Free; onInputPort = false; index = -1;
    }
};

struct MmalFormatEvent {
    uint32_t bufferSizeMin, bufferNumMin, bufferSizeRec, bufferNumRec;
    uint32_t encoding, width, height, cropWidth, cropHeight;
    uint32_t frameRateNum, frameRateDen;    // 0 if the event did not carry them
};

struct MmalStats {
    uint32_t buffersSent, buffersReturned;
    uint32_t inputsReturned, sinkReturned, sinkErrors;
    uint32_t bufferErrors, bulkErrors;
    uint32_t events, unexpected;
};

// MMAL client on top of a Vchiq link. Cooperative: replies and events are
// processed when poll() (or any call that waits) runs.
class Mmal {
public:
    explicit Mmal(Vchiq &link);

    bool begin();                           // opens the "mmal" service
    bool isOpen() const;
    void poll() { link_.poll(); }
    bool bulkIdle() const;                  // no bulk transfer in flight in either direction

    // ---- components ----
    bool createComponent(const char *name, uint32_t &handle,
                         uint32_t *inputs = nullptr, uint32_t *outputs = nullptr);
    bool enableComponent(uint32_t handle);
    bool disableComponent(uint32_t handle);
    bool destroyComponent(uint32_t handle);

    // ---- ports ----
    bool getPort(uint32_t component, uint32_t type, uint32_t index, MmalPort &port);
    bool setPort(MmalPort &port);           // sends, then re-reads what the firmware kept
    bool enablePort(const MmalPort &port);
    bool disablePort(const MmalPort &port);
    bool flushPort(const MmalPort &port);

    // A "sink" is a component that consumes data (the renderer). A buffer it
    // returns is simply free again, it never carries data back.
    void addSink(uint32_t component);

    // ---- buffers ----
    bool attachBuffer(MmalBuffer &b);       // registers it; assigns b.index
    // Hand a buffer to a port. For input ports 'length' bytes follow by bulk
    // transfer. Returns false (and changes nothing) if no bulk slot is free;
    // try again after the next poll().
    bool sendBuffer(const MmalPort &port, MmalBuffer &b, uint32_t length, uint32_t flags);

    // ---- events ----
    bool takeFormatChanged(MmalFormatEvent &ev);   // true once per event

    // Forget buffers, sinks, pending events. Call after destroying components.
    void reset();

    const MmalStats &stats() const { return stats_; }

private:
    const uint8_t *request(uint32_t len, uint32_t type, uint32_t timeoutMs = 2000);
    bool statusOk(const uint8_t *reply, const char *what);
    bool componentCommand(uint32_t type, uint32_t handle, const char *what);
    bool portAction(const MmalPort &port, uint32_t action, const char *what);
    bool readPort(uint32_t component, uint32_t type, uint32_t index, MmalPort &port);

    void onData(const uint8_t *data, uint32_t size);
    void onBufferToHost(const uint8_t *m, uint32_t size);
    void onEvent(const uint8_t *m, uint32_t size);
    void onBulkDone(bool receive, uint32_t context, uint32_t actual);
    void finishBuffer(MmalBuffer &b);
    MmalBuffer *bufferForContext(uint32_t ctx);
    bool isSink(uint32_t component) const;

    static void dataThunk(void *ctx, const uint8_t *data, uint32_t size);
    static void bulkThunk(void *ctx, bool receive, uint32_t context, uint32_t actual);

    Vchiq   &link_;
    int8_t   svc_;

    alignas(4) uint8_t tx_[512];
    alignas(4) uint8_t reply_[512];
    alignas(4) uint8_t bufMsg_[24 + 272];
    uint32_t replyLen_;
    volatile bool replyReady_;
    volatile uint32_t pending_;
    uint32_t ctx_;

    MmalBuffer *buffers_[VC_MMAL_MAX_BUFFERS];
    uint8_t     nBuffers_;
    uint32_t    sinks_[2];
    uint8_t     nSinks_;
    uint32_t    fillSeq_;

    bool            formatPending_;
    MmalFormatEvent formatEvent_;

    MmalStats stats_;
};

#endif
