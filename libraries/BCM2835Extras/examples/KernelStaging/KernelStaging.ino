// Tests the core's default cooperative USB kernel upload service.
// Any sketch with a responsive loop()/delay() now accepts PIZERO_ uploads;
// no staging object or sketch-specific receiver is required.
//
// Upload with the normal USB method:
//   1. Select the Pi Zero's USB CDC port in the Arduino IDE.
//   2. Click Upload.
//   3. After verification and activation, the Pi resets into the new kernel.
//
// The verified upload becomes 0:/kernel.img. The previous kernel is preserved
// as 0:/kernel.img.bak. A crashed/busy sketch still requires SD-card recovery.

#include <usb_staging.h>

void setup() {
  Serial.begin(115200);
  delay(1500);
#if USB_KERNEL_STAGING_ENABLE
  Serial.println("USB kernel upload service is enabled.");
#else
  Serial.println("USB kernel upload service is disabled.");
#endif
  Serial.println("Ordinary Serial input remains available to the sketch.");
}

void loop() {
  delay(1000);
}
