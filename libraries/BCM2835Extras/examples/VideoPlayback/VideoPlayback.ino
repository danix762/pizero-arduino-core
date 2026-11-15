// Plays 1:/test.h264 from the SD card in a loop, using the hardware decoder and the
// hardware renderer, paced to the stream's frame rate.
//
// The file must be a raw H.264 "Annex B" stream (start codes 00 00 00 01), for example:
//   ffmpeg -i input.mp4 -c:v libx264 -profile:v baseline -pix_fmt yuv420p -f h264 test.h264

#include "Display.h"
#include "ff.h"
#include "VideoPlayer.h"
#include "VcLog.h"

// A ByteSource that reads a file through FatFs. (This lives in the sketch, not in
// the library, so the library does not depend on the file system.)
class FatFsSource : public ByteSource {
public:
    explicit FatFsSource(const char *path) : path_(path), open_(false) {}

    bool open()  { open_ = (f_open(&file_, path_, FA_READ) == FR_OK); return open_; }
    void close() { if (open_) { f_close(&file_); open_ = false; } }

    uint32_t read(uint8_t *dst, uint32_t maxBytes) {
        UINT n = 0;
        if (!open_ || f_read(&file_, dst, maxBytes, &n) != FR_OK) return 0;
        return n;
    }
    bool atEnd() { return !open_ || f_eof(&file_); }

private:
    const char *path_;
    FIL  file_;
    bool open_;
};

static Display     display;
static FATFS       fs;
static VideoPlayer player;
static FatFsSource clip("1:/test.h264");

static int lines = 0;
static void say(uint32_t color, const char *text) {
    if (lines >= 44) { display.fillScreen(0xFF101820u); display.setCursor(10, 10); lines = 0; }
    display.setTextColor(color);
    display.println(text);
    lines++;
}
static void logToScreen(void *, int level, const char *text) {
    say(level == VC_LOG_ERROR ? 0xFFFF4040u : 0xFFFFFFFFu, text);
}
static void sayNumber(const char *label, uint32_t v) { vcLogHex(VC_LOG_INFO, label, v); }

void setup() {
    f_mount(&fs, "1:", 1);
    if (!display.begin(1280, 720)) return;
    display.fillScreen(0xFF101820u);
    display.setCursor(10, 10);
    display.setTextSize(1);
    vcSetLogger(logToScreen, nullptr, VC_LOG_INFO);

    if (!player.begin()) { say(0xFFFF4040u, "player.begin() failed"); return; }

    // The stream's own frame rate is used when it reports one. If your clip plays at the
    // wrong speed, set it here (num, den), e.g. 25 fps:
    //   player.setFrameRate(25, 1);
}

void loop() {
    if (!clip.open()) { say(0xFFFF4040u, "cannot open 1:/test.h264"); delay(2000); return; }

    bool ok = player.play(clip);
    clip.close();

    // The renderer is gone again after play(), so the text is visible.
    display.fillScreen(0xFF101820u);
    display.setCursor(10, 10);
    lines = 0;
    const VideoPlayer::Stats &s = player.stats();
    say(ok ? 0xFF00FF00u : 0xFFFF4040u, ok ? "playback finished" : player.errorName());
    sayNumber("frames shown: ", s.framesPresented);
    sayNumber("bytes fed:    ", s.bytesFed);
    sayNumber("time (ms):    ", s.playTimeMs);
    sayNumber("size:         ", (s.width << 16) | s.height);
    sayNumber("fps used:     ", s.frameRateNum);
    sayNumber("fps den:      ", s.frameRateDen);
    delay(2000);
}
