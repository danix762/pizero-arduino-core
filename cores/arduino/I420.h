#ifndef I420_H
#define I420_H

#include <stdint.h>

// Optional helper for frame callbacks: convert a planar I420 frame to 32-bit
// 0xAARRGGBB pixels in ANY buffer you choose (a second framebuffer, an
// offscreen image, ...). BT.601 limited range, two pixels share their chroma.
//
//   data       the frame: Y plane (width*height), then U and V planes ((width/2)*(height/2) each)
//   width/height   the plane dimensions as the decoder reports them
//   dst        destination pixels; dstPitchPixels = pixels per destination row
//   drawWidth/drawHeight   how much of the picture to write (clipped to the frame, rounded down to even)
static inline uint32_t i420Clamp(int32_t v) {
    v >>= 8;
    return v < 0 ? 0u : (v > 255 ? 255u : (uint32_t)v);
}

static inline void i420ToArgb(const uint8_t *data, uint32_t width, uint32_t height,
                              uint32_t *dst, uint32_t dstPitchPixels,
                              uint32_t drawWidth, uint32_t drawHeight) {
    if (drawWidth > width) drawWidth = width;
    if (drawHeight > height) drawHeight = height;
    drawWidth &= ~1u;
    drawHeight &= ~1u;

    const uint8_t *yPlane = data;
    const uint8_t *uPlane = yPlane + width * height;
    const uint8_t *vPlane = uPlane + (width / 2) * (height / 2);

    for (uint32_t y = 0; y < drawHeight; y += 2) {
        const uint8_t *y0 = yPlane + y * width;
        const uint8_t *y1 = y0 + width;
        const uint8_t *u  = uPlane + (y / 2) * (width / 2);
        const uint8_t *v  = vPlane + (y / 2) * (width / 2);
        uint32_t *d0 = dst + y * dstPitchPixels;
        uint32_t *d1 = d0 + dstPitchPixels;

        for (uint32_t x = 0; x < drawWidth; x += 2) {
            int32_t cu = (int32_t)u[x >> 1] - 128;
            int32_t cv = (int32_t)v[x >> 1] - 128;
            int32_t rv = 409 * cv + 128;
            int32_t gu = -100 * cu - 208 * cv + 128;
            int32_t bu = 516 * cu + 128;

            int32_t a = 298 * ((int32_t)y0[x] - 16);
            d0[x]     = 0xFF000000u | (i420Clamp(a + rv) << 16) | (i420Clamp(a + gu) << 8) | i420Clamp(a + bu);
            a = 298 * ((int32_t)y0[x + 1] - 16);
            d0[x + 1] = 0xFF000000u | (i420Clamp(a + rv) << 16) | (i420Clamp(a + gu) << 8) | i420Clamp(a + bu);
            a = 298 * ((int32_t)y1[x] - 16);
            d1[x]     = 0xFF000000u | (i420Clamp(a + rv) << 16) | (i420Clamp(a + gu) << 8) | i420Clamp(a + bu);
            a = 298 * ((int32_t)y1[x + 1] - 16);
            d1[x + 1] = 0xFF000000u | (i420Clamp(a + rv) << 16) | (i420Clamp(a + gu) << 8) | i420Clamp(a + bu);
        }
    }
}

#endif
