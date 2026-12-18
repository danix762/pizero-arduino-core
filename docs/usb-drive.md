# USB Drive mode (experimental)

USB Drive mode exposes the Pi Zero's SD card as a **USB Mass Storage device**. Your computer can
mount it and browse it in a normal file manager—no SD-card reader and no manual block-device mount
commands are needed on the Pi.

The host sees the physical card, including its MBR and both partitions:

| Host-visible partition | Normal contents |
|---|---|
| `PIZEROBOOT` | Pi firmware, `config.txt`, `kernel.img`, and `kernel.img.bak` |
| `PIZERODATA` | `test.h264` and other sketch data |

## Important safety rule

USB Drive mode provides **exclusive raw-sector access**. The host and the sketch must never use the
card's filesystem at the same time.

While USB Drive mode is active:

- Do not call FatFs or access `0:` / `1:` from the sketch
- Do not run `VideoPlayer` or other SD-reading code
- Do not start a USB kernel upload; the core rejects it with `usb_drive_active`
- Do not repartition or format the card unless that is explicitly what you intend to do
- Do not remove power before unmounting/ejecting from the host

Concurrent host and sketch access can corrupt FAT directory entries, files, or the entire card.
The asynchronous implementation performs SD I/O in main context, but it cannot make two independent
filesystem users safe.

## 1. Start USB Drive mode

Open **File → Examples → BCM2835Extras → UsbDrive** and upload it. The Pi resets into the example
after a successful USB upload, just like any other sketch.

The example performs no FatFs operations. It initializes the native SD driver, reads the card's
CSD capacity, and marks the USB drive ready. A normal `Serial` connection remains available for
status messages.

Expected serial output includes:

```text
Pi Zero USB Drive mode
SD card is ready for the host file manager.
Do not access SD from the sketch. Eject on the host before uploading.
```

If startup fails, it prints an error and the host drive remains unavailable/not ready.

## 2. Open the card in your file manager

Connect the Pi's **USB** port to the computer. The USB device identifies as `PiZero CDC+MSC` and
includes a `PiZero SD` mass-storage interface.

After a short enumeration delay, `PIZEROBOOT` and `PIZERODATA` should appear as removable drives.
Standard USB Mass Storage drivers are normally included with Linux, Windows, and macOS; platform
support beyond the project's Linux development host still needs testing.

You can now:

- Copy `test.h264` to the root of `PIZERODATA`
- Back up `kernel.img` or `kernel.img.bak`
- Read logs and configuration files
- Copy other data files for sketches

Avoid editing `kernel.img` directly unless you intentionally want to replace the currently booted
image. The recommended way to update it is still the verified USB uploader.

## 3. Eject before leaving drive mode

In the host file manager, **Eject/unmount both partitions** and wait for the operation to complete.
This flushes host-cached writes and sends the USB eject/start-stop sequence.

After the host ejects the media, the core marks it unavailable and USB kernel uploads can run again.
Do not simply close the file-manager window and assume writes are flushed.

To use the drive again after ejecting, reload it from the host if supported or reboot the
`UsbDrive` example. To return to video or other SD-using sketches, eject first and then upload the
new sketch normally.

## Implementation details

- TinyUSB presents one MSC logical unit with 512-byte sectors.
- CSD v1/v2 parsing supplies the card capacity. If that fails, the last MBR partition end is used
  as a fallback (the formatter's data partition extends to the end of the card). A card with no
  usable CSD or MBR capacity cannot enter drive mode, but can still use normal FatFs access.
- MSC callbacks only queue requests. SD reads, writes, and partial-sector read/modify/write
  operations run through `usb_drive_service()` in the main loop, never in the 1 kHz USB interrupt.
- `usb_drive_begin()` refuses to start while a kernel upload/reset is active.
- `UsbKernelStaging` refuses to mount `PIZEROBOOT` while raw drive mode is active.

These checks prevent the built-in features from fighting over the card, but they cannot police
arbitrary sketch code. Keep the dedicated example running while the host owns the filesystem.

## Troubleshooting

### No drive appears, or `fdisk` says `No medium found`

`usb-PiZero_Arduino_SD_Card...` in `/dev/disk/by-id` confirms USB enumeration, but **No medium
found** means the Pi's TEST UNIT READY response is still false. Open USB serial and check the
`[SD]` diagnostics plus `SD sector count`:

- `USB drive sd_init` should be `0` (`SD_OK`).
- `SD sector count` and `USB drive ready` should be nonzero.
- If CSD probing fails but the MBR is valid, `sectors from MBR` should provide the fallback
  capacity. If both methods fail, include the four `CSD0`–`CSD3` values and the MBR diagnostic in
  an issue report.
- `USB drive blocked by upload` means a kernel upload/reset is still active.

- Confirm the `UsbDrive` example is running and printed its ready message.
- Use a data-capable USB cable and wait a few seconds for enumeration.
- Check the host's USB/system log for `PiZero` or a new SCSI/removable disk.
- Reboot the example after a failed initialization or previous eject.

### Drive is not ready, empty, or read-only

The card may have failed initialization, its CSD capacity may be unsupported, or the host may have
already ejected it. Reboot the example. If only the boot volume appears, check whether the card
actually has the second partition created by the formatter.

### USB upload reports `usb_drive_active`

Eject/unmount the drive on the host and wait for that operation to finish before uploading. The
lockout is intentional and prevents raw host access from racing the upload's FatFs writes.

### Files look corrupted after use

Stop using the card, do not continue writing to it, and check it on a known-good computer. The most
likely causes are removing power before ejecting, allowing the sketch and host to access FatFs
concurrently, or modifying the boot image/filesystem manually. Restore from a backup where possible.
