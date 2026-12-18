// Exposes the whole SD card to a computer as a USB Mass Storage device.
// PIZEROBOOT and PIZERODATA should appear in the host's normal file manager.
//
// IMPORTANT: this is exclusive raw access. Do not use FatFs, VideoPlayer, or
// USB kernel upload while drive mode is active. Always Eject/unmount the drive
// on the computer before uploading a sketch or removing power.

#include <UsbDrive.h>
#include "sdio.h"

static UsbDrive drive;

static void logSd(const char *message, uint32_t value) {
  Serial.print("[SD] ");
  Serial.print(message);
  Serial.print(" = ");
  Serial.println(value);
}

void setup() {
  Serial.begin(115200);
  sd_log = logSd;

  // Initialize before the USB host's first SCSI ready checks where possible.
  bool started = drive.begin();

  delay(1500);
  Serial.println("Pi Zero USB Drive mode");
  Serial.print("SD sector count: ");
  Serial.println((unsigned long)sd_sector_count());

  if (!started) {
    Serial.println("Could not start USB drive. Check the SD/CSD logs and upload activity.");
    return;
  }

  Serial.println("SD card is ready for the host file manager.");
  Serial.println("Do not access SD from the sketch. Eject on the host before uploading.");
}

void loop() {
  drive.loop(); // Performs queued SD I/O in main context, never in the USB IRQ.
  delay(1);
}
