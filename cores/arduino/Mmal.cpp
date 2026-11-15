#include "Mmal.h"
#include "VcLog.h"
#include <Arduino.h>
#include <string.h>

namespace {

const uint32_t kMagic      = 0x6C616D6Du;     // "mmal", first character in the low byte
const uint32_t kBufCtxBase = 0x10000000u;     // context = kBufCtxBase + buffer index
const uint32_t kBfhSize    = 272;             // buffer-from-host payload, padded: 268 would be silently ignored

// Message types
enum {
    MSG_COMPONENT_CREATE  = 4,
    MSG_COMPONENT_DESTROY = 5,
    MSG_COMPONENT_ENABLE  = 6,
    MSG_COMPONENT_DISABLE = 7,
    MSG_PORT_INFO_GET     = 8,
    MSG_PORT_INFO_SET     = 9,
    MSG_PORT_ACTION       = 10,
    MSG_BUFFER_FROM_HOST  = 11,
    MSG_BUFFER_TO_HOST    = 12,
    MSG_EVENT_TO_HOST     = 16
};

enum { ACTION_ENABLE = 1, ACTION_DISABLE = 2, ACTION_FLUSH = 3 };

const uint32_t kEventFormatChanged = MMAL_FOURCC('E', 'F', 'C', 'H');

// Layout of the port blob (from the working sketch / rpi-hal):
//   port struct 64 bytes, format 32 bytes, video elementary-stream union 44 bytes.
const uint32_t kPortSize = 64, kFormatSize = 32, kEsSize = 44, kExtraSize = 128;

inline void put32(uint8_t *b, uint32_t off, uint32_t v) { memcpy(b + off, &v, 4); }
inline uint32_t get32(const uint8_t *b, uint32_t off)   { uint32_t v; memcpy(&v, b + off, 4); return v; }

// The subset of port fields that go into PORT_INFO_SET and PORT_ACTION requests.
void putPortFields(uint8_t *m, uint32_t portOff, const MmalPort &p) {
    put32(m, portOff + 8,  p.type);
    put32(m, portOff + 12, p.index);                 // 16-bit index, upper half zero
    put32(m, portOff + 16, p.enabled ? 1 : 0);
    put32(m, portOff + 24, p.bufferNumMin);
    put32(m, portOff + 28, p.bufferSizeMin);
    put32(m, portOff + 32, p.bufferAlignMin);
    put32(m, portOff + 36, p.bufferNumRec);
    put32(m, portOff + 40, p.bufferSizeRec);
    put32(m, portOff + 44, p.bufferNum);
    put32(m, portOff + 48, p.bufferSize);
}

}  // namespace

const char *mmalStatusName(uint32_t status) {
    static const char *const names[] = {
        "success", "no memory", "no space", "invalid argument", "not implemented",
        "no entry", "no such device", "I/O error", "illegal seek", "data corrupt",
        "component not ready", "bad configuration", "already connected",
        "not connected", "try again", "bad address"
    };
    return status < sizeof(names) / sizeof(names[0]) ? names[status] : "unknown";
}

// ----------------------------------------------------------------------------

Mmal::Mmal(Vchiq &link)
    : link_(link), svc_(Vchiq::InvalidService),
      replyLen_(0), replyReady_(false), pending_(0), ctx_(0),
      nBuffers_(0), nSinks_(0), fillSeq_(0), formatPending_(false) {
    memset(tx_, 0, sizeof(tx_));
    memset(reply_, 0, sizeof(reply_));
    memset(bufMsg_, 0, sizeof(bufMsg_));
    memset(buffers_, 0, sizeof(buffers_));
    memset(sinks_, 0, sizeof(sinks_));
    memset(&formatEvent_, 0, sizeof(formatEvent_));
    memset(&stats_, 0, sizeof(stats_));
}

bool Mmal::begin() {
    if (isOpen()) return true;
    svc_ = link_.openService(VC_FOURCC('m', 'm', 'a', 'l'), 15, 10,
                             &Mmal::dataThunk, this, &Mmal::bulkThunk, this);
    if (svc_ == Vchiq::InvalidService) {
        vcLog(VC_LOG_ERROR, "mmal: could not open the mmal service");
        return false;
    }
    return true;
}

bool Mmal::isOpen() const {
    return svc_ != Vchiq::InvalidService && link_.serviceOpen(svc_);
}

bool Mmal::bulkIdle() const {
    return link_.bulkInFlight(svc_, false) == 0 && link_.bulkInFlight(svc_, true) == 0;
}

void Mmal::reset() {
    memset(buffers_, 0, sizeof(buffers_));
    nBuffers_ = 0;
    nSinks_ = 0;
    formatPending_ = false;
    replyReady_ = false;
    pending_ = 0;
    fillSeq_ = 0;
}

// ----------------------------------------------------------------------------
// Requests
// ----------------------------------------------------------------------------

// Fills the 24-byte header of tx_, sends 'len' bytes, waits for the reply.
const uint8_t *Mmal::request(uint32_t len, uint32_t type, uint32_t timeoutMs) {
    put32(tx_, 0,  kMagic);
    put32(tx_, 4,  type);
    put32(tx_, 8,  0);              // control_service
    put32(tx_, 12, ++ctx_);         // context, echoed in the reply
    put32(tx_, 16, 0);              // status
    put32(tx_, 20, 0);              // padding

    replyReady_ = false;
    pending_ = ctx_;

    if (!link_.sendData(svc_, tx_, len)) {
        pending_ = 0;
        vcLog(VC_LOG_ERROR, "mmal: could not send a request");
        return nullptr;
    }

    uint32_t start = millis();
    while (!replyReady_) {
        link_.poll();
        if (millis() - start > timeoutMs) {
            pending_ = 0;
            vcLogHex(VC_LOG_ERROR, "mmal: request timed out, type ", type);
            return nullptr;
        }
    }
    pending_ = 0;

    if (get32(reply_, 4) != type) {
        vcLogHex(VC_LOG_ERROR, "mmal: reply type mismatch, wanted ", type);
        return nullptr;
    }
    return reply_;
}

bool Mmal::statusOk(const uint8_t *reply, const char *what) {
    uint32_t st = get32(reply, 24);
    if (st == 0) return true;
    vcLog(VC_LOG_ERROR, what);
    vcLogHex(VC_LOG_ERROR, "  mmal status: ", st);
    vcLog(VC_LOG_ERROR, mmalStatusName(st));
    return false;
}

// ----------------------------------------------------------------------------
// Components
// ----------------------------------------------------------------------------

bool Mmal::createComponent(const char *name, uint32_t &handle, uint32_t *inputs, uint32_t *outputs) {
    if (!isOpen() || strlen(name) >= 128) return false;

    memset(tx_, 0, 160);
    put32(tx_, 24, 1);                                   // our client handle
    strncpy((char *)tx_ + 28, name, 127);                // 128-byte name field
    put32(tx_, 28 + 128, 0);                             // pid

    const uint8_t *r = request(160, MSG_COMPONENT_CREATE);
    if (!r || !statusOk(r, "mmal: COMPONENT_CREATE failed")) return false;

    handle = get32(r, 28);
    if (inputs)  *inputs  = get32(r, 32);
    if (outputs) *outputs = get32(r, 36);
    return true;
}

bool Mmal::componentCommand(uint32_t type, uint32_t handle, const char *what) {
    if (!isOpen()) return false;
    memset(tx_, 0, 28);
    put32(tx_, 24, handle);
    const uint8_t *r = request(28, type);
    return r && statusOk(r, what);
}

bool Mmal::enableComponent(uint32_t handle)  { return componentCommand(MSG_COMPONENT_ENABLE,  handle, "mmal: COMPONENT_ENABLE failed"); }
bool Mmal::disableComponent(uint32_t handle) { return componentCommand(MSG_COMPONENT_DISABLE, handle, "mmal: COMPONENT_DISABLE failed"); }
bool Mmal::destroyComponent(uint32_t handle) { return componentCommand(MSG_COMPONENT_DESTROY, handle, "mmal: COMPONENT_DESTROY failed"); }

// ----------------------------------------------------------------------------
// Ports
// ----------------------------------------------------------------------------

bool Mmal::readPort(uint32_t component, uint32_t type, uint32_t index, MmalPort &p) {
    memset(tx_, 0, 36);
    put32(tx_, 24, component);
    put32(tx_, 28, type);
    put32(tx_, 32, index);

    const uint8_t *r = request(36, MSG_PORT_INFO_GET);
    if (!r || !statusOk(r, "mmal: PORT_INFO_GET failed")) return false;

    const uint32_t port   = 24 + 24;                 // 48
    const uint32_t format = port + kPortSize;        // 112
    const uint32_t es     = format + kFormatSize;    // 144
    if (replyLen_ < es + kEsSize) {
        vcLog(VC_LOG_ERROR, "mmal: PORT_INFO_GET reply too short");
        return false;
    }

    p.component      = component;
    p.handle         = get32(r, 24 + 20);
    p.type           = get32(r, 24 + 8);
    p.index          = get32(r, 24 + 12);
    p.enabled        = get32(r, port + 16) != 0;
    p.bufferNumMin   = get32(r, port + 24);
    p.bufferSizeMin  = get32(r, port + 28);
    p.bufferAlignMin = get32(r, port + 32);
    p.bufferNumRec   = get32(r, port + 36);
    p.bufferSizeRec  = get32(r, port + 40);
    p.bufferNum      = get32(r, port + 44);
    p.bufferSize     = get32(r, port + 48);

    p.esType   = get32(r, format);
    p.encoding = get32(r, format + 4);
    p.variant  = get32(r, format + 8);
    p.bitrate  = get32(r, format + 16);
    p.flags    = get32(r, format + 20);

    p.width      = get32(r, es);       p.height     = get32(r, es + 4);
    p.cropX      = get32(r, es + 8);   p.cropY      = get32(r, es + 12);
    p.cropWidth  = get32(r, es + 16);  p.cropHeight = get32(r, es + 20);
    p.frameRateNum = get32(r, es + 24); p.frameRateDen = get32(r, es + 28);
    p.aspectNum  = get32(r, es + 32);  p.aspectDen  = get32(r, es + 36);
    p.colorSpace = get32(r, es + 40);
    return true;
}

bool Mmal::getPort(uint32_t component, uint32_t type, uint32_t index, MmalPort &port) {
    if (!isOpen()) return false;
    return readPort(component, type, index, port);
}

// Writes the port, then re-reads it from the SAME component so 'port' shows what
// the firmware settled on. The port must be disabled.
bool Mmal::setPort(MmalPort &p) {
    if (!isOpen()) return false;

    const uint32_t portOff = 36;
    const uint32_t format  = portOff + kPortSize;
    const uint32_t es      = format + kFormatSize;
    const uint32_t len     = es + kEsSize + kExtraSize;      // 304

    memset(tx_, 0, len);
    put32(tx_, 24, p.component);
    put32(tx_, 28, p.type);
    put32(tx_, 32, p.index);
    putPortFields(tx_, portOff, p);

    put32(tx_, format,      p.esType);
    put32(tx_, format + 4,  p.encoding);
    put32(tx_, format + 8,  p.variant);
    put32(tx_, format + 16, p.bitrate);
    put32(tx_, format + 20, p.flags);

    put32(tx_, es,      p.width);      put32(tx_, es + 4,  p.height);
    put32(tx_, es + 8,  p.cropX);      put32(tx_, es + 12, p.cropY);
    put32(tx_, es + 16, p.cropWidth);  put32(tx_, es + 20, p.cropHeight);
    put32(tx_, es + 24, p.frameRateNum); put32(tx_, es + 28, p.frameRateDen);
    put32(tx_, es + 32, p.aspectNum);  put32(tx_, es + 36, p.aspectDen);
    put32(tx_, es + 40, p.colorSpace);

    const uint8_t *r = request(len, MSG_PORT_INFO_SET);
    if (!r || !statusOk(r, "mmal: PORT_INFO_SET failed")) return false;

    return readPort(p.component, p.type, p.index, p);
}

bool Mmal::portAction(const MmalPort &p, uint32_t action, const char *what) {
    if (!isOpen()) return false;

    const uint32_t portOff = 36;
    const uint32_t len     = portOff + kPortSize;            // 100

    memset(tx_, 0, len);
    put32(tx_, 24, p.component);
    put32(tx_, 28, p.handle);
    put32(tx_, 32, action);
    putPortFields(tx_, portOff, p);

    const uint8_t *r = request(len, MSG_PORT_ACTION);
    return r && statusOk(r, what);
}

bool Mmal::enablePort(const MmalPort &p)  { return portAction(p, ACTION_ENABLE,  "mmal: PORT_ACTION enable failed"); }
bool Mmal::disablePort(const MmalPort &p) { return portAction(p, ACTION_DISABLE, "mmal: PORT_ACTION disable failed"); }
bool Mmal::flushPort(const MmalPort &p)   { return portAction(p, ACTION_FLUSH,   "mmal: PORT_ACTION flush failed"); }

// ----------------------------------------------------------------------------
// Buffers
// ----------------------------------------------------------------------------

void Mmal::addSink(uint32_t component) {
    if (nSinks_ < sizeof(sinks_) / sizeof(sinks_[0])) sinks_[nSinks_++] = component;
}

bool Mmal::isSink(uint32_t component) const {
    for (uint8_t i = 0; i < nSinks_; i++) if (sinks_[i] == component) return true;
    return false;
}

bool Mmal::attachBuffer(MmalBuffer &b) {
    if (nBuffers_ >= VC_MMAL_MAX_BUFFERS) {
        vcLog(VC_LOG_ERROR, "mmal: too many buffers (raise VC_MMAL_MAX_BUFFERS)");
        return false;
    }
    b.index = (int8_t)nBuffers_;
    buffers_[nBuffers_++] = &b;
    return true;
}

MmalBuffer *Mmal::bufferForContext(uint32_t ctx) {
    uint32_t i = ctx - kBufCtxBase;
    return (i < nBuffers_) ? buffers_[i] : nullptr;
}

bool Mmal::sendBuffer(const MmalPort &port, MmalBuffer &b, uint32_t length, uint32_t flags) {
    if (!isOpen() || b.index < 0 || length > b.size) return false;

    // The header and its data must go out together. Check for a free bulk slot
    // BEFORE announcing the buffer, or the firmware would wait for data forever.
    if (length > 0 && !link_.bulkSlotFree(svc_, false)) return false;

    uint32_t ctx = kBufCtxBase + (uint32_t)b.index;

    memset(bufMsg_, 0, sizeof(bufMsg_));
    put32(bufMsg_, 0,  kMagic);
    put32(bufMsg_, 4,  MSG_BUFFER_FROM_HOST);
    put32(bufMsg_, 12, ctx);

    const uint32_t p = 24, h = p + 32;
    put32(bufMsg_, p,      kMagic);
    put32(bufMsg_, p + 4,  port.component);
    put32(bufMsg_, p + 8,  port.handle);
    put32(bufMsg_, p + 12, ctx);

    put32(bufMsg_, h + 12, b.addr);                 // data
    put32(bufMsg_, h + 16, b.size);                 // alloc_size
    put32(bufMsg_, h + 20, length);
    put32(bufMsg_, h + 28, flags);
    put32(bufMsg_, h + 36, 0x80000000u);            // pts = TIME_UNKNOWN (high word)
    put32(bufMsg_, h + 44, 0x80000000u);            // dts = TIME_UNKNOWN

    uint8_t prevState = b.state;
    bool    prevInput = b.onInputPort;
    b.state       = MmalBuffer::WithFirmware;
    b.onInputPort = (port.type == MMAL_PORT_INPUT);

    if (!link_.sendData(svc_, bufMsg_, 24 + kBfhSize)) {
        b.state = prevState;
        b.onInputPort = prevInput;
        return false;
    }
    stats_.buffersSent++;

    if (length > 0) {
        b.length = length;
        if (!link_.bulk(svc_, false, b.addr, (length + 3u) & ~3u, ctx)) {
            // Cannot happen after the slot check above; if it does the firmware
            // is now waiting for data we will not send.
            vcLog(VC_LOG_ERROR, "mmal: bulk transfer failed after the buffer header was sent");
            stats_.bulkErrors++;
            b.state = MmalBuffer::Free;
            return false;
        }
    }
    return true;
}

// A buffer is done with: input buffers are free again, output buffers hold data.
void Mmal::finishBuffer(MmalBuffer &b) {
    if (b.onInputPort) {
        b.state = MmalBuffer::Free;
        stats_.inputsReturned++;
    } else {
        b.state = MmalBuffer::Filled;
        b.sequence = ++fillSeq_;
    }
}

// The firmware is giving a buffer back.
void Mmal::onBufferToHost(const uint8_t *m, uint32_t size) {
    const uint32_t p = 24, h = p + 32;
    if (size < p + 140) return;
    if (get32(m, p) != kMagic) return;

    uint32_t component = get32(m, p + 4);
    uint32_t ctx       = get32(m, p + 12);
    MmalBuffer *bp = bufferForContext(ctx);
    if (!bp) return;
    MmalBuffer &b = *bp;

    stats_.buffersReturned++;

    if (isSink(component)) {                        // the renderer is done with it
        if (get32(m, 16) != 0) stats_.sinkErrors++;
        stats_.sinkReturned++;
        b.state = MmalBuffer::Free;
        return;
    }

    uint32_t length = get32(m, h + 20);
    if (length > b.size) length = b.size;
    uint32_t flags  = get32(m, h + 28);
    uint32_t status = get32(m, 16);
    uint32_t inl    = get32(m, p + 136);            // payload carried inside the message

    b.length = length;
    b.flags  = flags;

    if (status != 0) {                              // firmware refused it: give it back empty
        b.length = 0;
        stats_.bufferErrors++;
        vcLogHex(VC_LOG_ERROR, "mmal: buffer returned with status ", status);
        finishBuffer(b);
        return;
    }

    if (inl > 0) {                                  // a small payload came inline
        uint32_t n = inl > b.size ? b.size : inl;
        for (uint32_t k = 0; k < n; k++) ((uint8_t *)(uintptr_t)b.addr)[k] = m[p + 140 + k];
        b.length = n;
        finishBuffer(b);
        return;
    }

    uint32_t transfer;
    if (length == 0) {
        if (!(flags & MMAL_BUFFER_FLAG_EOS)) {      // nothing to fetch
            finishBuffer(b);
            return;
        }
        transfer = 8;                               // token transfer at end of stream
    } else {
        transfer = (length + 3u) & ~3u;
    }

    b.state = MmalBuffer::Receiving;
    if (!link_.bulk(svc_, true, b.addr, transfer, ctx)) {
        vcLog(VC_LOG_ERROR, "mmal: bulk receive could not be queued, data dropped");
        stats_.bulkErrors++;
        b.length = 0;
        finishBuffer(b);
    }
}

void Mmal::onBulkDone(bool receive, uint32_t context, uint32_t actual) {
    if (!receive) return;
    MmalBuffer *b = bufferForContext(context);
    if (!b) return;
    if (b->length != 0 && actual < b->length) b->length = actual;
    finishBuffer(*b);
}

// ----------------------------------------------------------------------------
// Events and dispatch
// ----------------------------------------------------------------------------

void Mmal::onEvent(const uint8_t *m, uint32_t size) {
    if (size < 44) return;
    stats_.events++;

    uint32_t cmd = get32(m, 36);
    if (cmd == kEventFormatChanged && size >= 120) {
        formatEvent_.bufferSizeMin = get32(m, 44);
        formatEvent_.bufferNumMin  = get32(m, 48);
        formatEvent_.bufferSizeRec = get32(m, 52);
        formatEvent_.bufferNumRec  = get32(m, 56);
        formatEvent_.encoding      = get32(m, 68);
        formatEvent_.width         = get32(m, 96);
        formatEvent_.height        = get32(m, 100);
        formatEvent_.cropWidth     = get32(m, 112);
        formatEvent_.cropHeight    = get32(m, 116);
        formatEvent_.frameRateNum  = (size >= 128) ? get32(m, 120) : 0;
        formatEvent_.frameRateDen  = (size >= 128) ? get32(m, 124) : 0;
        formatPending_ = true;
    }
}

bool Mmal::takeFormatChanged(MmalFormatEvent &ev) {
    if (!formatPending_) return false;
    ev = formatEvent_;
    formatPending_ = false;
    return true;
}

void Mmal::onData(const uint8_t *data, uint32_t size) {
    if (size < 24) return;
    if (get32(data, 0) != kMagic) {
        vcLog(VC_LOG_ERROR, "mmal: message with bad magic");
        return;
    }

    uint32_t type = get32(data, 4);
    uint32_t ctx  = get32(data, 12);

    if (type == MSG_BUFFER_TO_HOST)   { onBufferToHost(data, size); return; }
    if (type == MSG_EVENT_TO_HOST)    { onEvent(data, size);        return; }
    if (type == MSG_BUFFER_FROM_HOST) return;          // firmware echo

    if (pending_ != 0 && ctx == pending_) {            // the reply we are waiting for
        uint32_t n = size > sizeof(reply_) ? sizeof(reply_) : size;
        memcpy(reply_, data, n);
        replyLen_ = n;
        replyReady_ = true;
        return;
    }
    stats_.unexpected++;
}

void Mmal::dataThunk(void *ctx, const uint8_t *data, uint32_t size) {
    static_cast<Mmal *>(ctx)->onData(data, size);
}

void Mmal::bulkThunk(void *ctx, bool receive, uint32_t context, uint32_t actual) {
    static_cast<Mmal *>(ctx)->onBulkDone(receive, context, actual);
}
