#ifndef BYTE_SOURCE_H
#define BYTE_SOURCE_H

#include <stdint.h>

// Where compressed data comes from. The decoder never knows about files, the SD
// card or memory: it only asks a ByteSource for more bytes. Derive from it to
// read from anything (FatFs file, serial, network, ...).
class ByteSource {
public:
    // Copy up to maxBytes into dst and return how many you copied.
    // Returning 0 while atEnd() is false means "nothing available right now".
    virtual uint32_t read(uint8_t *dst, uint32_t maxBytes) = 0;

    // True when the last byte of the stream has been returned by read().
    virtual bool atEnd() = 0;

protected:
    ~ByteSource() {}     // not virtual on purpose: nothing deletes through this type
};

// A clip that lives in memory (for example an array from `xxd -i clip.h264`).
class MemorySource : public ByteSource {
public:
    MemorySource(const uint8_t *data, uint32_t length) : data_(data), length_(length), pos_(0) {}

    uint32_t read(uint8_t *dst, uint32_t maxBytes) {
        uint32_t n = length_ - pos_;
        if (n > maxBytes) n = maxBytes;
        for (uint32_t i = 0; i < n; i++) dst[i] = data_[pos_ + i];
        pos_ += n;
        return n;
    }
    bool atEnd() { return pos_ >= length_; }
    void rewind() { pos_ = 0; }

private:
    const uint8_t *data_;
    uint32_t length_;
    uint32_t pos_;
};

#endif
