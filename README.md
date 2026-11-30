# OFFGRID: off-grid LoRa communicator

Two handheld nodes that send text messages and GPS positions to each other over
915 MHz LoRa, with no phone network, Wi-Fi or internet.

> **Messages are NOT encrypted yet.** Anyone with a LoRa radio on the same
> settings can read them, including any location you send.

![Boot screen](docs/images/splash.png)

## Contents

- [Features](#features)
- [Screens](#screens)
- [How it works](#how-it-works)
- [Required hardware](#required-hardware)
- [Wiring](#wiring)
- [Install and flash](#install-and-flash)
- [Using the device](#using-the-device)
- [GPS](#gps)
- [Radio protocol](#radio-protocol)
- [Storage](#storage)
- [Code layout](#code-layout)
- [Configuration](#configuration)
- [Troubleshooting](#troubleshooting)
- [What has been tested](#what-has-been-tested)
- [Roadmap](#roadmap)

## Features

| Feature | Details |
|---|---|
| Messaging | Preset messages, or type up to 160 characters on a multi-tap keypad |
| Delivery receipts | "Delivered" only after the other node has stored the message |
| Retries | 4 attempts per part, then "No reply" with a manual retry |
| Long messages | Split into parts of 48 characters and rebuilt by the receiver |
| Sender ID | 4-digit hex ID derived from each chip's unique serial number |
| Inbox | Last 10 messages, saved in flash so they survive a restart |
| Alerts | Full-screen popup and 3 blinks of the board LED; optional buzzer |
| Signal info | RSSI and SNR of what was last heard |
| GPS (optional) | Satellite signal display, position, and "Send location" |
| Home screen | Sliding icon cards on a two-colour OLED |

## Screens

These images are drawn by the project's own UI code, using sample data.

**Home cards** (yellow strip: name of the highlighted card)

![Home cards](docs/images/home.png)

**Inside the cards**

![Screens](docs/images/screens.png)

## How it works

```mermaid
flowchart LR
  subgraph A["Node A"]
    BA["4 buttons"] --> MA["STM32F103"]
    MA --> DA["OLED 128x64"]
    GA["GPS NEO-6M (optional)"] -->|"UART 9600"| MA
    MA <-->|"SPI"| RA["SX1262 radio"]
  end
  subgraph B["Node B"]
    RB["SX1262 radio"] <-->|"SPI"| MB["STM32F103"]
    MB --> DB["OLED 128x64"]
    BB["4 buttons"] --> MB
  end
  RA <-->|"LoRa 915 MHz"| RB
```

Both nodes run the **same firmware**. Each one works out its own ID at boot.

## Required hardware

| Item | Qty | Notes |
|---|---|---|
| DX-SMART **DX-PJ26 V1.2** board (STM32F103C8T6) | 2 | Has a CH340 USB serial chip, KEY and RST buttons |
| **DX-LR30-900M22S** LoRa module (SX1262, 915 MHz) | 2 | Plugs into the sockets on the board |
| 915 MHz antenna | 2 | **Required before transmitting** |
| SSD1306 OLED board, 128x64, I2C, with 4 buttons | 2 | 8 pins: `GND VCC SCL SDA K4 K3 K2 K1` |
| Female-to-female jumper wires | ~20 | |
| USB **data** cables | 2 | Charge-only cables will not work |
| GY-NEO6MV2 or similar **NEO-6M** GPS with antenna | 0-2 | Optional |
| Buzzer | 0-2 | Optional, off by default |
| 2 x 100 kOhm resistors | 0-2 | Optional battery voltage divider, off by default |
| Computer | 1 | Instructions below use macOS |

## Wiring

### OLED and buttons

```
 OLED board              STM32 board
 ----------              -----------
 GND  ------------------ GND
 VCC  ------------------ 3V3
 SCL  ------------------ PB6
 SDA  ------------------ PB7
 K1 (*)     ------------ PB12
 K2 (#)     ------------ PB13
 K3 (Down)  ------------ PB14
 K4 (Up)    ------------ PB15
```

- Buttons connect to ground when pressed; the firmware enables pull-ups.
- Some boards print **different pin labels on the front and back**. Confirm the
  order with a multimeter before powering a new unit.
- Do **not** plug this board straight into the `V G D C` socket: the pin order
  does not match.

### LoRa module (already connected on the board)

```
 STM32                    SX1262 module
 -----                    -------------
 PA4  ------------------> NSS
 PA5  ------------------> SCK
 PA6  <------------------ MISO
 PA7  ------------------> MOSI
 PA3  ------------------> RESET
 PA2  <------------------ BUSY
 PC15 <------------------ DIO1
 PA0  ------------------> TXEN
 PA1  ------------------> RXEN
```

### GPS (optional)

```
 NEO-6M                   STM32 board
 ------                   -----------
 VCC  ------------------- 3V3  (use 5V only if your module's label allows it)
 GND  ------------------- GND
 TX   ------------------> PB10  (printed B10)
 RX      not connected
```

Unplug power before changing wires. Never connect the GPS to:

| Pin | Why |
|---|---|
| PB11 | The firmware drives it for the LED, so two outputs would fight |
| PA5, PA6 | Used by the radio |
| PA9, PA10 | Used by USB serial and flashing |

### Pin summary

| Pin | Use |
|---|---|
| PA0-PA7, PC15 | LoRa radio |
| PA9, PA10 | USB serial (CH340) |
| PA8 | Buzzer (optional, unverified pin) |
| PB1 | Battery voltage (optional, unverified pin) |
| PB6, PB7 | OLED I2C |
| PB10 | GPS data in |
| PB11 | Board LED |
| PB12-PB15 | Buttons |

## Install and flash

### 1. Install PlatformIO

```bash
brew install platformio        # or: pip install platformio
pio --version
```

Libraries and the compiler download automatically on the first build.

| Dependency | Version in `platformio.ini` |
|---|---|
| RadioLib | `^7.4.0` |
| U8g2 | `^2.35.9` |
| TinyGPSPlus | `^1.0.3` |

Built and checked with STM32 Arduino core 3.0.0. The GPS serial setup relies on
that core's `Uart` class.

### 2. Get the project and build it

```bash
cd lora-test
pio run
```

### 3. Find the serial port

Plug in a board and run:

```bash
pio device list
```

Look for the `USB Serial` entry (VID:PID `1A86:7523`), for example
`/dev/cu.usbserial-10`. The name depends on which USB socket you use. If yours
differs, change `upload_port` in `platformio.ini` or pass it on the command line.

### 4. Put the board in boot mode

1. Close any serial monitor.
2. **Hold KEY**.
3. **Press and release RST**.
4. Release KEY.

In boot mode the program is not running: no boot animation, and the buttons do
nothing.

### 5. Upload

```bash
pio run -t upload                                             # port from platformio.ini
pio run -t upload --upload-port /dev/cu.usbserial-110         # a different port
```

The program starts automatically afterwards. Repeat steps 4 and 5 for the second
node.

### 6. Check it

Attach both antennas, keep the nodes about 1 m apart, then:

1. Open **Device** on each node: it should say `Radio OK`, with different IDs.
2. Send **OK** from one: the sender shows `Delivered` and the other pops up the
   message and blinks.
3. Repeat in the other direction.

Optional serial log:

```bash
pio device monitor -p /dev/cu.usbserial-10 -b 115200
```

```
radio init success
node id 1A2B
gps: state=2 bytes=1617 good=59 sats=0 view=9 heard=3 best=27
```

`state`: 0 no data, 1 garbled, 2 searching, 3 position fix. `view=-1` means no
recent satellite report. Coordinates are never printed.

## Using the device

Buttons: **Up**, **Down**, **#** (select) and **\*** (back).

```mermaid
stateDiagram-v2
  [*] --> Home
  Home --> SendMenu: Messages
  Home --> Inbox: Inbox
  Home --> GPS: GPS
  Home --> Info: Signal / Battery / Sound / Device
  Home --> Restart: Restart
  SendMenu --> Keypad: Custom...
  SendMenu --> Sending: preset or location
  Keypad --> Sending: tap star
  Sending --> SendMenu: delivered, stop or back
  Inbox --> Message: hash
  Message --> Inbox: star
  Restart --> [*]: hash
```

| Screen | Controls |
|---|---|
| Home | Up/Down change card, **#** opens |
| Send Message | Up/Down move, **#** sends or opens keypad, **\*** back |
| Keypad | Up/Down pick a key, **#** types (press again within 1 s for the next letter), tap **\*** to send (back if empty), hold **\*** to delete |
| Sending | **\*** stops |
| No reply | **#** retries, **\*** back |
| New message popup | Up/Down scroll, **\*** closes |
| Inbox | Up/Down move, **#** opens, **\*** back |
| Message | Up/Down scroll, **hold #** deletes, **\*** back |
| GPS | **#** sends your position (when there is a fix), **\*** back |
| Sound | **#** toggles the beep |
| Restart | **#** confirms, **\*** back |

Keypad keys:

| Key | Characters | Key | Characters |
|---|---|---|---|
| 1 | `1` | 6 | `M N O 6` |
| 2 | `A B C 2` | 7 | `P Q R S 7` |
| 3 | `D E F 3` | 8 | `T U V 8` |
| 4 | `G H I 4` | 9 | `W X Y Z 9` |
| 5 | `J K L 5` | 0 | space, `0` |
| DEL | delete | | |

## GPS

The firmware only listens to the module (NMEA text at 9600 baud).

| GPS screen shows | Meaning |
|---|---|
| **No data** | Nothing arriving: check power and TX -> PB10 |
| **Garbled data** | Loose wire or wrong baud rate |
| **Searching** | Wiring works, no position yet |
| **Lat / Lon** | Position fix; press **#** to send it |

While searching:

| Line | Meaning |
|---|---|
| In view | Satellites the module lists (not necessarily received) |
| Heard | Satellites with a measurable signal |
| Best and bars | Signal strength; roughly, above 30 is good, below 20 very weak |
| `0 sats` (top right) | Satellites used for a position |
| rx | Valid GPS messages received; should keep rising |

A first fix needs a clear view of the sky, generally at least 4 satellites, and
can take many minutes. Indoors or between tall buildings it may never happen.
Phones do better because they also use Wi-Fi and cell towers.

## Radio protocol

| Setting | Value |
|---|---|
| Frequency | 915.0 MHz |
| Bandwidth | 125 kHz |
| Spreading factor | 9 |
| Coding rate | 4/7 |
| Sync word | Private |
| Output power | 10 dBm |
| Preamble | 8 symbols |

### Packet format

Multi-byte numbers are sent high byte first.

```
 byte:  0       1      2-3     4-5    6-7      8           9           10 ...
      +-------+------+-------+------+--------+-----------+-----------+-----------+
      | magic | type | from  | to   | msg id | frag index| frag count| payload   |
      | 0xC5  | 1/2  |       |      |        |           |           | 0-48 bytes|
      +-------+------+-------+------+--------+-----------+-----------+-----------+
        type 1 = DATA, type 2 = ACK (no payload)      to 0xFFFF = broadcast
```

### Delivery

```mermaid
sequenceDiagram
  participant S as Sender
  participant R as Receiver
  S->>R: DATA part 1 of 2
  R-->>S: ACK part 1
  S->>R: DATA part 2 of 2
  Note over R: save message to flash
  R--xS: ACK lost
  Note over S: wait 900 ms plus random delay
  S->>R: DATA part 2 of 2 (retry)
  Note over R: already saved, do not store twice
  R-->>S: ACK part 2
  Note over S: Delivered
```

- One part is in the air at a time (stop and wait).
- Each part gets 4 attempts, with up to 600 ms of random delay between them.
- The last part is acknowledged only after the message is stored.
- If the inbox is full of unread messages, the receiver stays silent.
- "No reply" can also mean the message arrived but every ACK was lost. Retrying
  reuses the message ID, so the receiver does not store it twice (unless it has
  restarted in between).

## Storage

```
 STM32 flash (128 KB used here)
 0x08000000 +----------------------------------+
            | program (limit 122,880 bytes)    |
 0x0801E000 +----------------------------------+
            | inbox slot 0   (2 KB)            |
            | inbox slot 1   (2 KB)            |
            | inbox slot 2   (2 KB)            |
            | inbox slot 3   (2 KB)            |
 0x08020000 +----------------------------------+
```

- Each save goes to the next slot, which spreads flash wear.
- A sequence number and CRC pick the newest intact copy, so a power cut during a
  save falls back to the previous one.
- When full, the oldest **read** message is dropped.
- The sound setting is saved too.
- Reflashing the firmware erases the chip, so expect the inbox to be lost.

The board is sold as a 64 KB STM32F103C8 but behaves as a 128 KB part, so the
project uses `genericSTM32F103CB`.

## Code layout

```
lora-test/
|-- platformio.ini      build, upload and library settings
|-- README.md
|-- docs/images/        screen pictures used above
`-- src/
    |-- config.h        pins, device name, optional hardware
    |-- main.cpp        setup, main loop, screens, flash driver, restart
    |-- buttons.h       debounce, click and long press
    |-- link.h/.cpp     packets, parts, ACKs, retries
    |-- inbox.h/.cpp    saved messages
    |-- gps.h/.cpp      GPS reading and satellite signals
    `-- ui.h/.cpp       everything drawn on the OLED
```

```mermaid
flowchart TD
  main["main.cpp"] --> buttons["buttons.h"]
  main --> link["link"]
  main --> inbox["inbox"]
  main --> gps["gps"]
  main --> ui["ui"]
  main --> radio["RadioLib"]
  link -. "hooks: transmit, deliver" .-> main
  inbox -. "flash driver" .-> main
  gps --> tiny["TinyGPSPlus"]
  ui --> u8g2["U8g2"]
```

`link` and `inbox` contain no hardware calls: `main.cpp` hands them functions for
the radio and flash, so they can be tested on a computer.

### Menu restart

The **Restart** card does not reset the chip. On this board a software reset
(`NVIC_SystemReset`) ended up in the ROM bootloader, leaving the screen frozen.
Instead, `restartProgram()` resets the clock and peripherals and jumps to the
start of the program. It cannot rescue a frozen device: use RST for that.

## Configuration

Edit `src/config.h`.

| Setting | Default | Purpose |
|---|---|---|
| `DEVICE_NAME` | `"OFFGRID"` | Boot screen name, 9 characters or fewer |
| `GPS_BAUD` | `9600` | GPS serial speed |
| `BUZZER_ENABLED` | `0` | Set to 1 once a buzzer is wired to `PIN_BUZZER` |
| `BATTERY_ENABLED` | `0` | Set to 1 once the divider is wired to `PIN_BATTERY` |
| `BATTERY_DIVIDER` | `2` | Ratio of the voltage divider |

Check that PA8 and PB1 are free on your board before using them.

Battery divider:

```
 battery + ---[100k]---+---[100k]--- GND
                       |
                      PB1
```

Never connect a LiPo cell directly to a pin: 4.2 V exceeds the 3.3 V limit.

Preset messages are the `MENU` list in `src/main.cpp`. Keep "Custom..." first and
"Send location" last.

## Troubleshooting

| Problem | What to try |
|---|---|
| `Failed to init device` | Redo boot mode. Or hold KEY while plugging in USB. Then disconnect add-on wires and retry |
| Port busy or "already open" | Close serial monitors and other uploads |
| No serial port listed | Use a data cable, try another USB socket |
| Blank screen | Check OLED power and wiring order; tap RST |
| `Radio ERR -2` | Radio chip not found: reseat the module |
| `No reply` | Check the other node is on, antennas fitted, same firmware |
| GPS `No data` | TX -> PB10, shared ground, module power |
| GPS stuck searching | Move to open sky and wait; watch **Heard** and **Best** |
| GPS board light off | Many modules blink only after a fix |

## What has been tested

State at the time of writing.

| Item | Status |
|---|---|
| Latest source builds (about 83 KB flash, 7.6 KB RAM) | Yes |
| Latest build running on hardware | **Not yet confirmed** |
| Flashing over USB, radio start-up | Seen on hardware with earlier builds |
| Message arrival and LED blink | Seen on hardware with an earlier build |
| ACK, retries, long messages, duplicate handling | Simulated on a computer, not systematically on hardware |
| Saved inbox, including power cut during a save | Simulated on a computer |
| GPS data reception | Seen on hardware with the earlier PB11 wiring |
| GPS reception on **PB10** | **Not yet tested on hardware** |
| GPS position fix and sending location | No fix obtained yet |
| Menu restart | Not yet confirmed on hardware |
| Battery and buzzer | Untested |

The computer tests are not part of this repository yet.

## Roadmap

- Encryption (AES-GCM with a pre-shared key and replay protection)
- ESP32-C3 as the main processor, with the STM32 as a radio coprocessor.
  The planned link used PB10 and PB11, now taken by the GPS and LED, so pins
  need to be reassigned
- Low-power receive and sleep
- Bluetooth link to a phone app
- Battery power and an enclosure

## Radio safety

- Never transmit without an antenna.
- 915 MHz is an ISM band in North America. Check your local rules for frequency,
  power and airtime before using it.
