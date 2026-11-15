#include "VideoDecoder.h"
#include "VcLog.h"
#include <string.h>

VideoDecoder::VideoDecoder(Mmal &mmal)
    : mmal_(mmal), component_(0),
      claimed_(-1), pending_(false), pendingLength_(0), pendingLast_(false), inputLast_(false),
      nOut_(0), formatDone_(false), outputStarted_(false), eos_(false),
      frameRateNum_(0), frameRateDen_(0) {
    memset(&in_, 0, sizeof(in_));
    memset(&out_, 0, sizeof(out_));
    memset(inBuf_, 0, sizeof(inBuf_));
    memset(outBuf_, 0, sizeof(outBuf_));
    memset(outMem_, 0, sizeof(outMem_));
}

bool VideoDecoder::create() {
    claimed_ = -1; pending_ = false; inputLast_ = false;
    formatDone_ = false; outputStarted_ = false; eos_ = false;
    frameRateNum_ = frameRateDen_ = 0;
    nOut_ = 0;

    if (!mmal_.createComponent("ril.video_decode", component_)) {
        vcLog(VC_LOG_ERROR, "decoder: could not create ril.video_decode");
        return false;
    }
    return true;
}

bool VideoDecoder::configure(const Config &cfg) {
    if (!mmal_.getPort(component_, MMAL_PORT_INPUT, 0, in_) ||
        !mmal_.getPort(component_, MMAL_PORT_OUTPUT, 0, out_)) {
        vcLog(VC_LOG_ERROR, "decoder: could not read the ports");
        return false;
    }
    if (in_.bufferSizeMin > VC_INPUT_BUFFER_SIZE) {
        vcLogHex(VC_LOG_ERROR, "decoder: input buffers too small, need ", in_.bufferSizeMin);
        return false;
    }

    in_.esType       = MMAL_ES_VIDEO;
    in_.encoding     = MMAL_ENCODING_H264;
    in_.bufferNum    = VC_INPUT_BUFFERS;
    in_.bufferSize   = VC_INPUT_BUFFER_SIZE;
    in_.width        = cfg.hintWidth;   in_.height     = cfg.hintHeight;
    in_.cropX        = 0;               in_.cropY      = 0;
    in_.cropWidth    = cfg.hintWidth;   in_.cropHeight = cfg.hintHeight;
    in_.frameRateNum = cfg.hintFrameRateNum;
    in_.frameRateDen = cfg.hintFrameRateDen;
    if (!mmal_.setPort(in_)) return false;

    if (!mmal_.enableComponent(component_)) return false;

    // Re-read both ports so we see what the firmware settled on.
    if (!mmal_.getPort(component_, MMAL_PORT_INPUT, 0, in_) ||
        !mmal_.getPort(component_, MMAL_PORT_OUTPUT, 0, out_)) return false;

    if (!mmal_.enablePort(in_) || !mmal_.enablePort(out_)) return false;

    for (uint32_t i = 0; i < VC_INPUT_BUFFERS; i++) {
        inBuf_[i].init((uint32_t)(uintptr_t)inData_[i], VC_INPUT_BUFFER_SIZE);
        if (!mmal_.attachBuffer(inBuf_[i])) return false;
    }
    return true;
}

void VideoDecoder::stop() {
    if (!component_) return;
    mmal_.disablePort(out_);
    mmal_.disablePort(in_);
}

void VideoDecoder::destroy() {
    if (!component_) return;
    mmal_.disableComponent(component_);
    mmal_.destroyComponent(component_);
    component_ = 0;
    claimed_ = -1;
    pending_ = false;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

uint8_t *VideoDecoder::inputBuffer(uint32_t *capacity) {
    if (claimed_ < 0) {
        for (uint32_t i = 0; i < VC_INPUT_BUFFERS; i++) {
            if (inBuf_[i].state == MmalBuffer::Free) { claimed_ = (int8_t)i; break; }
        }
    }
    if (claimed_ < 0) return nullptr;
    if (capacity) *capacity = VC_INPUT_BUFFER_SIZE;
    return inData_[claimed_];
}

bool VideoDecoder::submitInput(uint32_t length, bool last) {
    if (claimed_ < 0) return false;
    if (length == 0 && !last) { claimed_ = -1; return true; }     // nothing to send

    pendingLength_ = length;
    pendingLast_   = last;
    pending_       = true;
    return retryInput();
}

bool VideoDecoder::retryInput() {
    if (!pending_) return true;
    if (claimed_ < 0) { pending_ = false; return true; }

    uint32_t flags = pendingLast_ ? MMAL_BUFFER_FLAG_EOS : 0;
    if (!mmal_.sendBuffer(in_, inBuf_[claimed_], pendingLength_, flags)) return false;

    if (pendingLast_) inputLast_ = true;
    pending_ = false;
    claimed_ = -1;
    return true;
}

// ---------------------------------------------------------------------------
// Output
// ---------------------------------------------------------------------------

bool VideoDecoder::allocateOutput(uint32_t count, uint32_t size) {
    uint32_t aligned = (size + 4095u) & ~4095u;
    for (uint32_t i = 0; i < count; i++) {
        // GPU memory from an earlier play is reused when it is big enough.
        if (outMem_[i].handle == 0 || outMem_[i].size < aligned) {
            if (outMem_[i].handle != 0) VcMemory::release(outMem_[i]);
            if (!VcMemory::allocate(outMem_[i], aligned)) {
                vcLog(VC_LOG_ERROR, "decoder: could not allocate an output buffer");
                return false;
            }
        }
        outBuf_[i].init(outMem_[i].arm, aligned);
        if (!mmal_.attachBuffer(outBuf_[i])) return false;
    }
    nOut_ = count;
    return true;
}

bool VideoDecoder::setupOutput(const MmalFormatEvent &ev) {
    // 1. stop the output, 2. describe the real format on it
    if (!mmal_.disablePort(out_)) return false;

    uint32_t n = (ev.bufferNumMin > VC_OUTPUT_BUFFERS_WANTED) ? ev.bufferNumMin : VC_OUTPUT_BUFFERS_WANTED;
    if (n > VC_OUTPUT_BUFFERS) n = VC_OUTPUT_BUFFERS;

    out_.bufferNum   = n;
    out_.bufferSize  = ev.bufferSizeMin;
    out_.encoding    = ev.encoding;
    out_.width       = ev.width;      out_.height     = ev.height;
    out_.cropX       = 0;             out_.cropY      = 0;
    out_.cropWidth   = ev.cropWidth;  out_.cropHeight = ev.cropHeight;
    out_.esType      = MMAL_ES_VIDEO;
    if (!mmal_.setPort(out_)) return false;

    frameRateNum_ = ev.frameRateNum ? ev.frameRateNum : out_.frameRateNum;
    frameRateDen_ = ev.frameRateNum ? ev.frameRateDen : out_.frameRateDen;

    // 3. buffers for the frames
    if (!allocateOutput(out_.bufferNum, out_.bufferSize)) return false;

    formatDone_ = true;
    return true;
}

bool VideoDecoder::update(bool *formatReady) {
    *formatReady = false;

    MmalFormatEvent ev;
    if (!mmal_.takeFormatChanged(ev)) return true;
    if (formatDone_) return true;       // v1: a mid-stream format change is ignored

    if (!setupOutput(ev)) {
        vcLog(VC_LOG_ERROR, "decoder: could not set up the output");
        return false;
    }
    *formatReady = true;
    return true;
}

bool VideoDecoder::startOutput() {
    if (!formatDone_) return false;
    if (!mmal_.enablePort(out_)) return false;

    for (uint32_t i = 0; i < nOut_; i++) {
        if (!mmal_.sendBuffer(out_, outBuf_[i], 0, 0)) {
            vcLog(VC_LOG_ERROR, "decoder: could not hand over an output buffer");
            return false;
        }
    }
    outputStarted_ = true;
    return true;
}

void VideoDecoder::service() {
    if (!outputStarted_ || eos_) return;
    for (uint32_t i = 0; i < nOut_; i++) {
        if (outBuf_[i].state == MmalBuffer::Free) mmal_.sendBuffer(out_, outBuf_[i], 0, 0);
    }
}

MmalBuffer *VideoDecoder::nextFrame() {
    for (;;) {
        MmalBuffer *best = nullptr;
        for (uint32_t i = 0; i < nOut_; i++) {
            MmalBuffer &b = outBuf_[i];
            if (b.state != MmalBuffer::Filled) continue;
            if (!best || (int32_t)(b.sequence - best->sequence) < 0) best = &b;
        }
        if (!best) return nullptr;

        if (best->length == 0) {                  // an empty buffer, maybe the end-of-stream token
            if (best->flags & MMAL_BUFFER_FLAG_EOS) eos_ = true;
            best->flags = 0;
            best->state = MmalBuffer::Free;
            continue;
        }
        if (best->flags & MMAL_BUFFER_FLAG_EOS) eos_ = true;   // the last frame carries the flag
        return best;
    }
}

void VideoDecoder::releaseFrame(MmalBuffer &frame) {
    frame.flags = 0;
    frame.state = MmalBuffer::Free;
}

void VideoDecoder::freeBuffers() {
    for (uint32_t i = 0; i < VC_OUTPUT_BUFFERS; i++) VcMemory::release(outMem_[i]);
    nOut_ = 0;
}
