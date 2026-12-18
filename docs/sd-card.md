# SD cards, boot files, and FatFs

The SD card has two different jobs: it boots the Pi and can also hold files used by the sketch.
Understanding the partition layout prevents most setup problems.

## Recommended layout

`tools/format_sdcard.sh` creates an MBR partition table with two FAT32 partitions:

| Partition | Size | Filesystem label | FatFs path | Contents |
|---|---:|---|---|---|
| 1 | 256 MiB | `PIZEROBOOT` | `0:` | `bootcode.bin`, `start.elf`, `fixup.dat`, `config.txt`, `kernel.img` |
| 2 | Remaining space | `PIZERODATA` | `1:` | Sketch data, configuration, logs, and `test.h264` |

The first partition is required. The second is optional for simple sketches but required by the
`VideoPlayback` example and by sketches that open paths beginning with `1:`.

The Pi's boot ROM only needs the first partition. FatFs's `VolToPart` mapping in
`cores/arduino/diskio.c` defines the `0:` and `1:` paths used by sketches.

## Use the interactive formatter

> **Destructive operation:** the formatter replaces the entire partition table on the selected
> disk. Verify that you chose the SD card, not a computer, USB backup, or other storage disk.

Install the required utilities first; see [Getting started](getting-started.md). Then run:

```bash
cd ~/Arduino/hardware/pizero/bcm2835
sudo ./tools/format_sdcard.sh
```

You can provide a whole-disk device explicitly:

```bash
sudo ./tools/format_sdcard.sh /dev/sdX
```

Replace `/dev/sdX` with the actual device shown by the script or `lsblk`. Do **not** include a
partition number. For an MMC-style device, the whole disk might be `/dev/mmcblk0`; its partitions
would be `/dev/mmcblk0p1` and `/dev/mmcblk0p2`.

To validate a device and see the plan without writing anything:

```bash
./tools/format_sdcard.sh --dry-run /dev/sdX
```

The real formatter:

1. Rejects partitions and the disk backing the running Linux root filesystem
2. Shows the selected device and planned partitions
3. Requires you to type `ERASE /dev/...` exactly
4. Unmounts mounted filesystems belonging to the selected card
5. Writes the two-partition MBR layout
6. Formats and labels both partitions FAT32
7. Mounts `PIZEROBOOT`, installs `config.txt` and the first-boot Blink `kernel.img`, and verifies
   both copies byte-for-byte with `cmp`

The safety checks reduce mistakes but cannot guarantee that the selected disk is the intended one.

## Add the Raspberry Pi boot files

Download these files from the `boot/` directory of the
[Raspberry Pi firmware repository](https://github.com/raspberrypi/firmware):

```bash
mkdir -p pi-firmware
cd pi-firmware
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/bootcode.bin
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/start.elf
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/fixup.dat
```

Copy the downloads to the root of **`PIZEROBOOT`**. The formatter already installed `config.txt`
and a first-boot Blink `kernel.img`. The initial root directory should contain:

```text
bootcode.bin
start.elf
fixup.dat
config.txt
kernel.img
```

The supplied configuration is:

```ini
kernel=kernel.img
force_turbo=1
```

`kernel=kernel.img` tells the firmware which executable to load. `force_turbo=1` keeps clocks
stable for drivers that measure the core clock during initialization.

The bundled `kernel.img` comes from [`sdcard/first_boot.ino`](../sdcard/first_boot.ino). It blinks
and keeps USB upload available, so the first custom upload can use USB immediately. Later uploads
replace it with your compiled sketch and preserve the previous file as `kernel.img.bak`.

## Manually prepared cards

You can use another partitioning tool if you prefer:

- Use an MBR/DOS partition table.
- Make partition 1 FAT32 and place the three firmware files plus `config.txt` in its root.
- Add the bundled `sdcard/kernel.img` or upload another kernel before the first boot.
- Make partition 2 FAT32 if you need FatFs volume `1:`.
- The core's low-level disk interface expects 512-byte sectors.
- Basic examples can work with only partition 1; `1:/...` and the video example cannot.

The boot ROM's requirements are separate from FatFs's optional exFAT support. Use FAT32 for the
boot partition as described here.

## SD-card upload workflow (first upload and recovery)

USB is the default upload method after a compatible core is running; see
[USB kernel upload](usb-kernel-staging.md). Newly formatted cards already include a compatible
first-boot image. Use this SD workflow when replacing that image manually or when the current
kernel cannot service USB:

1. Insert the card into your computer.
2. Mount/open `PIZEROBOOT`.
3. Select **Tools → Upload Method → SD Card (recovery/first upload)**.
4. Click **Upload** in the Arduino IDE.
5. The upload script searches mounted FAT filesystems for Pi boot files and copies `kernel.img`.
6. Wait for `Upload complete` and `sync` to finish.
7. Safely eject the card before physically removing it.

Unlike verified USB upload, this direct copy does not create `kernel.img.bak`. Preserve your own
known-good kernel before using it if recovery matters.

If several Pi boot cards are mounted, the uploader can choose the first matching one. Remove or
unmount cards you are not using. Do not store `config.txt` on `PIZERODATA`; that can make a data
partition look like a boot volume to the simple uploader.

## Browse the card without a card reader

The [USB Drive mode guide](usb-drive.md) explains how the `UsbDrive` example exposes both
partitions to a normal host file manager over USB Mass Storage. This is convenient for copying
`test.h264` and other files without removing the card, but it is exclusive raw access: never use
FatFs or video playback at the same time, and always eject on the host before USB upload.

## FatFs paths and mounting

The core uses [FatFs](http://elm-chan.org/fsw/ff/00index_e.html) directly. There is no Arduino
`SD.h` wrapper yet.

- `0:/file.txt` is a file on partition 1 (`PIZEROBOOT`)
- `1:/file.txt` is a file on partition 2 (`PIZERODATA`)
- A path such as `1:/test.h264` means `test.h264` in the second partition's root directory

Each volume you use needs a `FATFS` object and a successful `f_mount()`:

```cpp
#include "ff.h"

static FATFS dataFs;

void setup() {
  Serial.begin(115200);
  delay(1500);

  FRESULT result = f_mount(&dataFs, "1:", 1);
  if (result != FR_OK) {
    Serial.print("f_mount failed: ");
    Serial.println((int)result);
    return;
  }

  Serial.println("PIZERODATA mounted");
}

void loop() {}
```

The final `1` in `f_mount()` requests immediate initialization. Keep the `FATFS` object alive for
as long as the volume is mounted; a static or global object is appropriate. The default USB upload
service does not mount volume `0:` until an upload starts, but it owns that volume during the
transfer—do not upload while your sketch is actively using its own mount of `PIZEROBOOT`.

## Write and read a small file

This example writes a text file to `PIZERODATA`, closes it, and reads it back. **Use a test card:
SD writes are only lightly tested.**

```cpp
#include "ff.h"

static FATFS dataFs;
static FIL file;

void setup() {
  Serial.begin(115200);
  delay(1500);

  FRESULT result = f_mount(&dataFs, "1:", 1);
  if (result != FR_OK) {
    Serial.print("mount error: ");
    Serial.println((int)result);
    return;
  }

  const char message[] = "Hello from FatFs on the Pi Zero\n";
  UINT count = 0;

  result = f_open(&file, "1:/hello.txt", FA_WRITE | FA_CREATE_ALWAYS);
  if (result == FR_OK) {
    result = f_write(&file, message, sizeof(message) - 1, &count);
    f_close(&file);
  }

  if (result != FR_OK || count != sizeof(message) - 1) {
    Serial.print("write error: ");
    Serial.println((int)result);
    return;
  }

  result = f_open(&file, "1:/hello.txt", FA_READ);
  if (result == FR_OK) {
    char buffer[64] = {0};
    result = f_read(&file, buffer, sizeof(buffer) - 1, &count);
    f_close(&file);
    if (result == FR_OK) Serial.print(buffer);
  }

  if (result != FR_OK) {
    Serial.print("read error: ");
    Serial.println((int)result);
  }
}

void loop() {}
```

`FA_CREATE_ALWAYS` replaces an existing file with the same name. Use a different path if you do
not want that behavior. Always check `FRESULT`, and close files before resetting or removing power.

## Current driver limits and cautions

- Read/write FatFs APIs are enabled (`FF_FS_READONLY` is `0`).
- Reads can use multi-block CMD18 operations; writes currently use single-block CMD24 operations.
- Data transfer is CPU-polled, not DMA-driven.
- FatFs is configured as non-reentrant. Do not access it concurrently from interrupt callbacks.
- Long filenames and exFAT support are enabled in FatFs, but the documented/tested card layout is FAT32.
- The disk glue truncates sector addresses to 32 bits, limiting low-level addressing to 2³²
  512-byte sectors despite FatFs's 64-bit LBA configuration.
- There is no RTC-backed file timestamp service.
- Writes can be interrupted by reset/power loss and are only lightly tested. Back up important data.

For mount, open, playback, and upload failures, see [Troubleshooting](troubleshooting.md).
