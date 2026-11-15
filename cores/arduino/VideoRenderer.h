#ifndef VIDEO_RENDERER_H
#define VIDEO_RENDERER_H

#include <stdint.h>
#include "Mmal.h"

// Hardware video display (ril.video_render). The GPU converts and composites the
// I420 frames itself: no colour conversion happens on the ARM, and nothing is
// written into your framebuffer (the video is a separate display layer on top).
class VideoRenderer {
public:
    explicit VideoRenderer(Mmal &mmal);

    bool begin();                                   // create + enable the component
    bool configure(const MmalPort &decoderOutput);  // match the decoder's output, enable the port
    // Show a decoded frame. The buffer comes back Free when the renderer is done.
    // Returns false if it could not be sent yet (no bulk slot free): retry later.
    bool present(MmalBuffer &frame);
    bool ready() const { return ready_; }

    void stop();                                    // disable the input port (removes the picture)
    void destroy();                                 // disable + destroy the component

private:
    Mmal    &mmal_;
    uint32_t component_;
    MmalPort in_;
    bool     ready_;
};

#endif
