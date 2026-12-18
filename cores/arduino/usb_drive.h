#ifndef USB_DRIVE_RAW_H
#define USB_DRIVE_RAW_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Explicit raw-SD file-manager mode. Only start when the sketch and host will
// not access FatFs at the same time. Actual card I/O is deferred to main context.
bool usb_drive_begin(void);
void usb_drive_end(void);
bool usb_drive_active(void);
void usb_drive_service(void);

#ifdef __cplusplus
}
#endif

#endif
