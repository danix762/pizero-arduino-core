# Pins and peripherals

This guide covers the currently exposed hardware APIs. It is a practical reference, not a claim of
full Arduino compatibility.

## Read this before wiring anything

- Pin arguments are **Broadcom GPIO numbers**, not physical header numbers.
- Pi Zero GPIO uses **3.3 V logic and is not 5 V tolerant**.
- Do not connect 5 V UART signals, 5 V SPI devices, or 5 V I2C pull-ups directly.
- Power external hardware off before rewiring, and use appropriate level shifting/current limits.
- Several interfaces have only limited test coverage. Start with a simple known-good example.

## Common pin map

| Function | BCM GPIO | Physical header pin | Notes |
|---|---:|---:|---|
| I2C SDA | 2 | 3 | `Wire` |
| I2C SCL | 3 | 5 | `Wire` |
| UART TX | 14 | 8 | `Serial1`, 3.3 V |
| UART RX | 15 | 10 | `Serial1`, 3.3 V |
| SPI MOSI | 10 | 19 | `SPI` |
| SPI MISO | 9 | 21 | `SPI` |
| SPI SCLK | 11 | 23 | `SPI` |
| Example chip select | 8 | 24 | Ordinary GPIO; drive it yourself |
| PWM | 18 | 12 | Shares a channel with GPIO 12 |
| PWM | 12 | 32 | Shares a channel with GPIO 18 |
| PWM | 13 | 33 | Shares a channel with GPIO 19 |
| PWM | 19 | 35 | Shares a channel with GPIO 13 |
| On-board activity LED | 47 | Not on header | `LED_BUILTIN` |

Physical pin numbers above refer to the standard 40-pin header. GPIO 0–53 are accepted by the
low-level digital functions, but many are not header pins or have special board functions. Avoid
SD-card, USB, and other system pins unless you know exactly how they are being used.

## Digital GPIO

```cpp
const uint8_t BUTTON_PIN = 2;
const uint8_t OUTPUT_PIN = 3;

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(OUTPUT_PIN, OUTPUT);
}

void loop() {
  digitalWrite(OUTPUT_PIN, digitalRead(BUTTON_PIN) ? LOW : HIGH);
}
```

Available modes are `INPUT`, `OUTPUT`, `INPUT_PULLUP`, and `INPUT_PULLDOWN`. `digitalRead()` returns
`HIGH` or `LOW`.

This example uses GPIO 2 and 3, which are also the I2C pins. Do not use `Wire` on those pins at the
same time. Note that GPIO 2 and 3 may have board-level pulls; check your hardware when using them
for other purposes.

## PWM output

`analogWrite(pin, value)` accepts values from 0 to 255 on GPIO 12, 13, 18, and 19. Output is about
1 kHz with 8-bit duty-cycle control.

```cpp
void setup() {
  pinMode(18, OUTPUT);
  analogWrite(18, 128); // Approximately 50% duty cycle
}

void loop() {}
```

GPIO 12 and 18 share one PWM channel; GPIO 13 and 19 share another. Changing shared-channel
settings can therefore affect both pins. This is hardware PWM, not an analog voltage DAC. There
are currently no Arduino analog inputs (`analogRead` is not provided).

## GPIO interrupts

`attachInterrupt()` supports GPIO 0–31 with `RISING`, `FALLING`, or `CHANGE`:

```cpp
volatile uint32_t edges = 0;

void onEdge() {
  edges++;
}

void setup() {
  pinMode(4, INPUT_PULLUP);
  attachInterrupt(4, onEdge, FALLING);
}

void loop() {
  // Read edges in your main program; keep interrupt work small.
}

void stopCounting() {
  detachInterrupt(4);
}
```

`digitalPinToInterrupt(pin)` is currently the pin number itself. Keep callbacks short and avoid
blocking, USB, SD, or other complex work inside interrupt context. Mechanical buttons normally
need debouncing in software or hardware.

## Timing

- `millis()` returns an unsigned 32-bit millisecond count.
- `micros()` returns an unsigned 32-bit microsecond count and wraps after about 71.6 minutes.
- `delay(ms)` waits while servicing main-context USB.
- `delayMicroseconds(us)` busy-waits and does not service USB.

Use subtraction when comparing wrap-around timers:

```cpp
uint32_t started = micros();
// Later:
uint32_t elapsed = micros() - started;
```

## USB `Serial` and hardware `Serial1`

| Object | Connection | Notes |
|---|---|---|
| `Serial` | Pi Zero **USB** micro-USB port to a computer | USB CDC; baud argument ignored |
| `Serial1` | GPIO 14 TX and GPIO 15 RX | PL011 UART; real baud rate; 3.3 V only |

USB serial:

```cpp
void setup() {
  Serial.begin(115200);
  delay(1500); // Give a connected host time to enumerate before printing.
  Serial.println("USB serial is working");
}

void loop() {}
```

Hardware UART:

```cpp
void setup() {
  Serial1.begin(9600, SERIAL_8N1);
  Serial1.println("UART is working");
}

void loop() {
  if (Serial1.available()) {
    Serial1.write(Serial1.read());
  }
}
```

`Serial1` has interrupt-buffered RX and has only been loopback tested so far. Cross TX/RX and
connect grounds when attaching a 3.3 V UART device. Never connect an RS-232 voltage-level port.

## I2C with `Wire`

- SDA = GPIO 2, physical pin 3
- SCL = GPIO 3, physical pin 5
- Uses standard `beginTransmission`, `write`, `endTransmission`, `requestFrom`, and `read` calls
- TX and RX buffers are 32 bytes each

```cpp
#include <Wire.h>

void setup() {
  Wire.begin();
  Wire.setClock(100000);

  Wire.beginTransmission(0x3C); // Example 7-bit device address
  Wire.write(0x00);
  uint8_t status = Wire.endTransmission();
  if (status != 0) {
    // The addressed device did not complete the transaction.
  }
}

void loop() {}
```

Check your module's pull-up voltage. Some 5 V I2C modules pull SDA/SCL up to 5 V and are unsafe
without modification or level shifting. I2C has been tested with an LCD, not with a broad device
matrix.

## SPI0 with `SPI`

- MOSI = GPIO 10, physical pin 19
- MISO = GPIO 9, physical pin 21
- SCLK = GPIO 11, physical pin 23
- Chip select is controlled manually with a GPIO

```cpp
#include <SPI.h>

const uint8_t CS_PIN = 8;

void setup() {
  pinMode(CS_PIN, OUTPUT);
  digitalWrite(CS_PIN, HIGH);
  SPI.begin();
}

uint8_t transferOneByte(uint8_t value) {
  SPI.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(CS_PIN, LOW);
  uint8_t result = SPI.transfer(value);
  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();
  return result;
}

void loop() {}
```

`transfer16()` and in-place buffer `transfer()` are also available. SPI has been loopback tested;
specific external devices still need validation.

## USB keyboard and mouse

The Pi can appear to a computer as a USB keyboard or mouse:

```cpp
#include <Keyboard.h>
#include <Mouse.h>

void setup() {
  Keyboard.begin();
  Mouse.begin();
  delay(2000);
}

void typeOnce() {
  Keyboard.println("Hello from Pi Zero");
}

void movePointer() {
  Mouse.move(10, 0);
}

void loop() {}
```

These examples are fragments rather than complete interactive programs. Add deliberate triggers
and delays before calling `typeOnce()` or `movePointer()`; otherwise a sketch can take over input
unexpectedly. This is USB **device** functionality. USB host mode for plugging keyboards, drives,
or hubs into the Pi is not currently configured.

## Framebuffer `Display`

`Display` allocates a 32-bit framebuffer through the firmware and provides drawing primitives and
fixed-font text:

```cpp
#include "Display.h"

static Display display;

void setup() {
  if (!display.begin(640, 480)) return;

  display.fillScreen(0xFF101820);
  display.setCursor(10, 10);
  display.setTextColor(0xFFFFFFFF);
  display.setTextSize(2);
  display.println("Bare-metal Pi Zero");
}

void loop() {}
```

Colors in the examples use `0xAARRGGBB` (alpha, red, green, blue). `getFramebuffer()` and
`getPitch()` allow direct access. Rotation currently only stores a value; inversion and custom
fonts are stubs. VideoCore video rendering uses a separate display layer, so it can temporarily
cover framebuffer content during playback.

## BCM2835Extras

```cpp
#include <BCM2835Extras.h>
```

Use the global `BCM` object:

| Area | Main calls |
|---|---|
| Random numbers | `randomRead()`, `random32()`, `randomBytes()`; not for cryptography |
| Watchdog/reset | `watchdogStart()`, `watchdogFeed()`, `watchdogStop()`, `watchdogRemainingMs()`, `reset()` |
| Board/firmware | `boardName()`, `boardRevision()`, `serialNumber()`, `firmwareRevision()` |
| Memory/temperature | `armMemoryBytes()`, `gpuMemoryBytes()`, `temperatureMilliC()`, `temperatureC()` |
| Clocks | `clockHz(id)`, `setClockHz(id, hz)` |
| GPCLK | `gpclkStart(pin, hz)`, `gpclkStop(pin)` on GPIO 4, 5, 6, or 20 |

Start with the **BoardInfo** and **SelfTest** examples. The watchdog can reboot the board. Changing
CORE, EMMC, or UART clocks while SPI, I2C, SD, or UART is active can break those drivers.

## Arduino-library compatibility

This core implements a subset of Arduino APIs. In particular:

- There is no `SD.h` wrapper; use FatFs as described in [SD cards and FatFs](sd-card.md).
- There is no ADC/`analogRead` support.
- Many architecture-specific AVR registers and libraries are unavailable.
- Do not assume a library works merely because the IDE compiles it for another Arduino board.

Check the headers under `cores/arduino/` and the bundled examples when you are unsure whether an
API exists.
