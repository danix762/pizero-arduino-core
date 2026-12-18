# Getting started

This guide takes a new installation from an empty Arduino hardware directory to a blinking Pi Zero
and USB-serial output. No external LED, display, or USB-serial adapter is needed.

Read the [documentation overview](README.md) first if you are unsure what “bare metal” means.

## What you need

### Hardware

- An **original Raspberry Pi Zero (BCM2835)**. Pi Zero W and Pi Zero 2 W are not validated.
- A reliable 5 V power supply and cable for the Pi's **PWR** micro-USB port.
- A microSD card and a card reader for your Linux computer. A 1 GB or larger card is recommended.
- A data-capable micro-USB cable for USB serial.
- Optional: an HDMI display for framebuffer or video examples.

> Formatting erases the selected SD card. Use a card whose contents you do not need, or back it up.

### Computer software

- Linux
- Arduino IDE 2.x
- The `arm-none-eabi` bare-metal compiler and newlib
- Standard partitioning/FAT utilities, `curl`, Python 3, and pyserial for normal USB uploads

Install the compiler and utilities:

**Debian / Ubuntu**

```bash
sudo apt update
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi dosfstools fdisk curl git python3-serial
```

**Arch / Manjaro**

```bash
sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib arm-none-eabi-binutils dosfstools util-linux curl git python-pyserial
```

The current `platform.txt` expects the compiler under `/usr/bin`. Distribution packages normally
put it there. After installation, check:

```bash
/usr/bin/arm-none-eabi-gcc --version
```

## 1. Install the core

The core must be at this exact location:

```text
~/Arduino/hardware/pizero/bcm2835/boards.txt
```

Clone it there:

```bash
mkdir -p ~/Arduino/hardware/pizero
git clone https://github.com/danix762/pizero-arduino-core.git ~/Arduino/hardware/pizero/bcm2835
```

If the destination already exists and is not empty, do not blindly clone over it. Move your old
copy aside or update it with Git if it is already a clone.

For the packaged release instead, download
[`pizero-arduino-core-0.2.0-alpha.zip`](https://github.com/danix762/pizero-arduino-core/releases/tag/v0.2.0-alpha)
and extract it into `~/Arduino/hardware/pizero/`. The archive contains one top-level `bcm2835`
directory, producing `~/Arduino/hardware/pizero/bcm2835/boards.txt` as shown above. Avoid an extra
nested directory such as `bcm2835/bcm2835/boards.txt`.

Check the installation:

```bash
ls ~/Arduino/hardware/pizero/bcm2835/boards.txt
ls ~/Arduino/hardware/pizero/bcm2835/platform.txt
```

Restart the Arduino IDE after installing or updating the core.

## 2. Prepare the SD card

From the installed core directory, run the interactive formatter:

```bash
cd ~/Arduino/hardware/pizero/bcm2835
sudo ./tools/format_sdcard.sh
```

Read the device list carefully. Select the **whole SD-card device**, such as `/dev/sdb` or
`/dev/mmcblk0`, not a partition such as `/dev/sdb1`. The script shows the selected device again and
requires an exact confirmation before erasing it.

For a non-destructive layout preview, see [SD cards and FatFs](sd-card.md).

The formatter creates:

- `PIZEROBOOT`: 256 MiB for boot firmware and `kernel.img`
- `PIZERODATA`: the remaining space for sketch data and video

It also installs and byte-verifies `config.txt` and a bundled first-boot Blink `kernel.img`. That
image contains the default USB upload service, so no initial Arduino SD upload is required.

Next, download the Raspberry Pi boot files:

```bash
mkdir -p pi-firmware
cd pi-firmware
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/bootcode.bin
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/start.elf
curl -LO https://github.com/raspberrypi/firmware/raw/master/boot/fixup.dat
```

If those links fail, download the files manually from the `boot/` directory in the
[Raspberry Pi firmware repository](https://github.com/raspberrypi/firmware).

Open `PIZEROBOOT` in your file manager and copy these three firmware files into its **root directory**:

1. `bootcode.bin`
2. `start.elf`
3. `fixup.dat`

The formatter already installed `config.txt` and `kernel.img`. Do not put the firmware inside
`PIZERODATA` or rename it. The final boot partition should contain all five files:
`bootcode.bin`, `start.elf`, `fixup.dat`, `config.txt`, and `kernel.img`.

If you prepared a card manually instead of using the formatter, also copy the core's
[`sdcard/config.txt`](../sdcard/config.txt) and upload a kernel before the first boot.

See [SD cards and FatFs](sd-card.md) for the complete layout and an explanation of each file.

## 3. Select the board

Start or restart the Arduino IDE, then choose:

**Tools → Board → Raspberry Pi Zero Boards → Raspberry Pi Zero**

Leave the optimization setting at its default for your first test, and leave **Tools → Upload
Method → USB (verified)** selected. If Raspberry Pi Zero is absent, recheck the directory layout
and restart the IDE.

## 4. Create the first sketch

Create a new sketch and replace its contents with:

```cpp
void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);
  Serial.println("Pi Zero bare-metal sketch starting");
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  delay(500);
  digitalWrite(LED_BUILTIN, LOW);
  delay(500);
  Serial.println("Hello from the Pi Zero!");
}
```

`LED_BUILTIN` is GPIO 47, the original Pi Zero's green activity LED. `Serial` is USB serial, not
the GPIO UART. The baud value passed to `Serial.begin()` is accepted for Arduino compatibility but
ignored by USB.

## 5. Boot the bundled image and upload over USB

Safely eject the prepared card, insert it into the unpowered Pi Zero, and boot it. The bundled image
should blink the activity LED and print a USB-upload-ready message. It keeps the Pi responsive so
your first custom upload can use USB immediately.

In the Arduino IDE:

1. Keep **Tools → Upload Method → USB (verified)** selected.
2. Select the Pi's CDC serial port, commonly `/dev/ttyACM0`.
3. Click **Upload**.
4. The IDE compiles the sketch into `kernel.img`, then runs `tools/usb_stage.py`.
5. Wait for SD read-back verification and `Activated 0:/kernel.img`.
6. The Pi resets automatically into your new sketch.

The previous bundled kernel is preserved as `kernel.img.bak`. If the bundled image is missing or
the current sketch cannot service USB, select **SD Card (recovery/first upload)** instead; see
[SD-card recovery](sd-card.md#sd-card-upload-workflow-first-upload-and-recovery) or
[USB troubleshooting](usb-kernel-staging.md#troubleshooting).

## 6. Power the Pi and check the result

1. Connect the Pi's **USB** micro-USB port to your computer with a data cable and power through **PWR**.
2. After the automatic reset, wait for USB to enumerate again.
3. In the Arduino IDE, select the new serial port, commonly `/dev/ttyACM0` on Linux.
4. Open the Serial Monitor.

The green activity LED should change state every 500 ms, and the Serial Monitor should repeatedly
print:

```text
Hello from the Pi Zero!
```

No HDMI display is required for this test. The Serial Monitor's baud setting does not matter for
USB `Serial`.

## 7. Use USB for later uploads

The new core services USB uploads automatically between `loop()` calls and inside `delay()`:

1. Select **Tools → Upload Method → USB (verified)**.
2. Select the Pi's USB CDC serial port.
3. Click **Upload** while the Pi is running a responsive sketch.
4. Wait for the read-back CRC comparison and `Activated 0:/kernel.img`.
5. The Pi resets automatically into the new kernel; wait for its USB port to reappear.

The previous kernel is saved as `kernel.img.bak`. Reset occurs 500 ms after the success response.
See [USB kernel upload](usb-kernel-staging.md) for protocol behavior, command-line usage, and recovery.

## 8. Try a no-wiring example

After Blink works, open **File → Examples → BCM2835Extras → BoardInfo** and upload it. It prints
board, firmware, memory, clock, temperature, and random-number information over USB serial.

Then try **SelfTest**, which exercises several BCM2835Extras features without external wiring.
These two examples provide a useful baseline before adding external hardware.

## What to expect during development

- The formatter's bundled Blink image makes USB available for the first custom upload. SD copying
  remains available for crashed sketches, missing images, and kernels that cannot service USB.
- There is no Linux shell to fall back to while the sketch is running.
- Keep `loop()` responsive. Normal USB service and USB upload handling happen between calls to
  `loop()`, during `delay()`, and inside blocking video playback. TinyUSB also has a default 1 kHz
  interrupt service; other long busy loops can still starve main-context upload work.
- A crash handler attempts to report registers over USB serial and blink the activity LED, but a
  sufficiently early or severe failure may leave no diagnostic output.
- Many Arduino libraries assume AVR hardware or a different core and will not work unchanged.

Next: [Pins and peripherals](peripherals.md), [SD-card files](sd-card.md), or
[Troubleshooting](troubleshooting.md).
