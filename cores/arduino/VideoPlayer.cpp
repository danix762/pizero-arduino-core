#include "VideoPlayer.h"
#include "VcLog.h"
#include "usb_bg.h"
#include "usb_staging.h"
#include <Arduino.h>
#include <string.h>

// Blocking playback must not hide USB serial or the cooperative kernel upload
// service. SD/FatFs work stays here in main context, never in the USB IRQ.
static void serviceUsbDuringPlayback() {
    usb_service_main();
    usb_kernel_staging_service();
}

VideoPlayer::VideoPlayer()
    : mmal_(link_), decoder_(mmal_), renderer_(mmal_),
      frameFn_(nullptr), frameCtx_(nullptr), src_(nullptr),
      ready_(false), active_(false), finished_(false), formatReady_(false),
      inputEnd_(false), firstFrame_(true), err_(ErrNone),
      intervalUs_(0), nextPresentUs_(0), startMs_(0), lastProgressMs_(0), lastReturned_(0) {
    memset(&stats_, 0, sizeof(stats_));
}

const char *VideoPlayer::errorName() const {
    switch (err_) {
    case ErrNone:     return "none";
    case ErrNotReady: return "begin() was not called or failed";
    case ErrLink:     return "VideoCore link";
    case ErrDecoder:  return "decoder";
    case ErrRenderer: return "renderer";
    case ErrFormat:   return "no stream format from the decoder";
    case ErrSource:   return "data source";
    case ErrTimeout:  return "timeout";
    }
    return "unknown";
}

bool VideoPlayer::fail(Error e, const char *msg) {
    err_ = e;
    vcLog(VC_LOG_ERROR, msg);
    finished_ = true;
    return false;
}

bool VideoPlayer::begin() {
    if (ready_) return true;
    if (!link_.begin()) { err_ = ErrLink; return false; }
    if (!mmal_.begin()) { err_ = ErrLink; return false; }
    ready_ = true;
    return true;
}

// ---------------------------------------------------------------------------
// Frame pacing
// ---------------------------------------------------------------------------

void VideoPlayer::chooseFrameRate() {
    uint32_t num = cfg_.frameRateNum, den = cfg_.frameRateDen;
    if (num == 0 || den == 0) { num = decoder_.frameRateNum(); den = decoder_.frameRateDen(); }
    if (num == 0 || den == 0 || num > 240 * den) { num = VC_DEFAULT_FPS; den = 1; }

    // microseconds per frame = 1e6 * den / num, without 64-bit maths
    uint32_t q = 1000000u / num, r = 1000000u % num;
    intervalUs_ = q * den + (r * den) / num;
    stats_.frameRateNum = num;
    stats_.frameRateDen = den;
}

bool VideoPlayer::due() const {
    if (!cfg_.pace || firstFrame_) return true;
    return (int32_t)(micros() - nextPresentUs_) >= 0;
}

void VideoPlayer::markPresented() {
    uint32_t now = micros();
    if (firstFrame_) {
        nextPresentUs_ = now + intervalUs_;
        firstFrame_ = false;
    } else {
        nextPresentUs_ += intervalUs_;
        // Fell far behind (slow decode)? Do not rush to catch up, restart the clock.
        if ((int32_t)(now - nextPresentUs_) > (int32_t)(4 * intervalUs_)) nextPresentUs_ = now + intervalUs_;
    }
    stats_.framesPresented++;
    lastProgressMs_ = millis();
}

// ---------------------------------------------------------------------------
// Life cycle
// ---------------------------------------------------------------------------

bool VideoPlayer::start(ByteSource &source) {
    if (!ready_) { err_ = ErrNotReady; return false; }
    if (active_) stop();

    err_ = ErrNone;
    memset(&stats_, 0, sizeof(stats_));
    src_ = &source;
    finished_ = false;
    formatReady_ = false;
    inputEnd_ = false;
    firstFrame_ = true;
    mmal_.reset();

    // Same order as the working sketch: decoder, renderer, then configure the decoder.
    active_ = true;
    if (!decoder_.create()) { fail(ErrDecoder, "player: decoder create failed"); stop(); return false; }
    if (!frameFn_ && !renderer_.begin()) { fail(ErrRenderer, "player: renderer create failed"); stop(); return false; }
    if (!decoder_.configure(cfg_.decoder)) { fail(ErrDecoder, "player: decoder configure failed"); stop(); return false; }

    startMs_ = lastProgressMs_ = millis();
    lastReturned_ = mmal_.stats().buffersReturned;
    return true;
}

void VideoPlayer::feedInput() {
    if (decoder_.inputPending()) { decoder_.retryInput(); return; }
    if (inputEnd_) return;

    uint32_t capacity = 0;
    uint8_t *buf = decoder_.inputBuffer(&capacity);
    if (!buf) return;

    uint32_t n = src_->read(buf, capacity);
    bool last = src_->atEnd();

    if (n == 0 && !last) { decoder_.submitInput(0, false); return; }     // nothing available right now
    if (n == 0 && last && stats_.bytesFed == 0) { fail(ErrSource, "player: the source has no data"); return; }

    stats_.bytesFed += n;
    if (last) inputEnd_ = true;
    lastProgressMs_ = millis();
    decoder_.submitInput(n, last);          // if it cannot go out yet it is retried next update
}

bool VideoPlayer::deliver(MmalBuffer &frame) {
    if (frameFn_) {
        const MmalPort &o = decoder_.outputPort();
        VideoFrame f;
        f.data = (const uint8_t *)(uintptr_t)frame.addr;
        f.length = frame.length;
        f.width = o.width;           f.height = o.height;
        f.cropWidth = o.cropWidth;   f.cropHeight = o.cropHeight;
        f.encoding = o.encoding;
        frameFn_(frameCtx_, f);
        decoder_.releaseFrame(frame);
        return true;
    }
    return renderer_.present(frame);        // false = no bulk slot free, try again
}

void VideoPlayer::pumpOutput() {
    decoder_.service();
    for (;;) {
        MmalBuffer *f = decoder_.nextFrame();
        if (!f) break;
        if (!due()) break;
        if (!deliver(*f)) break;
        markPresented();
        if (cfg_.pace) break;               // one frame per interval
    }
}

bool VideoPlayer::update() {
    if (!active_ || finished_) return false;

    mmal_.poll();

    // 1. the decoder announces the stream format
    bool fmt = false;
    if (!decoder_.update(&fmt)) return fail(ErrFormat, "player: output setup failed");
    if (fmt) {
        if (!frameFn_ && !renderer_.configure(decoder_.outputPort())) return fail(ErrRenderer, "player: renderer setup failed");
        if (!decoder_.startOutput()) return fail(ErrDecoder, "player: could not start the decoder output");
        chooseFrameRate();
        stats_.width  = decoder_.outputPort().width;
        stats_.height = decoder_.outputPort().height;
        formatReady_ = true;
        lastProgressMs_ = millis();
    }

    // 2. compressed data in, 3. decoded frames out
    feedInput();
    if (finished_) return false;
    if (formatReady_) pumpOutput();

    // 4. progress and end conditions
    uint32_t returned = mmal_.stats().buffersReturned;
    if (returned != lastReturned_) { lastReturned_ = returned; lastProgressMs_ = millis(); }

    uint32_t now = millis();
    if (!formatReady_ && now - startMs_ > cfg_.formatTimeoutMs) return fail(ErrFormat, "player: the decoder never reported a stream format");

    if (formatReady_ && decoder_.endOfStream() && !decoder_.nextFrame()) {
        stats_.endOfStream = true;
        finished_ = true;
        return false;
    }
    if (inputEnd_ && now - lastProgressMs_ > cfg_.idleTimeoutMs) {
        stats_.timedOut = true;
        finished_ = true;
        vcLog(VC_LOG_INFO, "player: stopped waiting for more frames");
        return false;
    }
    return true;
}

void VideoPlayer::stop() {
    if (!active_) return;
    stats_.playTimeMs = millis() - startMs_;

    renderer_.stop();                       // removes the picture
    decoder_.stop();

    // Let the firmware hand buffers back and finish its transfers.
    uint32_t t = millis();
    while (millis() - t < 300) {
        mmal_.poll();
        serviceUsbDuringPlayback();
    }
    t = millis();
    while (millis() - t < 1000 && !mmal_.bulkIdle()) {
        mmal_.poll();
        serviceUsbDuringPlayback();
    }

    renderer_.destroy();
    decoder_.destroy();
    mmal_.reset();
    active_ = false;
}

bool VideoPlayer::play(ByteSource &source) {
    if (!start(source)) return false;
    while (update()) serviceUsbDuringPlayback();
    stop();
    return err_ == ErrNone;
}
