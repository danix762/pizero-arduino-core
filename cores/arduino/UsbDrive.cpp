#include "UsbDrive.h"
#include "sdio.h"
#include "usb_staging.h"
#include "tusb.h"
#include <string.h>

namespace {
volatile bool driveActive = false;
volatile bool ioPending = false;
volatile bool ioWrite = false;
volatile uint32_t ioLba = 0;
volatile uint32_t ioOffset = 0;
volatile uint32_t ioSize = 0;
volatile uint8_t *ioBuffer = nullptr;
uint8_t partialSector[512] __attribute__((aligned(32)));

int32_t queueIo(bool write, uint8_t lun, uint32_t lba, uint32_t offset,
                uint8_t *buffer, uint32_t size) {
    if (lun != 0 || !driveActive || ioPending) return TUD_MSC_RET_ERROR;
    if (lba >= sd_sector_count() || offset >= 512 || size == 0 || size > 512 ||
        offset + size > 512) {
        return TUD_MSC_RET_ERROR;
    }

    ioWrite = write;
    ioLba = lba;
    ioOffset = offset;
    ioSize = size;
    ioBuffer = buffer;
    __asm__ volatile("" ::: "memory");
    ioPending = true;
    return TUD_MSC_RET_ASYNC;
}
}

bool usb_drive_begin(void) {
    if (driveActive) return true;
    if (usb_kernel_staging_busy()) {
        if (sd_log) sd_log("USB drive blocked by upload", 1);
        return false;
    }

    int result = sd_init();
    if (sd_log) sd_log("USB drive sd_init", result);
    if (result != SD_OK) return false;
    if (sd_sector_count() == 0) {
        if (sd_log) sd_log("USB drive has no capacity", 0);
        return false;
    }

    driveActive = true;
    if (sd_log) sd_log("USB drive ready", sd_sector_count());
    return true;
}

void usb_drive_end(void) {
    driveActive = false;
}

bool usb_drive_active(void) {
    return driveActive;
}

void usb_drive_service(void) {
    if (!ioPending) return;
    __asm__ volatile("" ::: "memory");

    int result = SD_ERROR;
    const bool write = ioWrite;
    const uint32_t lba = ioLba;
    const uint32_t offset = ioOffset;
    const uint32_t size = ioSize;
    uint8_t *buffer = (uint8_t *)ioBuffer;

    if (driveActive && buffer && size) {
        if (write) {
            if (offset == 0 && size == 512) {
                result = sd_write_sector(lba, buffer);
            } else {
                result = sd_read_sector(lba, partialSector);
                if (result == SD_OK) {
                    memcpy(partialSector + offset, buffer, size);
                    result = sd_write_sector(lba, partialSector);
                }
            }
        } else {
            if (offset == 0 && size == 512) {
                result = sd_read_sector(lba, buffer);
            } else {
                result = sd_read_sector(lba, partialSector);
                if (result == SD_OK) memcpy(buffer, partialSector + offset, size);
            }
        }
    }

    if (result != SD_OK) driveActive = false;
    const int32_t completed = (result == SD_OK) ? (int32_t)size : (int32_t)TUD_MSC_RET_ERROR;
    ioPending = false;
    __asm__ volatile("" ::: "memory");
    tud_msc_async_io_done(completed, false);
}

extern "C" {

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                          void *buffer, uint32_t bufsize) {
    return queueIo(false, lun, lba, offset, (uint8_t *)buffer, bufsize);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset,
                           uint8_t *buffer, uint32_t bufsize) {
    return queueIo(true, lun, lba, offset, buffer, bufsize);
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendorId[8], uint8_t productId[16],
                        uint8_t productRev[4]) {
    (void)lun;
    memset(vendorId, ' ', 8);
    memset(productId, ' ', 16);
    memset(productRev, ' ', 4);
    memcpy(vendorId, "PiZero", 6);
    memcpy(productId, "Arduino SD Card", 15);
    memcpy(productRev, "0.1", 3);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    return lun == 0 && driveActive && sd_sector_count() != 0;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *blockCount, uint16_t *blockSize) {
    *blockCount = (lun == 0 && driveActive) ? sd_sector_count() : 0;
    *blockSize = 512;
}

bool tud_msc_is_writable_cb(uint8_t lun) {
    return lun == 0 && driveActive;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t powerCondition, bool start, bool loadEject) {
    (void)powerCondition;
    if (lun == 0 && loadEject) {
        if (start) {
            if (sd_sector_count() != 0) driveActive = true;
        } else {
            driveActive = false;
        }
    }
    return true;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const command[16], void *buffer, uint16_t size) {
    (void)lun;
    (void)command;
    (void)buffer;
    (void)size;
    return TUD_MSC_RET_ERROR;
}

} // extern "C"
