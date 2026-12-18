#ifndef USB_DRIVE_H
#define USB_DRIVE_H

#include "usb_drive.h"

// C++ convenience wrapper for the explicit USB Mass Storage file-manager mode.
class UsbDrive {
public:
    bool begin() { return usb_drive_begin(); }
    void end() { usb_drive_end(); }
    bool active() const { return usb_drive_active(); }
    void loop() { usb_drive_service(); }
};

#endif
