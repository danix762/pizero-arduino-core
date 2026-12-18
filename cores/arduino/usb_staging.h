#ifndef USB_STAGING_DAEMON_H
#define USB_STAGING_DAEMON_H

#include <stdbool.h>

// Cooperative USB kernel upload service. Enabled by default; compile the core
// with -DUSB_KERNEL_STAGING_ENABLE=0 to disable protocol handling.
#ifndef USB_KERNEL_STAGING_ENABLE
#define USB_KERNEL_STAGING_ENABLE 1
#endif

// Reset into the activated kernel 500 ms after the success response is sent.
// Compile with -DUSB_KERNEL_UPLOAD_AUTO_RESET=0 to require a manual reboot.
#ifndef USB_KERNEL_UPLOAD_AUTO_RESET
#define USB_KERNEL_UPLOAD_AUTO_RESET 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Called from main() and delay(). Only PIZERO_ protocol input is consumed.
void usb_kernel_staging_service(void);
bool usb_kernel_staging_busy(void);

#ifdef __cplusplus
}
#endif

#endif
