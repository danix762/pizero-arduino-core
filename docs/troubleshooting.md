# Troubleshooting

Work through the section closest to the failure. For a first installation, the fastest baseline is
the Blink sketch from [Getting started](getting-started.md), followed by the **BoardInfo** example.

## Raspberry Pi Zero does not appear in the Arduino IDE

Check the installation path:

```text
~/Arduino/hardware/pizero/bcm2835/boards.txt
```

Also check that `platform.txt`, `cores/`, `variants/`, and `tools/` are directly inside `bcm2835`.
A common release-ZIP mistake is an extra nesting level such as:

```text
~/Arduino/hardware/pizero/bcm2835/bcm2835/boards.txt  # Wrong
```

Restart the IDE after correcting the layout. Then select **Tools → Board → Raspberry Pi Zero
Boards → Raspberry Pi Zero**.

## The compiler is missing or build commands fail

The current platform configuration invokes tools under `/usr/bin`. Check:

```bash
/usr/bin/arm-none-eabi-gcc --version
/usr/bin/arm-none-eabi-g++ --version
```

If they are missing, reinstall the packages listed in [Getting started](getting-started.md). A
toolchain installed only somewhere in your interactive shell's `PATH` is not enough unless you also
adjust `compiler.path` in `platform.txt` for that installation.

Enable verbose compilation/upload output in the Arduino IDE preferences when reporting an error.
Copy the first real compiler/linker error, not only the final “compilation failed” line.

## The SD formatter will not run

- **`required command not found`:** install the packages from Getting started.
- **`formatting requires root`:** use `sudo`, or use `--dry-run` for a read-only preview.
- **`not a block device`:** check the path with `lsblk`.
- **`first-boot kernel is missing`:** restore `sdcard/kernel.img` (and its source
  `sdcard/first_boot.ino`) from the core package before formatting.
- **Mount/copy/compare error after formatting:** the partitions were created, but the first-boot
  files may not be installed. Reinsert the card, mount `PIZEROBOOT`, and copy `sdcard/kernel.img`
  and `sdcard/config.txt` manually before checking them with `cmp`.
- **`not a whole disk`:** you supplied a partition such as `/dev/sdb1`; use `/dev/sdb`.
- **Root-filesystem refusal:** do not override it. That disk is running your Linux system.
- **Unsure which device is the card:** stop before confirmation, remove/reinsert the card, and
  compare `lsblk -p -o NAME,SIZE,MODEL,TRAN,MOUNTPOINTS` output carefully.

Use the preview before the real command:

```bash
./tools/format_sdcard.sh --dry-run /dev/sdX
```

Once the real partition-table write has begun, treat the old contents as lost. Do not experiment
with a disk whose data you need.

## USB upload does not start or complete

- Select **Tools → Upload Method → USB (verified)** and the Pi's actual CDC serial port.
- Close other programs holding that port and install pyserial for the Python running the tool.
- Use a responsive sketch: upload handling runs between `loop()` calls and inside `delay()`.
- If the current kernel is crashed or cannot service USB, select **SD Card (recovery/first upload)**.
- A verified upload activates `kernel.img` and resets automatically; wait for USB to re-enumerate.
- If activation may have begun, inspect `kernel.img` and `kernel.img.bak` before rebooting.

See [USB kernel upload](usb-kernel-staging.md) for success output, backup behavior, direct CLI
usage, and recovery from a failed activation.

## The SD upload tool cannot find the SD card

The uploader searches mounted FAT filesystems for at least one of `bootcode.bin`, `start.elf`, or
`config.txt`.

Check that:

1. The card is inserted and `PIZEROBOOT` is mounted/opened.
2. The boot files are in the root of `PIZEROBOOT`, not only on `PIZERODATA`.
3. The filesystem is FAT/FAT32 and visible in:

   ```bash
   findmnt -t vfat
   ```

4. No other mounted Pi card is being selected first.
5. You waited for **Upload complete** and safely ejected after the copy.

For a manual diagnosis, locate the mount with `findmnt`, list its files, and compare them with the
[required boot layout](sd-card.md#add-the-raspberry-pi-boot-files). Verbose Arduino upload output
shows the exact upload command and generated `kernel.img` path.

## The Pi does not boot the sketch

Start with the simplest checks:

- Confirm this is an **original BCM2835 Pi Zero**, not a Pi Zero 2 W or another Pi model.
- Verify `bootcode.bin`, `start.elf`, `fixup.dat`, `config.txt`, and `kernel.img` on partition 1.
- Confirm `config.txt` contains `kernel=kernel.img` and `force_turbo=1`.
- Use **SD Card (recovery/first upload)** to restore the known-simple Blink sketch rather than
  testing a large sketch first. If USB activation just ran, `kernel.img.bak` may contain the
  previous working kernel.
- Try a reliable power supply and a known-good card/reader.
- After an SD-card upload, ensure the card was safely ejected.

If the Pi itself is suspect, test it separately with a known-good Raspberry Pi OS card. Keep that
card separate from your bare-metal test card so you do not erase your only working installation.

A crash handler attempts to print a register/fault report over USB serial and blink the activity
LED. No output does not prove the card or boot files are good: an early boot failure can happen
before USB or fault reporting is available.

## USB serial does not appear or prints nothing

1. Use the micro-USB port labelled **USB**, not **PWR**.
2. Try a known data-capable cable; some cables provide power only.
3. Start with **BoardInfo**, which calls `Serial.begin()` and waits two seconds before printing.
4. Look for a Linux device such as `/dev/ttyACM0` after powering the Pi.
5. Select that port in the IDE and reopen the Serial Monitor after each reboot.
6. If Linux reports a permission error, check your distribution's serial-device group, commonly
   `dialout` or `uucp`. Log out/in after changing group membership.

The USB baud setting is ignored. You do not need a GPIO USB-serial adapter for `Serial`.

Normal USB processing runs between `loop()` calls, during `delay()`, inside blocking
`VideoPlayer::play()`, and in the default 1 kHz TinyUSB interrupt. Other long busy loops can still
starve main-context upload handling. Test a minimal sketch with a responsive `loop()` if stalls
continue.

## SD mounting or file access fails

- For `0:`, check partition 1 (`PIZEROBOOT`).
- For `1:`, check that partition 2 (`PIZERODATA`) actually exists and is FAT32.
- Print the numeric `FRESULT` returned by `f_mount`, `f_open`, `f_read`, or `f_write`.
- Keep each `FATFS` object static/global and mounted while in use.
- Use paths such as `1:/test.h264`; a leading `1:` selects the second partition.
- Do not call FatFs concurrently from interrupt context.
- Do not expect `#include <SD.h>` to work; this core exposes `ff.h` directly.

See [SD cards and FatFs](sd-card.md) for working mount/read/write examples. Back up the card before
testing writes.

## USB Drive does not appear or mount

- Boot **File → Examples → BCM2835Extras → UsbDrive** and confirm its ready message over serial.
- Wait for `PiZero CDC+MSC` / `PiZero SD` enumeration and check the host USB/system log.
- Do not use FatFs, video playback, or kernel upload while raw drive mode is active.
- Eject both partitions on the host before uploading or powering off; closing the file manager is
  not necessarily an eject.
- If the drive was ejected or initialization failed, reboot the example before retrying.

See [USB Drive mode](usb-drive.md) for the exclusive-access rules and file-manager workflow.

## Video does not play

Check in this order:

1. The second partition is mounted by the sketch as `1:`.
2. The file is named `test.h264` in that partition's root.
3. It is a **raw Annex-B H.264 stream**, not a renamed MP4/MKV file.
4. Reconvert it using the baseline/yuv420p command in [H.264 video](video.md).
5. Set a known frame rate with `player.setFrameRate(25, 1)` if pacing looks wrong.
6. Inspect `player.errorName()` and `player.stats()` after playback stops.
7. Record board/firmware/memory details from **BoardInfo** if VideoCore initialization fails.

There is no audio support. Mid-stream format changes are unsupported, and the current player has
timeout/source-stall limitations documented in the video guide.

## GPIO, I2C, SPI, or UART hardware does not respond

- Confirm you are using **BCM GPIO numbers**, not physical pin numbers.
- Confirm every connected signal is 3.3 V-safe and grounds are common where required.
- Do not use the same pins for two peripherals at once.
- Check I2C pull-up voltage and the device's 7-bit address.
- Drive SPI chip select yourself and verify mode, bit order, and clock against the device datasheet.
- Cross UART TX/RX and use 3.3 V logic, never RS-232 voltage levels.
- Remember that SPI and hardware UART have only had limited loopback testing.

See [Pins and peripherals](peripherals.md) for the pin map and examples.

## How to report an issue

Open a [GitHub issue](https://github.com/danix762/pizero-arduino-core/issues) and include:

```text
Pi model:
Core version or commit (git rev-parse --short HEAD):
Computer OS:
ARM compiler version (arm-none-eabi-gcc --version):
Sketch or minimal reproduction:
SD-card layout, if relevant:
Expected behavior:
Actual behavior:
First build error or complete USB-serial/fault output:
What you already tried:
```

A short clip or screenshot can help for display/video problems, but include the text logs too.
Remove personal files and serial numbers you do not want to publish before uploading logs.
