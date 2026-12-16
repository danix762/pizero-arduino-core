#pragma once
#include <stdint.h>

// 1 = TinyUSB is also serviced by a 1 kHz timer interrupt (default).
// This interrupt handles USB transport only. FatFs, SD writes, and kernel
// activation always remain in main context. UsbGuard prevents public USB
// calls from overlapping the interrupt service.
#ifndef USB_BG_ENABLE
#define USB_BG_ENABLE     1
#endif

// 1 = delay(), the main loop, and blocking video playback also service USB.
// Keeping both paths enabled is intentional; override only for testing.
#ifndef USB_MAIN_SERVICE
#define USB_MAIN_SERVICE  1
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern volatile uint32_t usb_app_depth;   // >0 while main code is inside a USB call
extern volatile uint32_t usb_bg_runs;     // diagnostics: ticks that serviced USB
extern volatile uint32_t usb_bg_skips;    // diagnostics: ticks skipped because main was in USB

void usb_bg_start(void);
void usb_service_main(void);              // guarded usb_task() for main-context loops

#ifdef __cplusplus
}

// Put "UsbGuard g;" as the first line of every public USB method.
struct UsbGuard {
  UsbGuard()  { usb_app_depth = usb_app_depth + 1; }
  ~UsbGuard() { usb_app_depth = usb_app_depth - 1; }
};
#endif
