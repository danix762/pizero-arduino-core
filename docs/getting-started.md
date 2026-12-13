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
- Standard partitioning/FAT utilities and `curl`

Install the compiler and utilities:

**Debian / Ubuntu**

```bash
sudo apt update
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi dosfstools fdisk curl git
```

**Arch / Manjaro**

```bash
sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib arm-none-eabi-binutils dosfstools util-linux curl git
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

For a release ZIP instead, extract the release into `~/Arduino/hardware/pizero/` so that its
`bcm2835` directory has the layout shown above. Avoid an extra nested directory such as
`bcm2835/bcm2835/boards.txt`.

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

Open `PIZEROBOOT` in your file manager and copy these four files into its **root directory**:

1. `bootcode.bin`
2. `start.elf`
3. `fixup.dat`
4. `config.txt` from the core's [`sdcard/config.txt`](../sdcard/config.txt)

Do not put them inside `PIZERODATA`, and do not rename them. You do not need a `kernel.img` yet;
the Arduino IDE creates it from your sketch.

See [SD cards and FatFs](sd-card.md) for the complete layout and an explanation of each file.

## 3. Select the board

Start or restart the Arduino IDE, then choose:

**Tools → Board → Raspberry Pi Zero Boards → Raspberry Pi Zero**

Leave the optimization setting at its default for your first test. If Raspberry Pi Zero is absent,
recheck the directory layout and restart the IDE.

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

## 5. Upload to the card

Keep `PIZEROBOOT` mounted on your computer and click **Upload** in the Arduino IDE.

The IDE will:

1. Compile the sketch and core with `arm-none-eabi-gcc` / `arm-none-eabi-g++`
2. Link a bare-metal executable
3. Convert it to `kernel.img`
4. Run `tools/upload.sh` to find a mounted Pi boot volume and copy `kernel.img` there

Wait for **Upload complete**. If the tool cannot find a card, see
[Upload troubleshooting](troubleshooting.md#the-upload-tool-cannot-find-the-sd-card).

Safely eject both partitions, remove the card, and insert it into the unpowered Pi Zero.

> Every normal upload replaces `kernel.img` on the boot partition. Keep `bootcode.bin`, `start.elf`,
> `fixup.dat`, and `config.txt` in place.

## 6. Power the Pi and check the result

1. Connect the Pi's **USB** micro-USB port to your computer with a data cable.
2. Connect a suitable power supply to **PWR**.
3. Wait a moment for USB enumeration.
4. In the Arduino IDE, select the new serial port, commonly `/dev/ttyACM0` on Linux.
5. Open the Serial Monitor.

The green activity LED should change state every 500 ms, and the Serial Monitor should repeatedly
print:

```text
Hello from the Pi Zero!
```

No HDMI display is required for this test. The Serial Monitor's baud setting does not matter for
USB `Serial`.

## 7. Try a no-wiring example

After Blink works, open **File → Examples → BCM2835Extras → BoardInfo** and upload it. It prints
board, firmware, memory, clock, temperature, and random-number information over USB serial.

Then try **SelfTest**, which exercises several BCM2835Extras features without external wiring.
These two examples provide a useful baseline before adding external hardware.

## What to expect during development

- Moving the SD card between the computer and Pi is part of the current upload workflow.
- There is no Linux shell to fall back to while the sketch is running.
- Keep `loop()` responsive. Normal USB service happens between calls to `loop()` and during
  `delay()`; long busy loops can starve USB unless the experimental background USB mode is used.
- A crash handler attempts to report registers over USB serial and blink the activity LED, but a
  sufficiently early or severe failure may leave no diagnostic output.
- Many Arduino libraries assume AVR hardware or a different core and will not work unchanged.

Next: [Pins and peripherals](peripherals.md), [SD-card files](sd-card.md), or
[Troubleshooting](troubleshooting.md).
