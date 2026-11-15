#ifndef VIDEO_DECODER_H
#define VIDEO_DECODER_H

#include <stdint.h>
#include "VcConfig.h"
#include "VcMemory.h"
#include "Mmal.h"

static_assert(VC_INPUT_BUFFERS + VC_OUTPUT_BUFFERS <= VC_MMAL_MAX_BUFFERS,
              "raise VC_MMAL_MAX_BUFFERS");
static_assert(VC_OUTPUT_BUFFERS_WANTED >= 1 && VC_OUTPUT_BUFFERS_WANTED <= VC_OUTPUT_BUFFERS,
              "VC_OUTPUT_BUFFERS_WANTED must be 1..VC_OUTPUT_BUFFERS");

// H.264 decoder (ril.video_decode). Compressed data goes in through input
// buffers, decoded I420 frames come out in GPU-memory output buffers.
//
// Life cycle (the VideoPlayer does all of this for you):
//   create()          component exists
//   configure()       input set to H.264, ports enabled
//   inputBuffer()/submitInput()   feed data
//   update()          notices the decoder's format-changed event, prepares the output
//   startOutput()     hands empty output buffers to the decoder
//   service(), nextFrame()        collect frames
//   stop(), destroy() tear down (a decoder cannot be reused after end of stream:
//                     destroy it and create a new one)
class VideoDecoder {
public:
    struct Config {
        uint32_t hintWidth, hintHeight;             // only a hint; the stream says the truth
        uint32_t hintFrameRateNum, hintFrameRateDen;
        Config() : hintWidth(1280), hintHeight(720), hintFrameRateNum(30), hintFrameRateDen(1) {}
    };

    explicit VideoDecoder(Mmal &mmal);

    bool create();
    bool configure(const Config &cfg = Config());
    bool begin(const Config &cfg = Config()) { return create() && configure(cfg); }
    void stop();                    // disable both ports
    void destroy();                 // disable + destroy the component

    // ---- input ----
    // A free input buffer to read compressed data into, or nullptr if none is free.
    // Calling it again before submitInput() returns the same buffer.
    uint8_t *inputBuffer(uint32_t *capacity);
    // Send the buffer from inputBuffer() with 'length' bytes. 'last' marks the end
    // of the stream. Returns false if it could not go out yet (no bulk slot free);
    // the data stays queued, call retryInput() until it returns true.
    bool submitInput(uint32_t length, bool last);
    bool retryInput();
    bool inputPending() const { return pending_; }
    bool inputFinished() const { return inputLast_; }

    // ---- output ----
    // Call regularly. Sets *formatReady the moment the decoder has announced the
    // stream format and the output port is set up (call startOutput() after
    // preparing whatever consumes the frames).
    bool update(bool *formatReady);
    bool startOutput();
    const MmalPort &outputPort() const { return out_; }
    uint32_t frameRateNum() const { return frameRateNum_; }   // 0 = the stream did not say
    uint32_t frameRateDen() const { return frameRateDen_; }

    void service();                 // give free output buffers back to the decoder
    // The oldest decoded frame, or nullptr. It stays "owned" by the decoder until you
    // present it (the renderer returns it by itself) or call releaseFrame().
    MmalBuffer *nextFrame();
    void releaseFrame(MmalBuffer &frame);
    bool endOfStream() const { return eos_; }

    void freeBuffers();             // release the GPU memory of the output buffers

private:
    bool setupOutput(const MmalFormatEvent &ev);
    bool allocateOutput(uint32_t count, uint32_t size);

    Mmal    &mmal_;
    uint32_t component_;
    MmalPort in_, out_;

    alignas(64) uint8_t inData_[VC_INPUT_BUFFERS][VC_INPUT_BUFFER_SIZE];
    MmalBuffer inBuf_[VC_INPUT_BUFFERS];
    int8_t   claimed_;
    bool     pending_;
    uint32_t pendingLength_;
    bool     pendingLast_;
    bool     inputLast_;

    MmalBuffer outBuf_[VC_OUTPUT_BUFFERS];
    VcMemBlock outMem_[VC_OUTPUT_BUFFERS];
    uint32_t   nOut_;

    bool     formatDone_;
    bool     outputStarted_;
    bool     eos_;
    uint32_t frameRateNum_, frameRateDen_;
};

#endif
