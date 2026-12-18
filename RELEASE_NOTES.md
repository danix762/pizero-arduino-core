# v0.2.0-alpha — Verified USB uploads and USB Drive mode

The second public alpha of the **bare-metal Arduino core for the original Raspberry Pi Zero
(BCM2835)**. Arduino sketches run directly on the hardware as `kernel.img`, with no Linux or RTOS
underneath.

This release is a substantial upgrade from the initial `v0.1.0-alpha`: it adds verified USB kernel
uploads with automatic reset, host file-manager access to the SD card, a first-boot SD image,
interrupt-driven USB servicing, and much more complete documentation.

## Highlights

### Verified USB kernel uploads

- Enabled by default in responsive sketches; no dedicated receiver sketch is required
- Existing USB CDC serial transport—no DFU bootloader or DMA required
- 512-byte chunks with sequence numbers, CRC-32, acknowledgements, retries, and duplicate suppression
- Closes, reopens, and reads the staged file back from SD before activation
- Preserves the previous kernel as `kernel.img.bak`
- Activates the verified file as `kernel.img` and automatically resets after a 500 ms response delay
- Attempts to restore the previous kernel if activation fails
- Cooperative servicing runs in the main loop, `delay()`, and blocking `VideoPlayer::play()`
- SD-card upload remains available for first-time setup and recovery

### USB Mass Storage / file-manager access

The new **UsbDrive** example exposes `PIZEROBOOT` and `PIZERODATA` through a normal host file
manager. Copy `test.h264`, configuration files, logs, and backups without removing the card.

- CSD v1/v2 capacity detection with an MBR partition-end fallback
- Asynchronous TinyUSB MSC operations; actual SD I/O stays in main context, not in the USB IRQ
- Full-sector and partial-sector read/write support
- Host eject handling and kernel-upload/drive-mode lockout

**USB Drive mode is exclusive raw access. Do not use FatFs or video playback while the host owns
the drive, and always eject/unmount it on the host before uploading or powering off.**

### Easier first boot

`tools/format_sdcard.sh` now:

- Creates a 256 MiB `PIZEROBOOT` FAT32 partition and a `PIZERODATA` FAT32 partition
- Installs and byte-verifies `config.txt` and a responsive first-boot Blink `kernel.img`
- Leaves the card ready for an immediate custom USB upload after the three Raspberry Pi firmware
  files are copied

The bundled image source is `sdcard/first_boot.ino`.

First-boot image SHA-256:

```text
e19b83e6d10dabc947f672171ba34807c16dc9faf6d34cd8823cc0ab382c17a6  pizero-first-boot-0.2.0-alpha.img
```

### Runtime and driver updates

- TinyUSB 1 kHz interrupt service enabled by default, alongside main-context servicing
- USB servicing during blocking video playback and renderer/decoder shutdown
- Full allocated 16 KiB IRQ stack is now used correctly
- Non-consuming multi-byte CDC peek support for protocol detection without stealing sketch input
- USB CDC + HID + MSC composite descriptors
- `Small (-Os)` optimization option added and made the default

### Documentation

New and expanded guides cover:

- Installation and first upload
- SD formatting, boot files, FatFs, and recovery
- Verified USB upload and activation behavior
- USB Drive mode and exclusive-access safety
- Pins and peripherals
- H.264 conversion and playback
- Troubleshooting for builds, uploads, SD, USB, and video

Start with **[Getting started](docs/getting-started.md)**.

## Download and install

### Core archive

Download **`pizero-arduino-core-0.2.0-alpha.zip`** and extract it into:

```text
~/Arduino/hardware/pizero/
```

The archive contains one top-level `bcm2835` directory, producing:

```text
~/Arduino/hardware/pizero/bcm2835/boards.txt
```

Restart Arduino IDE 2.x and select **Tools → Board → Raspberry Pi Zero Boards → Raspberry Pi Zero**.

### Requirements

- Original Raspberry Pi Zero (BCM2835)
- Linux development machine
- Arduino IDE 2.x
- `arm-none-eabi` bare-metal compiler and newlib under `/usr/bin`
- Python 3 and pyserial for USB upload
- microSD card and reader for initial card preparation
- Raspberry Pi `bootcode.bin`, `start.elf`, and `fixup.dat`

Package installation commands and complete setup instructions are in
**[Getting started](docs/getting-started.md)**.

### Release assets

- `pizero-arduino-core-0.2.0-alpha.zip` — complete core, tools, examples, documentation, and
  prebuilt first-boot image
- `pizero-first-boot-0.2.0-alpha.img` — standalone first-boot kernel for manual installation/recovery
- `SHA256SUMS.txt` — checksums for the downloadable archives/images

GitHub also provides automatically generated source ZIP and tar.gz archives.

## Hardware validation and status

This remains an **early-alpha project**, developed and tested primarily on one original Pi Zero by
one person. USB kernel upload and USB drive enumeration/capacity detection have been exercised on
hardware. Other peripherals have varying test coverage; see the feature table in `README.md`.

Before relying on the core:

- Back up important SD-card data.
- Test new sketches with a recovery path available.
- Use the bundled examples before adding external hardware.

## Known limitations

- Only the original BCM2835 Pi Zero is targeted. Pi Zero W and Pi Zero 2 W are not validated.
- Linux is currently required for the documented build/upload workflow.
- SD writes remain lightly tested; there is no ADMA pipeline yet.
- `kernel.img.bak` is a manual recovery aid, not an automatic A/B bootloader or boot-failure fallback.
- There is still a small power-loss window between FAT activation renames.
- USB Drive mode must not share the filesystem with a sketch. Host write support needs careful
  testing across cards and operating systems.
- USB host mode, Wi-Fi/Bluetooth, Windows/macOS toolchains, and many Arduino compatibility APIs
  remain unavailable.
- H.264 playback accepts raw Annex-B streams only: no MP4 demuxing or audio yet.
- Raspberry Pi firmware files are not bundled; download them as described in the documentation.

## Reporting issues

Include your Pi model, core version/commit, host OS, ARM compiler version, minimal sketch,
expected/actual behavior, and relevant USB-serial or build logs. Hardware test reports—successful
or unsuccessful—are especially valuable.

Project: https://github.com/danix762/pizero-arduino-core
