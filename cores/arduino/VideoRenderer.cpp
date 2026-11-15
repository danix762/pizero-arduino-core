#include "VideoRenderer.h"
#include "VcLog.h"
#include <string.h>

VideoRenderer::VideoRenderer(Mmal &mmal) : mmal_(mmal), component_(0), ready_(false) {
    memset(&in_, 0, sizeof(in_));
}

bool VideoRenderer::begin() {
    ready_ = false;
    if (!mmal_.createComponent("ril.video_render", component_)) {
        vcLog(VC_LOG_ERROR, "renderer: could not create ril.video_render");
        return false;
    }
    if (!mmal_.getPort(component_, MMAL_PORT_INPUT, 0, in_)) return false;
    if (!mmal_.enableComponent(component_)) return false;
    mmal_.addSink(component_);              // buffers it returns are consumed, not filled
    return true;
}

bool VideoRenderer::configure(const MmalPort &d) {
    in_.esType     = MMAL_ES_VIDEO;
    in_.encoding   = d.encoding;
    in_.width      = d.width;      in_.height     = d.height;
    in_.cropWidth  = d.cropWidth;  in_.cropHeight = d.cropHeight;
    in_.bufferNum  = d.bufferNum;
    in_.bufferSize = d.bufferSize;
    if (!mmal_.setPort(in_)) {
        vcLog(VC_LOG_ERROR, "renderer: could not set the input format");
        return false;
    }
    if (!mmal_.enablePort(in_)) {
        vcLog(VC_LOG_ERROR, "renderer: could not enable the input port");
        return false;
    }
    ready_ = true;
    return true;
}

bool VideoRenderer::present(MmalBuffer &frame) {
    if (!ready_) return false;
    return mmal_.sendBuffer(in_, frame, frame.length, 0);
}

void VideoRenderer::stop() {
    if (component_ && ready_) mmal_.disablePort(in_);
    ready_ = false;
}

void VideoRenderer::destroy() {
    if (!component_) return;
    mmal_.disableComponent(component_);
    mmal_.destroyComponent(component_);
    component_ = 0;
    ready_ = false;
}
