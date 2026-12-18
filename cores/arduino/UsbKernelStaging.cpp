#include "UsbKernelStaging.h"
#include "usb_staging.h"
#include "usb_drive.h"

#include "Arduino.h"
#include "USBSerial.h"
#include <stdlib.h>
#include <string.h>

namespace {
const uint8_t FrameTypeData = 'D';
const uint8_t FrameTypeFinish = 'F';
const uint8_t FrameTypeCancel = 'C';

UsbKernelStaging coreStaging;
}

extern "C" void usb_kernel_staging_service(void) {
#if USB_KERNEL_STAGING_ENABLE
    coreStaging.loop();
#endif
}

extern "C" bool usb_kernel_staging_busy(void) {
#if USB_KERNEL_STAGING_ENABLE
    return coreStaging.busy() || coreStaging.resetPending();
#else
    return false;
#endif
}

UsbKernelStaging::UsbKernelStaging()
    : mounted_(false), fileOpen_(false), frameMode_(false), resetPending_(false),
      state_(StateIdle), expectedSize_(0), expectedCrc_(0), receivedSize_(0), nextSequence_(0),
      lastActivityMs_(0), resetAtMs_(0), commandLength_(0), frameLength_(0), frameExpected_(0) {}

bool UsbKernelStaging::begin() {
    if (mounted_) return true;

    FRESULT result = f_mount(&fs_, "0:", 1);
    if (result != FR_OK) {
        state_ = StateError;
        Serial.print("PIZERO_ERROR mount ");
        Serial.println((int)result);
        return false;
    }

    mounted_ = true;
    state_ = StateIdle;
    resetPending_ = false;
    return true;
}

uint16_t UsbKernelStaging::read16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

uint32_t UsbKernelStaging::read32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint32_t UsbKernelStaging::crcUpdate(uint32_t crc, const uint8_t *data, uint32_t length) {
    while (length--) {
        crc ^= *data++;
        for (uint8_t bit = 0; bit < 8; ++bit) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return crc;
}

void UsbKernelStaging::printHex32(uint32_t value) {
    char text[9];
    for (uint8_t i = 0; i < 8; ++i) {
        text[i] = "0123456789abcdef"[(value >> (28 - i * 4)) & 0x0F];
    }
    text[8] = 0;
    Serial.print(text);
}

void UsbKernelStaging::sendSizeAndCrc(const char *prefix, uint32_t size, uint32_t crc) {
    Serial.print(prefix);
    Serial.print((unsigned long)size);
    Serial.print(" ");
    printHex32(crc);
    Serial.println();
}

void UsbKernelStaging::sendAck(uint32_t sequence) {
    Serial.print("PIZERO_ACK ");
    Serial.println((unsigned long)sequence);
}

void UsbKernelStaging::sendNack(uint32_t sequence, const char *reason) {
    Serial.print("PIZERO_NACK ");
    Serial.print((unsigned long)sequence);
    Serial.print(" ");
    Serial.println(reason);
}

void UsbKernelStaging::fail(const char *reason, int code) {
    if (fileOpen_) {
        f_close(&file_);
        fileOpen_ = false;
    }
    state_ = StateError;
    frameMode_ = false;
    frameLength_ = 0;
    frameExpected_ = 0;
    commandLength_ = 0;

    Serial.print("PIZERO_ERROR ");
    Serial.print(reason);
    if (code >= 0) {
        Serial.print(" ");
        Serial.println(code);
    } else {
        Serial.println();
    }
}

void UsbKernelStaging::abortTransfer(bool notify) {
    if (fileOpen_) {
        f_close(&file_);
        fileOpen_ = false;
    }
    state_ = StateIdle;
    frameMode_ = false;
    resetPending_ = false;
    expectedSize_ = 0;
    expectedCrc_ = 0;
    receivedSize_ = 0;
    nextSequence_ = 0;
    frameLength_ = 0;
    frameExpected_ = 0;
    commandLength_ = 0;
    if (notify) Serial.println("PIZERO_CANCELLED");
}

void UsbKernelStaging::startTransfer(const char *arguments) {
    if (usb_drive_active()) {
        fail("usb_drive_active");
        return;
    }
    if (state_ == StateReceiving) {
        fail("busy");
        return;
    }

    char *end = nullptr;
    unsigned long size = strtoul(arguments, &end, 10);
    if (end == arguments) {
        fail("bad_size");
        return;
    }

    while (*end == ' ') ++end;
    const char *crcText = end;
    unsigned long crc = strtoul(crcText, &end, 16);
    if (end == crcText) {
        fail("bad_crc");
        return;
    }
    while (*end == ' ') ++end;
    if (*end != 0) {
        fail("bad_command");
        return;
    }
    if (size == 0 || size > MaxKernelSize) {
        fail("size_limit");
        return;
    }

    if (!mounted_) {
        FRESULT mountResult = f_mount(&fs_, "0:", 1);
        if (mountResult != FR_OK) {
            fail("mount", mountResult);
            return;
        }
        mounted_ = true;
    }

    FRESULT result = f_open(&file_, path(), FA_WRITE | FA_CREATE_ALWAYS);
    if (result != FR_OK) {
        fail("open", result);
        return;
    }

    fileOpen_ = true;
    state_ = StateReceiving;
    frameMode_ = true;
    expectedSize_ = (uint32_t)size;
    expectedCrc_ = (uint32_t)crc;
    receivedSize_ = 0;
    nextSequence_ = 0;
    frameLength_ = 0;
    frameExpected_ = 0;
    lastActivityMs_ = millis();

    Serial.print("PIZERO_READY ");
    Serial.println((unsigned int)ChunkCapacity);
}

void UsbKernelStaging::consumeCommandByte(uint8_t value) {
    if (value == '\r') return;
    if (value == '\n') {
        command_[commandLength_] = 0;
        handleCommand();
        commandLength_ = 0;
        return;
    }

    if (commandLength_ + 1 >= CommandCapacity) {
        commandLength_ = 0;
        return;
    }
    command_[commandLength_++] = (char)value;
}

void UsbKernelStaging::handleCommand() {
    if (commandLength_ == 0) return;

    if (strcmp(command_, "PIZERO_CANCEL") == 0) {
        abortTransfer(true);
        return;
    }
    if (strncmp(command_, "PIZERO_STAGE ", 13) == 0) {
        startTransfer(command_ + 13);
        return;
    }
    if (strcmp(command_, "PIZERO_FINISH") == 0) {
        finishTransfer();
        return;
    }
    if (strncmp(command_, "PIZERO_", 7) == 0) {
        fail("unknown_command");
    }
    // Non-protocol serial bytes are left unread by loop() for the sketch.
}

void UsbKernelStaging::consumeFrameByte(uint8_t value) {
    if (frameLength_ == 0) {
        if (value != 'P') return;
        frame_[frameLength_++] = value;
        return;
    }
    if (frameLength_ == 1 && value != 'Z') {
        frameLength_ = (value == 'P') ? 1 : 0;
        frame_[0] = 'P';
        return;
    }

    frame_[frameLength_++] = value;

    if (frameLength_ == 10) {
        uint16_t payloadLength = read16(frame_ + 8);
        if (payloadLength > ChunkCapacity) {
            frameLength_ = 0;
            frameExpected_ = 0;
            fail("frame_length");
            return;
        }
        frameExpected_ = payloadLength + 14;
    }

    if (frameExpected_ != 0 && frameLength_ == frameExpected_) {
        handleFrame();
        frameLength_ = 0;
        frameExpected_ = 0;
        if (state_ != StateReceiving) frameMode_ = false;
    }
}

void UsbKernelStaging::handleFrame() {
    const uint8_t type = frame_[2];
    const uint32_t sequence = read32(frame_ + 4);
    const uint16_t payloadLength = read16(frame_ + 8);

    if (type == FrameTypeCancel) {
        abortTransfer(true);
        return;
    }
    if (type != FrameTypeData && type != FrameTypeFinish) {
        sendNack(sequence, "type");
        return;
    }

    uint32_t crc = 0xFFFFFFFFUL;
    crc = crcUpdate(crc, frame_ + 2, 8);
    crc = crcUpdate(crc, frame_ + 10, payloadLength);
    crc = crcFinish(crc);
    const uint32_t suppliedCrc = read32(frame_ + 10 + payloadLength);
    if (crc != suppliedCrc) {
        sendNack(sequence, "crc");
        return;
    }

    if (type == FrameTypeFinish) {
        if (sequence != nextSequence_) {
            sendNack(sequence, "sequence");
            return;
        }
        finishTransfer();
        return;
    }

    // If an ACK was lost, the host repeats the previous chunk. Acknowledge it
    // without writing the same bytes twice.
    if (nextSequence_ != 0 && sequence == nextSequence_ - 1) {
        sendAck(sequence);
        return;
    }
    if (sequence != nextSequence_) {
        sendNack(sequence, "sequence");
        return;
    }
    if (payloadLength == 0 || receivedSize_ > expectedSize_ ||
        payloadLength > expectedSize_ - receivedSize_) {
        sendNack(sequence, "length");
        return;
    }

    UINT written = 0;
    FRESULT result = f_write(&file_, frame_ + 10, payloadLength, &written);
    if (result != FR_OK) {
        fail("write", result);
        return;
    }
    if (written != payloadLength) {
        fail("short_write");
        return;
    }

    receivedSize_ += payloadLength;
    ++nextSequence_;
    sendAck(sequence);
}

bool UsbKernelStaging::activateVerifiedFile() {
    // Keep one previous kernel for manual recovery. FatFs rename does not
    // replace an existing destination, so remove only the old backup first.
    FRESULT result = f_unlink(backupPath());
    if (result != FR_OK && result != FR_NO_FILE) {
        fail("backup_remove", result);
        return false;
    }

    result = f_rename(activePath(), backupPath());
    if (result != FR_OK) {
        fail("backup_rename", result);
        return false;
    }

    result = f_rename(path(), activePath());
    if (result == FR_OK) return true;

    const int activationError = result;
    FRESULT rollbackResult = f_rename(backupPath(), activePath());
    if (rollbackResult != FR_OK) {
        fail("activate_rollback", rollbackResult);
    } else {
        fail("activate", activationError);
    }
    return false;
}

void UsbKernelStaging::finishTransfer() {
    if (state_ != StateReceiving) {
        fail("not_receiving");
        return;
    }
    if (receivedSize_ != expectedSize_) {
        fail("incomplete");
        return;
    }

    FRESULT result = f_sync(&file_);
    if (result != FR_OK) {
        fail("sync", result);
        return;
    }
    result = f_close(&file_);
    fileOpen_ = false;
    if (result != FR_OK) {
        fail("close", result);
        return;
    }

    // Reopen and read the actual SD-card contents rather than trusting the CRC
    // calculated on bytes before they were written.
    result = f_open(&file_, path(), FA_READ);
    if (result != FR_OK) {
        fail("verify_open", result);
        return;
    }
    fileOpen_ = true;

    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t total = 0;
    for (;;) {
        UINT count = 0;
        result = f_read(&file_, frame_, ChunkCapacity, &count);
        if (result != FR_OK) {
            fail("verify_read", result);
            return;
        }
        if (count == 0) break;
        crc = crcUpdate(crc, frame_, count);
        total += count;
        if (total > expectedSize_) break;
    }

    result = f_close(&file_);
    fileOpen_ = false;
    if (result != FR_OK) {
        fail("verify_close", result);
        return;
    }
    crc = crcFinish(crc);

    if (total != expectedSize_ || crc != expectedCrc_) {
        state_ = StateError;
        sendSizeAndCrc("PIZERO_MISMATCH ", total, crc);
        return;
    }

    if (!activateVerifiedFile()) return;

    frameMode_ = false;
    state_ = StateVerified;
    sendSizeAndCrc("PIZERO_ACTIVATED ", total, crc);
    Serial.flush();

#if USB_KERNEL_UPLOAD_AUTO_RESET
    // Return to loop() first so no FatFs/protocol call is active when the
    // watchdog fires. The delay gives the host time to read the response.
    resetPending_ = true;
    resetAtMs_ = millis() + 500;
#endif
}

void UsbKernelStaging::resetBoard() {
    // BCM2835 watchdog full reset, matching BCM2835Extras::reset().
    volatile uint32_t &resetControl = *(volatile uint32_t *)0x2010001CUL;
    volatile uint32_t &watchdog = *(volatile uint32_t *)0x20100024UL;
    watchdog = 0x5A000000UL | 10u;
    resetControl = 0x5A000000UL | (resetControl & 0xFFFFFFCFUL) | 0x00000020UL;
    for (;;) { }
}

bool UsbKernelStaging::protocolInputPending() {
    int available = Serial.available();
    if (available <= 0) return false;

    uint8_t prefix[7];
    size_t wanted = (available < (int)sizeof(prefix)) ? (size_t)available : sizeof(prefix);
    size_t count = Serial.peek(prefix, wanted);
    if (count == 0 || prefix[0] != 'P') return false;

    // PZ introduces a binary cancel frame when no transfer is active. Other
    // binary traffic is left alone unless a PIZERO_STAGE command armed it.
    if (count >= 2 && prefix[1] == 'Z') {
        frameMode_ = true;
        lastActivityMs_ = millis();
        return true;
    }

    static const char commandPrefix[] = "PIZERO_";
    for (uint8_t i = 1; i < sizeof(prefix); ++i) {
        if (i >= count) return false; // Wait for the rest of a possible prefix.
        if (prefix[i] != (uint8_t)commandPrefix[i]) return false;
    }
    return true;
}

void UsbKernelStaging::loop() {
    if (resetPending_) {
        if ((int32_t)(millis() - resetAtMs_) >= 0) resetBoard();
        return;
    }

    if (state_ == StateReceiving &&
        (uint32_t)(millis() - lastActivityMs_) > TransferTimeoutMs) {
        fail("timeout");
        return;
    }

    while (Serial.available()) {
        if (!frameMode_ && commandLength_ == 0 && !protocolInputPending()) return;

        int value = Serial.read();
        if (value < 0) break;
        lastActivityMs_ = millis();

        if (frameMode_) consumeFrameByte((uint8_t)value);
        else consumeCommandByte((uint8_t)value);
    }
}
