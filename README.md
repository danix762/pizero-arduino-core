# Bare-metal Arduino core for Raspberry Pi Zero (BCM2835)

An experimental **Arduino core for the original Raspberry Pi Zero**. Sketches run directly on
the BCM2835 with **no Linux and no RTOS**: write a normal Arduino sketch, click **Upload**, and
the compiled sketch becomes the `kernel.img` that the Pi boots.

The core includes GPIO, PWM, I2C, SPI, UART, USB serial/keyboard/mouse, FatFs SD-card access,
a framebuffer display API, VideoCore H.264 decoding/rendering, and BCM2835-specific helpers.

**Status: early alpha (`0.1.0`), developed and tested primarily on one board by one person.**
Please back up important data and report what works and what does not.
Releases and release notes are published on the
[GitHub Releases page](https://github.com/danix762/pizero-arduino-core/releases).

## Feature status

| Feature | Current state |
|---|---|
| GPIO, PWM (GPIO 12/13/18/19), GPIO edge interrupts | Tested |
| `millis` / `micros` / `delay`, `malloc` / `new`, global C++ constructors | Tested |
| I2C | Tested with an LCD |
| SPI0 | Loopback tested |
| Hardware UART `Serial1` | Jumper loopback tested; not yet tested with a real adapter |
| SD card with FatFs | Read/write enabled; reads partly tested, writes lightly tested |
| USB device: `Serial`, `Keyboard`, `Mouse` | Tested |
| Background USB service (`USB_BG_ENABLE`) | Experimental and disabled by default |
| `Display` framebuffer drawing and text | Available; some optional display functions are incomplete |
| H.264 `VideoPlayer` | New and experimental; hardware decoding and rendering |
| USB host | Not implemented/configured |
| Pi Zero W / Pi Zero 2 W | Untested; only the original BCM2835 Pi Zero is currently targeted |
| Windows/macOS build and upload tools | Not available yet |

## Quick start

### 1. Requirements

- Linux (the current build configuration, SD formatter, and upload tool are Linux-oriented)
- Arduino IDE 2.x
- The ARM bare-metal toolchain installed system-wide
- An original Raspberry Pi Zero (BCM2835), a microSD card, and a card reader
- A 1 GB or larger card is recommended; the formatter also works with sufficiently large smaller cards

Install the toolchain and SD-formatting utilities:

**Debian / Ubuntu**

```bash
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi dosfstools fdisk curl
```

**Arch / Manjaro**

```bash
sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib arm-none-eabi-binutils dosfstools util-linux curl
```

### 2. Install the core

Clone into the Arduino hardware directory:

```bash
mkdir -p ~/Arduino/hardware/pizero
git clone https://github.com/danix762/pizero-arduino-core.git ~/Arduino/hardware/pizero/bcm2835
```

Alternatively, download a release and extract it so that `boards.txt` is directly inside
`~/Arduino/hardware/pizero/bcm2835/`.

Restart the Arduino IDE, then select **Tools > Board > Raspberry Pi Zero**.

### 3. Format and prepare the SD card

> **Warning:** formatting erases the entire selected disk. Check the device carefully.
> The script refuses partitions and the disk containing the running Linux root filesystem, but
> no safety check can replace verifying that you selected the SD card.

The interactive formatter creates both partitions used by this core:

```bash
cd ~/Arduino/hardware/pizero/bcm2835
sudo ./tools/format_sdcard.sh
```

It lists whole-disk devices and asks which one to erase. You can also pass the device explicitly,
replacing `/dev/sdX` with the **whole card device**, not `/dev/sdX1`:

```bash
sudo ./tools/format_sdcard.sh /dev/sdX
```

To inspect the selected device and planned layout without changing anything:

```bash
./tools/format_sdcard.sh --dry-run /dev/sdX
```

The resulting layout is:

| Partition | Size | Label | Purpose | FatFs path |
|---|---:|---|---|---|
| 1 | 256 MiB | `PIZEROBOOT` | Pi firmware, `config.txt`, and `kernel.img` | `0:` |
| 2 | Remaining space | `PIZERODATA` | Sketch data and video files | `1:` |

Both partitions are FAT32. A manually prepared card can use only partition 1 for basic sketches,
but the `VideoPlayback` example requires partition 2.

Next, download the Raspberry Pi boot firmware:

```bash
mkdir -p pi-firmware
cd pi-firmware
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/bootcode.bin
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/start.elf
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/fixup.dat
```

If a link fails, download the same files from the `boot/` directory of the
[Raspberry Pi firmware repository](https://github.com/raspberrypi/firmware).

Open/mount **`PIZEROBOOT`** and copy these files into its root directory:

| File | Where it comes from |
|---|---|
| `bootcode.bin` | Raspberry Pi firmware repository |
| `start.elf` | Raspberry Pi firmware repository |
| `fixup.dat` | Raspberry Pi firmware repository |
| `config.txt` | This core's `sdcard/config.txt` |
| `kernel.img` | Created by the Arduino **Upload** button; do not download it |

The supplied `config.txt` contains:

```ini
kernel=kernel.img
force_turbo=1
```

`force_turbo=1` keeps the CPU and core clock at full speed. Several drivers read the core clock
when they start, so it should not change while a sketch is running. Keep the boot firmware on
`PIZEROBOOT`, not `PIZERODATA`.

### 4. Upload and run

1. Keep the prepared card mounted and open your sketch in the Arduino IDE.
2. Click **Upload**. The upload tool finds a mounted Pi boot volume and copies `kernel.img` to it.
3. Wait for `Upload complete`, safely eject the card, insert it into the Pi, and power the Pi.

The upload script looks for a FAT volume containing Pi boot files. If both partitions are mounted,
make sure the firmware and `config.txt` are on `PIZEROBOOT` so it selects the correct one.

### 5. Blink the activity LED

The original Pi Zero's green activity LED is on GPIO 47:

```cpp
void setup() {
  pinMode(47, OUTPUT);
}

void loop() {
  digitalWrite(47, HIGH);
  delay(500);
  digitalWrite(47, LOW);
  delay(500);
}
```

## Serial monitor over USB

Connect the Pi Zero's micro-USB port labelled **USB**, not **PWR**, to your PC. It appears as a
USB serial device such as `/dev/ttyACM0`. Select that port in the IDE and open the Serial Monitor.
The selected baud rate is ignored. `Serial` is USB serial; `Serial1` is the hardware UART.

## SD-card access

The core uses FatFs directly; there is currently no Arduino `SD.h` compatibility wrapper.
Include `ff.h` and use the FatFs API:

```cpp
#include "ff.h"

static FATFS fs;

void setup() {
  Serial.begin(115200);
  delay(1500);

  if (f_mount(&fs, "0:", 1) == FR_OK) {
    DIR dir;
    FILINFO info;
    if (f_opendir(&dir, "/") == FR_OK) {
      while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        Serial.println(info.fname);
      }
      f_closedir(&dir);
    }
  }
}

void loop() {}
```

Use `0:` for `PIZEROBOOT` and `1:` for `PIZERODATA`. Read and write APIs are enabled
(`FF_FS_READONLY` is `0`). Reads use multi-block commands where possible; writes are currently
single-block. Data transfers are CPU-polled rather than DMA-driven. FatFs is not configured for
re-entrant access, and SD writes remain lightly tested—**back up any card you care about**.

## H.264 video playback (experimental)

The `VideoPlayer` API uses the VideoCore hardware decoder and renderer. Frames can instead be
returned to a callback as planar I420 for custom processing. No ARM-side RGB conversion or
framebuffer copy is needed when using the hardware renderer.

The bundled example is at:

```text
libraries/BCM2835Extras/examples/VideoPlayback/VideoPlayback.ino
```

It expects a file named `test.h264` in the root of **`PIZERODATA`** (`1:/test.h264`). The input
must be a **raw Annex-B H.264 elementary stream**, not an MP4/MKV container, and there is no audio
playback. For example:

```bash
ffmpeg -i input.mp4 -c:v libx264 -profile:v baseline -pix_fmt yuv420p -an -f h264 test.h264
```

Copy the resulting `test.h264` to `PIZERODATA`, connect an HDMI display, and upload the example.
Playback currently ignores mid-stream format changes. Blocking `play()` also does not service USB
in the background; use the non-blocking `start()` / `update()` API if your sketch must continue
other main-loop work during playback.

## Pins and peripherals

Pin numbers are **Broadcom GPIO numbers**, not physical header pin numbers.

| Feature | Pins and notes |
|---|---|
| Digital I/O | `pinMode`, `digitalWrite`, `digitalRead` on GPIO 0–53; normal header signals are GPIO 2–27 |
| PWM | `analogWrite` on GPIO 12, 13, 18, 19; 12/18 and 13/19 share channels; about 1 kHz, 8-bit |
| GPIO interrupts | `attachInterrupt` on GPIO 0–31; `RISING`, `FALLING`, `CHANGE` |
| `Serial` | USB CDC serial |
| `Serial1` | GPIO 14 = TX (header pin 8), GPIO 15 = RX (header pin 10), 3.3 V logic |
| `Wire` | GPIO 2 = SDA, GPIO 3 = SCL |
| `SPI` | GPIO 10 = MOSI, GPIO 9 = MISO, GPIO 11 = SCLK; drive chip select yourself with any suitable GPIO |
| SD card | FatFs through `ff.h`; native BCM2835 EMMC driver, not SPI SD |
| Display | `Display` provides a 32-bit framebuffer, drawing primitives, and fixed-font text |
| USB | `Keyboard`, `Mouse`, and USB `Serial` |

## BCM2835Extras library

Include the bundled extras library and use the global `BCM` object:

```cpp
#include <BCM2835Extras.h>
```

| Feature | Calls |
|---|---|
| Hardware random numbers (not for cryptography) | `BCM.random32()`, `BCM.randomBytes()`, `BCM.randomRead()` |
| Watchdog and reset | `BCM.watchdogStart(ms)`, `BCM.watchdogFeed()`, `BCM.watchdogStop()`, `BCM.reset()` |
| Firmware and board information | `BCM.firmwareRevision()`, `BCM.boardName()`, `BCM.boardRevision()`, `BCM.serialNumber()` |
| Memory and temperature | `BCM.armMemoryBytes()`, `BCM.gpuMemoryBytes()`, `BCM.temperatureC()` |
| Clock query/control | `BCM.clockHz(id)`, `BCM.setClockHz(id, hz)` |
| General-purpose clock output | `BCM.gpclkStart(pin, hz)`, `BCM.gpclkStop(pin)` on GPIO 4, 5, 6, or 20 |

Examples: **BoardInfo**, **SelfTest** (no wiring), **GpclkLoopback** (one jumper), and
**VideoPlayback**. The extras library is new and lightly tested.

Changing CORE, EMMC, or UART clocks while SPI, I2C, SD, or UART is active can break those drivers.

## Safety and known limitations

- GPIO is **3.3 V only**. Never connect 5 V signals directly, including pull-ups on some 5 V I2C modules.
- SD writes can corrupt a card if interrupted or used incorrectly. Back up important data.
- The SD driver is polled; reads are multi-block, writes are single-block, and there is no DMA pipeline yet.
- The video stack is experimental and currently handles raw H.264 video only—no container demuxing or audio.
- USB host mode is not configured. Optional background USB servicing is experimental and off by default.
- Display rotation is only stored, while inversion and custom-font support are currently stubs.
- Many standard Arduino helper functions and libraries are still missing.
- Only the original Pi Zero has been tried. There are no Wi-Fi or Bluetooth drivers.
- If a program crashes, the core attempts to print a crash report over USB serial and blink the activity LED.

## License

The repository's own code is MIT-licensed; see [LICENSE](LICENSE). Third-party code retains its
original license; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
