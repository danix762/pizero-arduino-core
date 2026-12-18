# H.264 video playback (experimental)

The core includes a small VideoCore stack for hardware H.264 decoding and rendering. It implements
VCHIQ communication, MMAL component messaging, decoder buffer handling, frame pacing, and a
hardware renderer. This is new, experimental code—not a general media-player framework.

## What it supports

- Raw **Annex-B H.264 elementary streams**
- Hardware decoding through `ril.video_decode`
- Hardware rendering through `ril.video_render`
- Stream-reported or caller-selected frame pacing
- Blocking and non-blocking playback APIs
- Optional decoded-frame callbacks in planar I420 format

It does **not** currently provide MP4/MKV demuxing, audio playback, subtitles, network streaming,
or mid-stream resolution/format changes.

## Before you start

Complete [Getting started](getting-started.md) first. You also need:

- An original Pi Zero with known-good boot firmware
- An HDMI display and cable
- A card with both `PIZEROBOOT` and `PIZERODATA`; see [SD cards and FatFs](sd-card.md)
- `ffmpeg` on your computer to prepare a compatible clip
- A short test video you are allowed to use

Start with a short, modest-resolution clip rather than a long high-bitrate recording. The current
SD and VideoCore shared-memory paths favor correctness over performance, and only a narrow set of
hardware has been tried.

## 1. Convert a video

For example:

```bash
ffmpeg -i input.mp4 -an -c:v libx264 -profile:v baseline -pix_fmt yuv420p -f h264 test.h264
```

The options mean:

- `-an`: discard audio; the player does not play it
- `-c:v libx264`: encode video as H.264
- `-profile:v baseline`: choose a conservative H.264 profile for initial testing
- `-pix_fmt yuv420p`: use the expected 4:2:0 pixel layout
- `-f h264`: output a raw elementary stream, not an MP4 container

Annex-B streams contain H.264 start codes such as `00 00 00 01`. Simply renaming `input.mp4` to
`test.h264` does not convert it.

If playback rate detection is unreliable for a clip, you can explicitly set the rate in the sketch:

```cpp
player.setFrameRate(25, 1); // 25 frames per second
```

If neither the stream nor the caller supplies a usable rate, the player defaults to 30 fps.

## 2. Copy the clip to the correct partition

Mount **`PIZERODATA`** and copy `test.h264` into its root directory. The resulting FatFs path must
be exactly:

```text
1:/test.h264
```

Do not put the clip on `PIZEROBOOT`, and do not put it in a subdirectory unless you also change
the path in the example. If the card is still in the Pi, you can copy it through the host file
manager using [USB Drive mode](usb-drive.md); eject it there before returning to video playback.

## 3. Run the example

Open:

**File → Examples → BCM2835Extras → VideoPlayback**

The source is also at
[`libraries/BCM2835Extras/examples/VideoPlayback/VideoPlayback.ino`](../libraries/BCM2835Extras/examples/VideoPlayback/VideoPlayback.ino).

The example:

1. Mounts FatFs volume `1:`
2. Initializes a 1280×720 framebuffer for status messages
3. Calls `player.begin()` once to connect to VideoCore
4. Opens `1:/test.h264`
5. Plays it with the hardware decoder and renderer
6. Shows playback statistics and repeats after a delay

Upload the sketch, safely eject the card, connect the HDMI display, and power the Pi. During
playback the hardware renderer overlays the framebuffer. When playback stops and the renderer is
removed, the example's text becomes visible again.

If the file cannot be opened, the example prints `cannot open 1:/test.h264` and retries. Check the
partition, filename, and mount result first.

## Using `VideoPlayer` in your own sketch

The main API is in [`cores/arduino/VideoPlayer.h`](../cores/arduino/VideoPlayer.h).

### Recommended lifetime

Prefer a static or global `VideoPlayer`, as in the example. The object contains substantial decoder
input storage, and playback also allocates VideoCore/shared-memory resources. Keep it alive while
using it.

### Blocking playback

```cpp
player.begin();          // Once, after the core has started
bool ok = player.play(source);
```

`play()` feeds the complete stream, waits for it to finish, tears down the decoder/renderer, and
returns whether `error()` is `ErrNone`. Rewind or reopen the source before playing it again.

Blocking playback loops inside `update()`, so it does not return to your sketch's main loop. The
core explicitly services normal USB and USB kernel uploads between playback updates and during the
short shutdown/drain waits. Interrupt-driven TinyUSB servicing is also enabled by default. FatFs,
SD writes, and activation remain in main context. Use the non-blocking API when your own application
logic must continue during playback.

### Non-blocking playback

Use this lifecycle:

1. Call `player.start(source)` after a successful `begin()`.
2. Call `player.update()` regularly from your main loop.
3. While `update()` returns `true`, playback is still active.
4. When it returns `false`, call `player.stop()` to tear down playback resources.
5. Inspect `player.error()`, `player.errorName()`, and `player.stats()`.

Do not turn this into a tight `while (player.update()) {}` loop if your goal is to keep other work
running; call it as part of your sketch's state machine instead.

### Data sources

`VideoPlayer` reads compressed bytes through `ByteSource` and does not depend directly on FatFs.
The example implements a FatFs-backed source. `MemorySource` is provided for a stream already in
memory.

A custom `ByteSource` must follow two rules:

- `read()` returns the number of bytes copied, up to `maxBytes`.
- `atEnd()` becomes true only after the final byte has been returned.

Returning zero while `atEnd()` is false means “no data right now.” Be careful with custom sources:
a permanent read stall before end-of-input can prevent playback from finishing. A file-read error
should not be silently treated as an endless temporary stall.

### Statistics and errors

`player.stats()` reports frames presented, bytes fed, play time, dimensions, pacing rate,
end-of-stream, and timeout state. `player.errorName()` gives a short error description.

In the current implementation, an **idle timeout after input ends can still make `play()` return
`true`**. If exact completion matters, also check:

```cpp
bool cleanEnd = player.stats().endOfStream && !player.stats().timedOut;
```

This is a current implementation limitation, not a guarantee that every frame reached the display.

### Raw I420 callbacks

`setFrameCallback()` disables the hardware renderer and delivers decoded frames to your function
instead. A `VideoFrame` describes:

- Buffer pointer and byte length
- Allocated width and height
- Visible crop width and height
- Pixel encoding

For I420, the Y plane is followed by half-resolution U and V planes. The player releases the frame
immediately after the callback returns, so copy any data you need to retain. [`I420.h`](../cores/arduino/I420.h)
contains optional ARM-side BT.601 conversion helpers; conversion and large framebuffer copies can
be expensive on the ARM1176 CPU.

Call `setFrameCallback(nullptr, nullptr)` before the next playback to return to hardware rendering.

## If playback fails

- **Cannot open file:** verify `PIZERODATA`, the second partition, and `1:/test.h264`.
- **Decoder never reports a format:** reconvert as raw baseline H.264/yuv420p; do not use MP4.
- **Wrong speed:** set `player.setFrameRate(num, den)` explicitly.
- **VideoCore/link/allocation failure:** run **BoardInfo** and record ARM/GPU memory, firmware, and
  board details for an issue report. There is not yet a universally validated `gpu_mem` setting.
- **USB serial or upload stalls during playback:** update to a core with playback USB hooks, then
  check for other blocking code before/after `play()`. Your own loop still cannot run until blocking
  playback returns; use non-blocking playback for interactive application logic.
- **Format changes in the middle of a clip:** not supported; normalize the clip with `ffmpeg`.

See [Troubleshooting](troubleshooting.md) for boot, upload, SD, and USB checks.
