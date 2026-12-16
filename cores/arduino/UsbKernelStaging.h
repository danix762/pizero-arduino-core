#ifndef USB_KERNEL_STAGING_H
#define USB_KERNEL_STAGING_H

#include <stdint.h>
#include "ff.h"

// Receives a kernel over USB Serial and stages it as 0:/kernel.img.new.
// After a complete SD read-back verifies its size and CRC-32, the current
// kernel.img becomes kernel.img.bak and the verified file becomes kernel.img.
// After flushing the success response, the core resets into the new kernel.
//
// The core services one instance automatically by default. Ordinary serial
// bytes are left for the sketch; only the PIZERO_ protocol is intercepted.
// FatFs volume 0 is mounted lazily when an upload starts, not at boot.
class UsbKernelStaging {
public:
    enum State : uint8_t {
        StateIdle,
        StateReceiving,
        StateVerified,
        StateError
    };

    UsbKernelStaging();

    // Optional early mount. The automatic core service mounts lazily instead.
    bool begin();

    // Services commands, data frames, and transfer timeouts from the main loop.
    void loop();

    State state() const { return state_; }
    bool busy() const { return state_ == StateReceiving; }
    bool verified() const { return state_ == StateVerified; } // verified and activated
    bool resetPending() const { return resetPending_; }
    uint32_t bytesReceived() const { return receivedSize_; }
    const char *path() const { return "0:/kernel.img.new"; }
    const char *activePath() const { return "0:/kernel.img"; }
    const char *backupPath() const { return "0:/kernel.img.bak"; }

private:
    enum : uint16_t {
        ChunkCapacity = 512,
        CommandCapacity = 96,
        FrameCapacity = ChunkCapacity + 14
    };

    static const uint32_t MaxKernelSize = 1024UL * 1024UL;
    static const uint32_t TransferTimeoutMs = 15000;

    FATFS fs_;
    FIL file_;
    bool mounted_;
    bool fileOpen_;
    bool frameMode_;
    bool resetPending_;
    State state_;

    uint32_t expectedSize_;
    uint32_t expectedCrc_;
    uint32_t receivedSize_;
    uint32_t nextSequence_;
    uint32_t lastActivityMs_;
    uint32_t resetAtMs_;

    char command_[CommandCapacity];
    uint16_t commandLength_;

    uint8_t frame_[FrameCapacity];
    uint16_t frameLength_;
    uint16_t frameExpected_;

    void consumeCommandByte(uint8_t value);
    void consumeFrameByte(uint8_t value);
    void handleCommand();
    void handleFrame();
    void startTransfer(const char *arguments);
    void finishTransfer();
    bool activateVerifiedFile();
    bool protocolInputPending();
    void resetBoard();
    void abortTransfer(bool notify);
    void fail(const char *reason, int code = -1);

    void sendAck(uint32_t sequence);
    void sendNack(uint32_t sequence, const char *reason);
    void sendSizeAndCrc(const char *prefix, uint32_t size, uint32_t crc);
    void printHex32(uint32_t value);

    static uint16_t read16(const uint8_t *p);
    static uint32_t read32(const uint8_t *p);
    static uint32_t crcUpdate(uint32_t crc, const uint8_t *data, uint32_t length);
    static uint32_t crcFinish(uint32_t crc) { return ~crc; }
};

#endif
