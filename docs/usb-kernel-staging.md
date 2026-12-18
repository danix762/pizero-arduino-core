# USB kernel upload (verified, enabled by default)

The core includes a **cooperative USB kernel upload service**, enabled by default. It uses the
existing USB CDC `Serial` connection and does not require a dedicated receiver sketch, a new USB
class, or DMA.

After a successful SD read-back comparison, the uploaded file becomes the active `kernel.img`.
The Pi flushes the success response and **resets automatically into the new kernel after 500 ms**.

## What happens during an upload

1. The host sends the kernel size and CRC-32.
2. The core lazily mounts `PIZEROBOOT` and creates/replaces `0:/kernel.img.new`.
3. Data arrives in 512-byte chunks with sequence numbers, per-chunk CRC-32, acknowledgements, and retries.
4. The core calls `f_sync()`, closes the file, reopens it, and reads it back from the SD card.
5. The size and CRC-32 must match the computer's file.
6. Only after that verification succeeds:
   - The previous `0:/kernel.img` becomes `0:/kernel.img.bak`.
   - The verified `.new` file becomes `0:/kernel.img`.
7. The Pi reports `PIZERO_ACTIVATED`, the host reports success, and the watchdog resets the Pi.

An old `kernel.img.bak` is replaced on each successful upload. If activation fails after the backup
step, the core attempts to restore the previous `kernel.img` and reports an error.

## Files after an upload

| File | Meaning |
|---|---|
| `0:/kernel.img` | Newly verified active kernel, loaded at the next power-on |
| `0:/kernel.img.bak` | Previous active kernel for manual recovery |
| `0:/kernel.img.new` | Temporary upload file; absent after successful activation, possibly partial after a failed transfer |

Verification compares bytes, not behavior. A matching kernel can still crash, lack a responsive
main loop, or otherwise be unable to accept another upload. Keep the SD-card recovery method available.

## First migration from an older core

Newly formatted cards already include a Blink image with the background service, so new users can
skip the following migration and make their first custom upload over USB immediately.

A Pi running a core without the background service cannot receive its first USB upload. Use the
SD-card method once:

1. In the Arduino IDE, select **Tools → Upload Method → SD Card (recovery/first upload)**.
2. Mount `PIZEROBOOT` and click **Upload** as before.
3. Move the card to the Pi and boot the new core.
4. Select **Tools → Upload Method → USB (verified)** for subsequent uploads.

The old opt-in `KernelStaging` receiver reported `PIZERO_VERIFIED` without activation. The new host
accepts that legacy response for the first upgrade, but it still requires manual activation;
current cores report `PIZERO_ACTIVATED` only after renaming the verified file.

## Normal Arduino IDE upload

1. Connect the Pi Zero's **USB** port to the computer with a data cable and power the Pi.
2. Select **Tools → Upload Method → USB (verified)**; this is the default.
3. Select the Pi's CDC serial port, commonly `/dev/ttyACM0`.
4. Click **Upload**.
5. Wait for `Verified SD read-back`, `Activated 0:/kernel.img`, and `USB upload complete`.
6. Wait for the Pi to reset automatically and its USB serial port to reappear.

Close the Serial Monitor if it prevents the upload tool from opening the port. Do not reset the Pi
or remove its card during transfer, verification, or activation.

## Command-line upload

The same host tool used by the Arduino IDE can be run directly:

```bash
python3 tools/usb_stage.py --port /dev/ttyACM0 /path/to/kernel.img
```

It requires Python 3 and pyserial:

**Debian / Ubuntu**

```bash
sudo apt install python3-serial
```

**Arch / Manjaro**

```bash
sudo pacman -S python-pyserial
```

You can instead install `pyserial` in your preferred Python virtual environment. Use `--verbose`
for device messages, or adjust reliability options for a difficult connection:

```bash
python3 tools/usb_stage.py --port /dev/ttyACM0 --timeout 15 --retries 6 /path/to/kernel.img
```

The tool accepts files from 1 byte through 1 MiB, matching the board's current upload-size setting.

## Successful output

The exact values depend on your kernel:

```text
Staging 123456 bytes to 0:/kernel.img.new (CRC-32 0123abcd)
Sent 123456/123456 bytes (100.0%)
Verified SD read-back: 123456 bytes, CRC-32 0123abcd
Activated 0:/kernel.img; previous kernel saved as 0:/kernel.img.bak
USB upload complete. The Pi is resetting into the new kernel.
```

For an additional byte-for-byte check, mount `PIZEROBOOT` on the computer after the upload and run:

```bash
cmp -- /path/to/kernel.img /media/$USER/PIZEROBOOT/kernel.img \
  && echo "Active kernel is identical"
```

Use the actual mount point if it differs, such as one under `/run/media/$USER/`.

## Background-service behavior

This is cooperative main-loop servicing, not a separate thread or RTOS task:

- It runs between calls to `loop()`, inside `delay()`, and inside blocking `VideoPlayer::play()`.
- A 1 kHz interrupt services TinyUSB transport by default, but FatFs, SD writes, and activation
  always remain in main context—never in the interrupt handler.
- It does not mount or initialize the SD card until a valid upload command arrives.
- Ordinary serial bytes remain available to the sketch.
- Only commands beginning with the reserved `PIZERO_` prefix and upload frames are intercepted.
- While a transfer is active, the service owns USB `Serial` input and FatFs volume `0:`.

Consequently:

- `setup()` must return, and `loop()` must return or call `delay()` regularly.
- Long busy loops outside the explicitly serviced core paths can still prevent upload handling.
- Avoid printing protocol-looking output or mounting `PIZEROBOOT` yourself during an upload.
- A crashed sketch cannot accept USB uploads; use SD recovery.

To disable protocol handling, compile the core with:

```text
-DUSB_KERNEL_STAGING_ENABLE=0
```

To allow uploads but require a manual reboot after activation, use:

```text
-DUSB_KERNEL_UPLOAD_AUTO_RESET=0
```

## Recovery and failure handling

### Transfer or verification fails

No activation occurs. The current `kernel.img` remains active, and a partial `kernel.img.new` may
remain. Retry the upload or use the SD method.

### Activation fails

The core attempts to rename `kernel.img.bak` back to `kernel.img`. If the host says activation may
have begun, inspect both files on `PIZEROBOOT` before rebooting.

### Power fails during activation

There is a small unavoidable window between FAT rename operations. The old kernel may be present
only as `kernel.img.bak`, or the new file may still be `kernel.img.new`. Mount the card on a
computer and inspect it before retrying. There is no automatic boot fallback yet.

### New kernel does not boot or cannot accept uploads

Mount `PIZEROBOOT` on a computer. Preserve any files you need, then use `kernel.img.bak` or a known
good build to restore `kernel.img` manually. `tools/upload.sh` also remains available for writing a
known good kernel through the **SD Card (recovery/first upload)** upload method.

## Troubleshooting

- **No ready response:** verify the selected port, close other serial programs, and make sure the
  sketch is responsive. Power-cycle and retry; use SD recovery if the current kernel is broken.
- **pyserial missing:** install the package listed above in the same Python environment used by
  the IDE upload command.
- **Mount/open error:** check partition 1 and the SD card. The upload service needs FatFs volume `0:`.
- **`usb_drive_active` error:** eject/unmount the raw drive in the host file manager first. The
  lockout prevents USB Mass Storage and FatFs from writing the card concurrently.
- **Retries/timeouts:** try a known data cable and `--timeout 15 --retries 6`.
- **Read-back mismatch:** do not reboot into a new image or rename files manually. Retry with a
  known-good card and record both CRC values.
- **USB does not reappear after activation:** wait for the reset, then check whether the new kernel
  crashed during startup. Restore `kernel.img.bak` through the SD method if necessary.
