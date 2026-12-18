# Bare-metal Arduino core for Raspberry Pi Zero (BCM2835)

**Run Arduino sketches directly on an original Raspberry Pi Zero—without Linux or an RTOS.**
This experimental Arduino board core compiles a normal sketch into `kernel.img`, which the Pi's
boot firmware loads on the BCM2835. It includes GPIO, PWM, I2C, SPI, UART, USB
serial/keyboard/mouse, FatFs SD-card access, framebuffer graphics, VideoCore H.264
decoding/rendering, and BCM2835-specific helpers.

This is **bare metal**, not a library for Raspberry Pi OS: there is no Linux desktop, shell, SSH,
or scheduler underneath your sketch. Once a compatible core is running, the default USB upload
service verifies and activates new kernels while preserving a backup. SD-card upload remains
available for first-time setup and recovery.

> **Project status: early alpha (`0.2.0-alpha`).** Development and testing have primarily been on
> one original Pi Zero by one person. Start with the examples, expect missing Arduino APIs, and back
> up important SD-card data. Pi Zero W and Pi Zero 2 W are not validated.
>
> **Current release:** [`v0.2.0-alpha`](https://github.com/danix762/pizero-arduino-core/releases/tag/v0.2.0-alpha)
> ([release notes](RELEASE_NOTES.md)).

## Documentation

**New here? Follow [Getting started](docs/getting-started.md).** It walks through packages,
installation, card formatting, boot firmware, the first upload, Blink, and USB serial.

| Guide | What it covers |
|---|---|
| [Documentation overview](docs/README.md) | How booting works, terminology, examples, and suggested learning path |
| [Getting started](docs/getting-started.md) | Complete first-time installation and first sketch |
| [SD cards and FatFs](docs/sd-card.md) | Safe formatter, two partitions, firmware, upload workflow, file read/write |
| [USB kernel upload](docs/usb-kernel-staging.md) | Default background USB upload, SD read-back verification, backup, and activation |
| [USB Drive mode](docs/usb-drive.md) | Browse and copy SD files from the host file manager over USB Mass Storage |
| [Pins and peripherals](docs/peripherals.md) | Pin map, 3.3 V safety, GPIO, PWM, UART, I2C, SPI, USB, Display, extras |
| [H.264 video](docs/video.md) | `ffmpeg` conversion, `VideoPlayback`, `VideoPlayer`, callbacks, limitations |
| [Troubleshooting](docs/troubleshooting.md) | IDE, compiler, formatter, upload, boot, USB, SD, video, and wiring failures |

Releases and release notes are on the
[GitHub Releases page](https://github.com/danix762/pizero-arduino-core/releases).

## What works and what is still experimental

| Feature | Current state |
|---|---|
| GPIO, PWM (GPIO 12/13/18/19), GPIO edge interrupts | Tested |
| `millis` / `micros` / `delay`, `malloc` / `new`, global C++ constructors | Tested |
| I2C | Tested with an LCD |
| SPI0 | Loopback tested |
| Hardware UART `Serial1` | Jumper loopback tested; no real adapter test yet |
| SD card with FatFs | Read/write enabled; reads partly tested, writes lightly tested |
| USB device: `Serial`, `Keyboard`, `Mouse` | Tested |
| USB kernel upload | Tested on Pi Zero; enabled by default; read-back CRC verification, backup, activation, automatic reset |
| USB Drive mode (`UsbDrive`) | Experimental host file-manager access to both SD partitions; exclusive raw access |
| Background USB service (`USB_BG_ENABLE`) | 1 kHz interrupt-driven TinyUSB service enabled by default; main service also on |
| `Display` framebuffer drawing and text | Available; rotation/inversion/custom fonts are incomplete |
| H.264 `VideoPlayer` | New and experimental; hardware decoding and rendering |
| USB host | Not implemented/configured |
| Windows/macOS build and upload tools | Not available yet |
| Wi-Fi/Bluetooth and Pi Zero 2 W support | Not provided |

“Tested” means tested on the limited hardware described above, not guaranteed compatibility with
every device, card, or Arduino library.

## Quick start

### 1. Install the prerequisites

You need Linux, Arduino IDE 2.x, an ARM bare-metal toolchain, an original Pi Zero, and a microSD
card/reader.

**Debian / Ubuntu**

```bash
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi dosfstools fdisk curl git python3-serial
```

**Arch / Manjaro**

```bash
sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib arm-none-eabi-binutils dosfstools util-linux curl git python-pyserial
```

### 2. Install the core

```bash
mkdir -p ~/Arduino/hardware/pizero
git clone https://github.com/danix762/pizero-arduino-core.git ~/Arduino/hardware/pizero/bcm2835
```

Or extract a release so that `boards.txt` is directly inside
`~/Arduino/hardware/pizero/bcm2835/`. Restart the IDE and select **Tools → Board → Raspberry Pi
Zero Boards → Raspberry Pi Zero**.

### 3. Prepare the card

> **The formatter erases the entire selected disk.** Verify the device carefully.

```bash
cd ~/Arduino/hardware/pizero/bcm2835
sudo ./tools/format_sdcard.sh
```

This creates a 256 MiB `PIZEROBOOT` partition and a `PIZERODATA` partition using the remaining
space. It also installs and byte-verifies `config.txt` and a first-boot Blink `kernel.img` with the
USB upload service enabled. To preview without changing the card:

```bash
./tools/format_sdcard.sh --dry-run /dev/sdX
```

Copy `bootcode.bin`, `start.elf`, and `fixup.dat` from the Raspberry Pi firmware repository onto
`PIZEROBOOT`. The formatter has already installed `config.txt` and a ready-to-boot Blink kernel.
The [Getting started guide](docs/getting-started.md#2-prepare-the-sd-card) shows the exact download
commands and final file layout.

### 4. Upload Blink

Use this sketch; no external wiring is needed:

```cpp
void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  delay(500);
  digitalWrite(LED_BUILTIN, LOW);
  delay(500);
  Serial.println("Hello from bare-metal Pi Zero!");
}
```

Boot the card in the Pi; the bundled Blink image should flash the activity LED and make USB upload
available. Select **Tools → Upload Method → USB (verified)**, choose the Pi's serial port, and click
**Upload**. The core verifies the new file, saves the old one as `kernel.img.bak`, activates
`kernel.img`, and resets automatically. See the
[full upload walkthrough](docs/getting-started.md#5-upload-to-the-card) and
[USB upload guide](docs/usb-kernel-staging.md). **SD Card (recovery/first upload)** remains available
if you need to replace the bundled image manually or recover a broken sketch.

## Try the bundled examples

Look under **File → Examples → BCM2835Extras**:

- **BoardInfo** — board, firmware, memory, clock, temperature, and RNG information over USB serial
- **SelfTest** — no-wiring checks for RNG, mailbox information, clocks, and watchdog behavior
- **GpclkLoopback** — general-purpose clock test using one jumper as described in the sketch
- **VideoPlayback** — experimental hardware playback of `1:/test.h264` on an HDMI display
- **KernelStaging** — check the default background USB upload service and serial-input passthrough
- **UsbDrive** — expose both SD partitions to the host file manager with exclusive raw access

## Repository map

| Path | Purpose |
|---|---|
| `cores/arduino/` | Bare-metal runtime, Arduino APIs, drivers, FatFs, TinyUSB, display, and video stack |
| `variants/pizero/` | Pi Zero pin definitions and linker script |
| `libraries/BCM2835Extras/` | Board-specific helpers and example sketches |
| `tools/format_sdcard.sh` | Guarded two-partition formatter; installs and verifies `config.txt` plus first-boot Blink |
| `tools/upload.sh` | Linux mounted-SD-card uploader |
| `tools/usb_stage.py` | Default USB upload host with retries, read-back CRC verification, backup, and activation |
| `sdcard/config.txt` | Required Pi firmware boot configuration |
| `sdcard/kernel.img`, `sdcard/first_boot.ino` | Prebuilt responsive Blink image and its source, installed by the formatter |
| `docs/` | User guides and troubleshooting |
| `boards.txt`, `platform.txt` | Arduino IDE board and build definitions |

## Important limits

- GPIO is **3.3 V only**; never connect 5 V signals or 5 V I2C pull-ups directly.
- SD writes are lightly tested. Reads can be multi-block; writes are single-block and all SD data
  movement is currently CPU-polled.
- Video accepts raw Annex-B H.264 only: no MP4/MKV demuxing, audio, or mid-stream format changes.
- Blocking `VideoPlayer::play()` services normal USB and uploads internally. Other long busy loops
  can still prevent upload handling; the USB interrupt never performs FatFs/SD/activation work.
- USB upload preserves `kernel.img.bak`, but there is no automatic boot fallback and a small
  FAT-rename power-loss window. Keep SD recovery available.
- There is no `SD.h` wrapper, ADC/`analogRead`, or general Arduino-library compatibility guarantee.
- Only the original BCM2835 Pi Zero is targeted. USB host and other Pi Zero variants remain
  unimplemented or unvalidated.
- If a sketch crashes, the core attempts a USB-serial fault report and activity-LED indication,
  but early boot failures can occur before diagnostics are available.

## Getting help and contributing

Check [Troubleshooting](docs/troubleshooting.md), then open a
[GitHub issue](https://github.com/danix762/pizero-arduino-core/issues) with your board model, core
commit, compiler version, minimal sketch, expected/actual behavior, and relevant logs. Hardware
test reports—successful or unsuccessful—are especially useful at this stage.

## License

The repository's own code is MIT-licensed; see [LICENSE](LICENSE). Third-party code retains its
original license; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
