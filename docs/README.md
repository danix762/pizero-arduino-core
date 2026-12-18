# Pi Zero Arduino core documentation

These guides explain how to install, boot, use, and troubleshoot the bare-metal Arduino core for
the **original Raspberry Pi Zero (BCM2835)**.

Current documented release: **v0.2.0-alpha** — see the
[release notes](../RELEASE_NOTES.md) and
[GitHub release](https://github.com/danix762/pizero-arduino-core/releases/tag/v0.2.0-alpha).

## Start here

If this is your first time using the core, follow the guides in this order:

1. **[Getting started](getting-started.md)** — install the tools, prepare a card, upload Blink,
   and open USB serial.
2. **[SD cards and FatFs](sd-card.md)** — understand the two partitions, firmware files, upload
   process, and file access.
3. **[Pins and peripherals](peripherals.md)** — GPIO numbering, wiring safety, UART, I2C, SPI,
   USB, display, and BCM2835 extras.
4. **[H.264 video](video.md)** — optional experimental VideoCore decoding and rendering.
5. **[USB kernel upload](usb-kernel-staging.md)** — default background USB uploads with SD
   read-back verification, backup, activation, and automatic reset.
6. **[USB Drive mode](usb-drive.md)** — mount the SD card in a host file manager over USB, with
   exclusive raw-access and eject rules.
7. **[Troubleshooting](troubleshooting.md)** — what to check when the IDE, card, USB, SD, or video
   does not work.

## What “bare metal” means here

This project does **not** run inside Raspberry Pi OS or any other Linux installation. Uploading a
sketch writes an executable named `kernel.img`. The Pi firmware loads that file at power-on, and
the sketch takes control of the board:

```text
Arduino sketch
      │
      ▼
ARM bare-metal compiler in the Arduino IDE
      │
      ▼
kernel.img on the SD card's PIZEROBOOT partition
      │
      ▼
Raspberry Pi boot firmware → core startup → setup() → loop()
```

There is no Linux command line, SSH, package manager, desktop, or process scheduler underneath the
sketch. A crash or infinite loop can stop the whole program. Returning from `loop()` is normal;
the core calls it repeatedly.

**USB is the default upload method for cores that include the background service.** The service
verifies the new file, preserves the previous kernel as `kernel.img.bak`, activates the upload,
and resets into it automatically. For the first upload or a broken
sketch, select the **SD Card (recovery/first upload)** method and copy `kernel.img` to a mounted
card as before. Newly formatted cards already include a responsive Blink image, so their first
custom upload can use USB immediately.

## Words used in the guides

| Term | Meaning |
|---|---|
| Core | The Arduino board support package in this repository |
| Sketch | Your Arduino `.ino` program with `setup()` and `loop()` |
| `kernel.img` | The compiled sketch plus this core, in the format the Pi firmware boots |
| `PIZEROBOOT` | First FAT32 partition; firmware, `config.txt`, and `kernel.img` |
| `PIZERODATA` | Second FAT32 partition; files used by sketches and the video example |
| `0:` / `1:` | FatFs logical paths for `PIZEROBOOT` / `PIZERODATA` |
| `Serial` | USB serial between the Pi Zero's **USB** port and a computer |
| `Serial1` | Hardware UART on GPIO 14 and 15 |
| Bare metal | Software running directly on the hardware without Linux or an RTOS |

## Bundled examples

In the Arduino IDE, look under **File → Examples → BCM2835Extras**:

| Example | What it is for | Extra hardware |
|---|---|---|
| **BoardInfo** | Print board, firmware, memory, clock, temperature, and RNG information | USB serial |
| **SelfTest** | Check RNG, mailbox information, clocks, and watchdog behavior | USB serial; no wiring |
| **GpclkLoopback** | Exercise general-purpose clock output | One jumper, as described in the sketch |
| **VideoPlayback** | Decode and display `1:/test.h264` repeatedly | HDMI display and second SD partition |
| **KernelStaging** | Check the default background USB upload service | USB serial and host Python/pyserial |
| **UsbDrive** | Mount `PIZEROBOOT` and `PIZERODATA` in the host file manager | USB data cable; exclusive SD access |

The Blink sketch in [Getting started](getting-started.md) needs no external wiring because it uses
the Pi Zero's on-board activity LED.

## Before relying on it

This is an **early-alpha hobby project**, not a mature replacement for every Arduino board or for
Raspberry Pi OS. Testing has primarily been on one original Pi Zero. SD writes, background USB
service, display features, and video need particular caution. Read the limitations in each guide
and keep backups of anything important.

## Getting help

First check [Troubleshooting](troubleshooting.md). If you are still stuck, open a
[GitHub issue](https://github.com/danix762/pizero-arduino-core/issues) with:

- Your exact Pi Zero model
- The core version or commit
- Your computer's OS and ARM compiler version
- The smallest sketch that demonstrates the problem
- What you expected, what happened, and any USB-serial/fault output
- Your SD-card layout if the problem involves booting, files, or video

[Back to the project overview](../README.md)
