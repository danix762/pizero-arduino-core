#ifndef VIDEO_PLAYER_H
#define VIDEO_PLAYER_H

#include <stdint.h>
#include "Vchiq.h"
#include "Mmal.h"
#include "VideoDecoder.h"
#include "VideoRenderer.h"
#include "ByteSource.h"

// A decoded frame handed to a frame callback: planar I420, no colour conversion done.
//   Y plane: width * height bytes; U and V planes: (width/2) * (height/2) bytes each,
//   one after the other. Only cropWidth x cropHeight of it is picture.
struct VideoFrame {
    const uint8_t *data;
    uint32_t length;
    uint32_t width, height;
    uint32_t cropWidth, cropHeight;
    uint32_t encoding;
};

// Plays an H.264 stream from a ByteSource.
//
//   VideoPlayer player;
//   player.begin();                    // once: link to the VideoCore
//   MemorySource clip(data, size);     // or any ByteSource
//   player.play(clip);                 // blocks until the end; call again to replay
//
// By default frames go to the hardware renderer (a separate display layer; no ARM
// work, no RGB conversion). With setFrameCallback() they are delivered to your code
// as raw I420 instead and nothing is displayed by the VideoCore.
//
// Frames are paced to the stream's frame rate (or the one you set). Without that
// the video runs as fast as it can be decoded.
class VideoPlayer {
public:
    struct Config {
        uint32_t frameRateNum, frameRateDen;   // 0 = use the stream's, else VC_DEFAULT_FPS
        bool     pace;                         // false = show frames as soon as they are decoded
        uint32_t idleTimeoutMs;                // give up this long after the input ended with no progress
        uint32_t formatTimeoutMs;              // give up if the decoder never reports a format
        VideoDecoder::Config decoder;
        Config() : frameRateNum(0), frameRateDen(0), pace(true),
                   idleTimeoutMs(3000), formatTimeoutMs(5000) {}
    };

    struct Stats {
        uint32_t framesPresented;
        uint32_t bytesFed;
        uint32_t playTimeMs;
        uint32_t width, height;
        uint32_t frameRateNum, frameRateDen;   // the rate actually used for pacing
        bool     endOfStream;                  // finished because the stream ended
        bool     timedOut;
    };

    enum Error {
        ErrNone = 0, ErrNotReady, ErrLink, ErrDecoder, ErrRenderer, ErrFormat, ErrSource, ErrTimeout
    };

    typedef void (*FrameFn)(void *ctx, const VideoFrame &frame);

    VideoPlayer();

    bool begin();                                  // link + MMAL service, once
    void setConfig(const Config &cfg) { cfg_ = cfg; }
    void setFrameRate(uint32_t num, uint32_t den) { cfg_.frameRateNum = num; cfg_.frameRateDen = den; }
    // Call before start()/play(). nullptr = back to the hardware renderer.
    void setFrameCallback(FrameFn fn, void *ctx) { frameFn_ = fn; frameCtx_ = ctx; }

    // Blocking: plays the whole stream, then tears everything down.
    bool play(ByteSource &source);

    // Non-blocking: start(), then call update() until it returns false, then stop().
    bool start(ByteSource &source);
    bool update();
    void stop();

    Error error() const { return err_; }
    const char *errorName() const;
    const Stats &stats() const { return stats_; }
    Vchiq &link() { return link_; }
    Mmal  &mmal() { return mmal_; }

private:
    bool fail(Error e, const char *msg);
    void feedInput();
    void pumpOutput();
    bool deliver(MmalBuffer &frame);
    bool due() const;
    void markPresented();
    void chooseFrameRate();

    Vchiq         link_;
    Mmal          mmal_;
    VideoDecoder  decoder_;
    VideoRenderer renderer_;

    Config   cfg_;
    FrameFn  frameFn_;
    void    *frameCtx_;
    ByteSource *src_;

    bool     ready_;           // begin() succeeded
    bool     active_;          // start() succeeded, stop() not called yet
    bool     finished_;
    bool     formatReady_;
    bool     inputEnd_;
    bool     firstFrame_;
    Error    err_;

    uint32_t intervalUs_;
    uint32_t nextPresentUs_;
    uint32_t startMs_, lastProgressMs_, lastReturned_;

    Stats stats_;
};

#endif
