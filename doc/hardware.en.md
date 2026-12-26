# Hardware

[← README](../README.en.md) · [Русский](hardware.md)

## Parts

| Part | What fits | Required |
|---|---|---|
| Processor | an ESP32-S3 module with 16 MB flash and 8 MB PSRAM (e.g. ESP32-S3-WROOM-1 N16R8; the N16R8V / N32R8V with 1.8 V memory do too - their GPIO 47 and 48 swing 1.8 V, which the Hardware editor flags) | yes |
| Display | over SPI: ILI9341 or ST7789 320×240, ILI9488 or ST7796S 480×320, ST7789 320×170 | yes |
| Encoder | rotary, with a push button | yes |
| Second encoder | the same kind - [the lists and scrubbing on it](#second-encoder) | no |
| DAC | PCM5102 (a module with line out), an ES9038Q2M decoder board or the SSM3582 amplifier | yes |
| Buttons | four tactile: sleep, quick panel, previous, next | no |
| USB stick | a USB-A socket on the D−/D+ pins | no |
| microSD | a slot over SPI | no |
| Ethernet | a W5500 module on SPI3 beside the card - a cable beside the Wi-Fi | no |
| IR receiver | a three-pin 38 kHz one: TSOP38238, VS1838B, HX1838 | no |
| Bluetooth | a second ESP32 module (WROOM-32) running [jradio-bt](https://github.com/jmper-ha/jradio-bt) | no |
| FM tuner | an RDA5807FP (digital sound over I2S) or a module on an RDA5807M (analogue output, or over I2S through a PCM1808 ADC) | no |
| Real-time clock | a DS3231 or DS1307 on I2C, with a cell - the time without a network and an alarm without Wi-Fi | no |
| Touch panel | the FT6336U on the ST7796S or ILI9488 module, on I2C - control by finger | no |
| Amplifier | any with a MUTE / SD input - the firmware mutes it on pause | no |
| S/PDIF out | digital, on a free pin: coaxial (two resistors and a capacitor) or an optical transmitter | no |
| Peripheral power switch | a load switch or a P-MOSFET - cuts the periphery in sleep | no |

Everything optional is up to you: what is not on the board is not in the menu
nor in the web interface.

## How to describe the board

The board's description - which display, what is fitted and on which pins -
is called the wiring. The firmware reads it at every start. There are two
ways to set it:

- **In the editor on the site** - the Hardware tab at
  [jmper-ha.github.io/jradio](https://jmper-ha.github.io/jradio/). Pins are
  picked from a list or by clicking the module's picture, and the checks at
  the bottom will not let two signals share a pin or a part go without one.
  The wiring is written to the board together with the firmware, from the same
  browser - see [Building and flashing](build.en.md#from-the-browser). Nothing
  to install.
- **In [`board_options.h`](../board_options.h)** - for a build from source,
  see below. `idf.py flash` writes the wiring from this file on every flash.

One rule for both: **everything that is wired has to be in the wiring.** The
firmware drives only the pins it knows about. An amplifier's MUTE or a DAC's
XSMT wired to a GPIO but left out of the wiring leaves the board silent - the
level meter moves, the speakers do not. An optional part that is not
physically there is the opposite: switch it off, and the sound is not
affected.

## board_options.h

For a build from source the board is described in
[`board_options.h`](../board_options.h) at the project root. A part is chosen
with one line, the pinout with one line per pin:

```c
#define DISPLAY   DISPLAY_ST7796S_480_320
#define AUDIO_DAC DAC_PCM5102
#define TFT_CS_GPIO 10
...
```

The valid part names are listed in
[`board_parts.h`](../components/board/include/board_parts.h). A typo stops the
build instead of giving a silent device.

**An optional part is enabled by its block of lines and disabled by removing
it** (or commenting it out): no microSD block - no card in the menu; no
`BUTTON_*_GPIO` lines - the firmware builds with the encoder alone. Instead of
the encoder three buttons can go on the same three lines - + on Encoder A, - on
Encoder B, OK on the encoder's push - with "Three buttons instead of the
encoder" on in the wiring (`ENCODER_AS_BUTTONS 1`): one or the other. Features
without hardware - Yandex Music and DLNA - are switched with the
`YANDEX_MUSIC` and `DLNA` lines set to `FEATURE_ON` or `FEATURE_OFF`.

## The default pinout

| Part | GPIO | | Part | GPIO |
|---|---:|---|---|---:|
| TFT CS | 10 | | Encoder button | 6 |
| TFT DC | 47 | | Encoder A | 5 |
| TFT MOSI | 11 | | Encoder B | 7 |
| TFT SCLK | 12 | | Sleep button | 21 |
| Backlight | 2 | | Quick_menu button | 45 |
| PCM5102 DOUT | 16 | | Prev button | 46 |
| PCM5102 BCLK | 18 | | Next button | 9 |
| PCM5102 LRCK | 17 | | USB D− | 19 |
| microSD CS | 1 | | USB D+ | 20 |
| microSD SCK | 41 | | IR receiver (optional) | 4 |
| microSD MISO | 40 | | UART for flashing | 43, 44 |
| microSD MOSI | 42 | | | |

The typical schematic with this pinout: an ESP32-S3-DevKitC-1, an ST7796S
display, a PCM5102 DAC, the encoder, four buttons and a USB-A socket for a
drive.

![Typical schematic: ESP32-S3, ST7796S, PCM5102, encoder, buttons, USB](common_connections.png)

What matters when wiring:

- **Flashing goes through UART (GPIO 43, 44), not the USB connector.** USB
  belongs to the stick, and the built-in USB-Serial-JTAG sits on the same pins
  19/20. A USB-UART bridge is needed - most dev modules already have one.
- **The stick's socket needs 5 V.** The ESP32-S3 does not power its USB: the
  socket's VBUS goes to the board's +5 V, GND is common, D- to GPIO 19, D+ to
  GPIO 20. If the stick goes into the board's own USB connector through an OTG
  adapter, many boards (YD-ESP32-S3 / N16R8, for one) only feed 5 V to that
  connector once the "USB-OTG" ("IN-OUT") jumper is closed. The sign of no
  power: `usb: USB Host ready` in the log, then only `no drive yet;
  re-enumerating the root port` - the stick never appears on the bus.
- **The stick in FAT32 (or FAT16).** The firmware does not read exFAT, and
  large sticks often come formatted with it.
- **The sleep button must be on GPIO 0-21**: only those pins can wake the chip
  from deep sleep. The same goes for the IR receiver if the remote is to wake
  the device.
- The display's RST is tied to the module's reset. If your module brings RST
  out separately, name it with `TFT_RESET_GPIO` (the line is in the file,
  commented out).
- microSD has its own SPI3 bus: the display has no MISO wired, and the card
  cannot work without one. No card-detect is wired - the card is found on
  entering the source.
- The internal pull-ups of the encoder and the buttons are always on. A
  button can go straight between its pin and ground, with no resistor of its
  own; an external one does no harm.

## The display

The panel and its orientation are one name: `DISPLAY_ILI9341_320_240` is
landscape, `DISPLAY_ILI9341_240_320` the same module standing on end. The
screens are laid out for each shape separately: portrait lists show more rows,
and the cover stands above the titles rather than beside them.

| Panel | Names | Notes |
|---|---|---|
| ILI9341 320×240 | `DISPLAY_ILI9341_320_240`, `DISPLAY_ILI9341_240_320` | the most common one; both orientations verified |
| ST7789 320×240 | `DISPLAY_ST7789_320_240`, `DISPLAY_ST7789_240_320` | landscape verified, portrait derived |
| ST7789 320×170 (1.9") | `DISPLAY_ST7789_320_170` | landscape only; its own compact layout |
| ILI9488 480×320 | `DISPLAY_ILI9488_480_320`, `DISPLAY_ILI9488_320_480` | 18-bit colour over SPI; the driver from the component registry installs itself; both orientations verified |
| ST7796S 480×320 | `DISPLAY_ST7796S_480_320`, `DISPLAY_ST7796S_320_480` | the project default; landscape verified |
| NV3007 428×142 (bar) | `DISPLAY_NV3007_428_142` | landscape only; its own layout; RES - see below |

All panels connect with the same six wires (CS, DC, MOSI, SCLK, backlight,
power). Drivers that are not selected do not go into the firmware.

**Power the panel from its own regulator**, e.g. an AMS1117-3.3 fed from +5 V,
not from the ESP32-S3 module's 3V3 pin: the module's LDO cannot carry the panel
along with everything else, and the picture flickers - worse on midtones and
at high brightness. Capacitors on the module's pins do not help; that was
tested.

If the panel stands differently from what was expected, the picture can be
mirrored vertically and horizontally in the device's settings - no rebuild.

**An ILI9488 with an IPS glass** runs on the same firmware as a TN one: the
driver starts the chip with the IPS set, and a TN glass looks the same with
it. One thing differs: an IPS glass shows a negative without inversion, so for
it "Invert colours" is switched on in the settings.

**NV3007: RES not on EN.** The module's reset tied to the ESP32-S3 module's EN
gave a user a garbled picture after power-on (and a clean one after waking
from sleep): the reset came while the panel's supply was still rising. The
firmware resets the panel by command at every start anyway, so RES can be
left unconnected - if the module pulls it up itself (about 3.3 V on the bare
pin). If it floats (zero, or wandering), put 10 kOhm from RES to the panel's
3.3 V, better with 1 uF from RES to GND. A GPIO of its own on RES works too.
The display's RESET in the description is then "-" (or that GPIO).

## Audio

The **PCM5102** runs over I2S without MCLK: 16-bit stereo slots, BCLK = 32 × Fs.
On the module:

- **Tie SCK to ground and XSMT to 3.3 V.** Left floating, they cause rare
  audio dropouts with a perfectly healthy digital path.
- If XSMT is handed to the firmware (`AUDIO_DAC_MUTE_GPIO`, below), the
  factory jumper to 3.3 V must be cut.

### The amplifier: the MUTE pin

If a speaker amplifier is fitted, hand its MUTE / SD / standby input to the
firmware:

```c
#define AUDIO_AMP_GPIO 39
#define AUDIO_AMP_ON_LEVEL 1     // the level at which the amplifier plays
```

The firmware opens the amplifier only while sound is actually produced - on
pause, on stop and while the sound goes to a Bluetooth speaker it is muted and
does not hiss into the speakers. Two rules against clicks:

- pull the pin with a resistor to the "quiet" side: during reset and the
  first milliseconds of boot nobody drives it;
- the firmware mutes before stopping I2S itself, so a DAC that lost its clock
  does not thump into the speakers.

### The SSM3582 amplifier

The SSM3582 takes the PCM5102's place: a class-D stereo amplifier with an I2S
input, the speakers connect straight to it. In the configurator it is the
"SSM3582" DAC, in `board.csv` it is `dac,ssm3582`. Tried on the ChipStudio
SSM3582 Artwork module.

| Module | ESP32-S3 |
|---|---|
| DATA | I2S DOUT (16) |
| BC | I2S BCLK (18) |
| LR | I2S LRCK (17) |
| SDA, SCL | the I2C0 bus |
| GND | GND |

- **Vin takes 5-16 V from a supply of its own.** Without power the module holds
  SDA to ground and the whole bus goes quiet: clock, touch, tuner. Power it
  before the board or together with it. The module and the ESP32 share a ground.
- **The address is set by the ADDR0 and ADDR1 jumpers and read at power-up.**
  Change them with the power off and do not leave a pin floating: the address
  table has no such level, and the amplifier may not answer. The RDA5807 tuner
  holds 0x10 and 0x11. With a tuner, ADDR0 through 47 kOhm to ground and ADDR1 to
  ground will do: that is 0x18. The ADDR pins are 1.8 V, do not feed them from outside.
- **The output is bridged:** do not tie a speaker's minus to ground.
- **Gain** (`dac_gain`, 13-21 dB) goes by the supply voltage: the signal clips
  above it. 13 dB already reaches 6.3 V peak: on a 5 V supply the top fifth of
  the volume range distorts, full volume takes 7-9 V.

The amplifier needs no MUTE pin: the firmware powers it down over I2C, before the
clock stops.

**Bluetooth works with the SSM3582 only through the S3** - see [Sound through the
S3](#sound-through-the-s3). The jradio-bt module on its own clocks the bus at
32 x Fs, and this amplifier wants at least 50 x Fs, so without that wire the
speakers stay silent. The configurator will not accept such a board.

### The ES9038Q2M decoder board

In the PCM5102's place a ready-made ES9038Q2M decoder board can go: it clocks
itself and asks for no MCLK from the ESP32. In the configurator it is the
"ES9038Q2M" DAC, in `board.csv` it is `dac,es9038q2m`, in `board_options.h` it is
`AUDIO_DAC DAC_ES9038Q2M`. Four wires:

| Board | ESP32-S3 |
|---|---|
| DATA | I2S DOUT (16) |
| FSCLK (= LRCK) | I2S LRCK (17) |
| BCLK | I2S BCLK (18) |
| GND | GND |

- **Power from a supply of its own, as the board's description says.** The board
  and the ESP32 share a ground - without it the signal levels float.
- **32-bit slots, BCLK = 64 x Fs; the data in them is 16-bit.** A board with
  its own crystal expects a 32-bit word: picked as "PCM5102", with the narrow
  slots (BCLK = 32 x Fs), it rasps.
- The ESP32-S3's I2S levels are 3.3 V. If the board's inputs are 5 V parts, the
  three signals need a level shifter.
- DSD512 and 32-bit / 384 kHz are the board's own abilities; jRadio only sends
  16-bit PCM over I2S, as with the PCM5102. The gain is the board's analogue
  section and its output.
- **I2C is optional.** Most boards bring out only the I2S pins, and nothing
  more is needed. If wires have been run from the chip's own SDA and SCL, put
  them on the I2C0 bus - the tuner's and the clock's pins (`i2c0_sda`,
  `i2c0_scl`), pulled up to 3.3 V. The firmware finds the chip at 0x48 or 0x49
  (the ADDR pin) by itself and silences it with its own soft mute while the
  sound goes to a Bluetooth speaker or to S/PDIF; the log says "ES9038Q2M on
  I2C". Nothing else in the chip is changed - neither the volume nor the
  filter. If the board already has a microcontroller of its own on those
  pins, do not wire them to the ESP32: two masters on one bus get in each
  other's way.

### S/PDIF out

A digital output to a receiver or an external DAC, over one wire: coaxial or
optical. No extra chip: the S3 makes the signal itself, on a free pin - but
not GPIO 0. The coaxial divider pulls the pin to ground, and GPIO 0 at ground
at power-on puts the S3 into download mode: the radio does not start. The
configurator will not take that pin.

```c
#define AUDIO_SPDIF_GPIO 1
```

In the configurator it is the "S/PDIF out" field of the DAC. GPIO 1
is the microSD's CS by default: without a card it is free to take, with one
pick another free pin.

**Coaxial.** To the RCA socket through a divider and a capacitor: the pin's 3.3 V becomes
about 0.5 V across a 75 ohm load, which the input expects, and no DC reaches
the receiver.

| From | Through | To |
|---|---|---|
| the S3 pin | 220 ohm | the divider's node |
| the divider's node | 100 ohm | GND |
| the divider's node | 100 nF | the RCA's centre pin |
| GND | - | the RCA's shell |

**Optical.** A 3.3 V Toslink transmitter (a TOTX177, say, or a module with
one): 3.3 V and GND, its data input straight on the pin, no divider. Only the
coaxial one has been tried on the bench.

It is turned on in the settings, in the Sound group: "Sound over S/PDIF", on
the device and on the web. The row is there only with the pin set. It switches
live, and the track plays on.

- **One output plays.** While the sound is on S/PDIF, the DAC and the
  amplifier are muted. On the player screen an optical-socket mark stands
  beside the volume speaker, the two of them orange-red - as the blue
  Bluetooth mark does while a speaker has the sound. With a Bluetooth speaker
  connected the sound goes to it, and the mark is its.
- **No DAC at all is fine.** In the configurator the DAC is "none, S/PDIF
  only" (`AUDIO_DAC DAC_NONE` in `board_options.h`): the sound always goes to
  S/PDIF, and the settings have no switch. BCLK and LRCK are still needed with
  a tuner over I2S or the Bluetooth module, which run on that bus. Bluetooth
  without a DAC needs the "DIN from the module" wire.
- **Volume, tone, loudness and auto level all work** - what goes out is the
  processed sound. To give a receiver the full level and set the volume on it,
  put the radio's volume at the top.
- **Recordings above 48 kHz go out at half or a quarter of their rate**
  (96 -> 48, 192 -> 48 kHz), through a filter. The S3 has no audio PLL, its
  clock divider makes the edges jitter, and at 96 kHz the receiver does not
  lock.
- **FM and Bluetooth.** FM with sound over I2S and Bluetooth through the S3 go
  to S/PDIF. Bluetooth without the "DIN from the module" wire plays through the
  DAC. While a Bluetooth speaker is connected, the sound is its.
- **On pause the line carries silence, not nothing:** the receiver keeps its
  lock, and a track's start after a pause is not eaten.
- An external DAC may play quieter than the PCM5102: that one gives 2.1 V,
  cheap boxes about 1 V. That is the analogue side; the digital level is full.

### Powering the periphery down in sleep

The optional `PERIPHERAL_POWER_GPIO` pin (38 and 39 are free) drives a
switch that feeds everything outside the module: the panel, the DAC, the card,
the Bluetooth module, USB. `PERIPHERAL_POWER_ON_LEVEL` is the level that
opens the switch (1 for a load switch, 0 for a P-channel MOSFET in the
positive rail). In deep sleep the firmware closes the switch and holds it
closed; without this line only the chip sleeps, while the backlight and the
DAC keep drawing.

GPIO 47 and 48 will not do for the switch: they are powered from VDD_SPI, the
module's memory supply, which deep sleep switches off. The pin floats, nothing
can hold it, and the periphery stays powered. The Hardware editor refuses it.

The switch must carry the whole periphery with margin: the panel with its
backlight and the Bluetooth module draw noticeably more at their peaks than on
average.

Pull the switch's control input to "closed" with a 10-100 kOhm resistor (for
a P-MOSFET in the positive rail the gate to the positive rail, for a load
switch EN to ground). For the first fraction of a second after power comes on
nothing drives the S3's pin, and without the resistor the periphery switches
on for a moment. This matters most with
[SmartStart](usage.en.md#smartstart-after-a-power-cut), when the switch feeds
an amplifier. Where you can, pull the backlight pin to ground as well:
otherwise it flashes briefly when power comes on.

## The IR receiver: the remote

Any three-pin 38 kHz receiver gives a full remote control - how to use it is in
[The remote control](usage.en.md#the-remote-control):

```c
#define IR_RECEIVER_GPIO 4
```

Any pin will do, but for the remote to **wake** the device from deep sleep the
receiver must be on GPIO 0-21 and be fed from the board's permanent 3.3 V, not
from the peripheral rail that sleep switches off. It draws a fraction of a
milliamp. Without this line there is no remote - no web page, no receiver
task.

## Bluetooth: the jradio-bt module

The ESP32-S3 has no Bluetooth Classic, and A2DP is a Classic profile. So
Bluetooth is done by a second module - an ordinary ESP32-WROOM-32 running
[jradio-bt](https://github.com/jmper-ha/jradio-bt). It sits on the same I2S
bus as the DAC and is driven over UART. Three lines enable it:

```c
#define BLUETOOTH BLUETOOTH_JRADIO_BT
#define BT_UART_TX_GPIO 13
#define BT_UART_RX_GPIO 14
```

| S3 (jRadio) | WROOM (jradio-bt) | What |
|---|---|---|
| GPIO 13 | GPIO 16 (RX) | UART 921600 8N1 |
| GPIO 14 | GPIO 17 (TX) | |
| GPIO 18 (BCLK) | GPIO 26 | the shared I2S bus, through 33-47 Ω on each side |
| GPIO 17 (LRCK) | GPIO 25 | |
| GPIO 16 (DOUT) | GPIO 22 | the same wire also goes to the DAC's DIN |
| GND | GND | |

![Wiring the jradio-bt module (ESP32-WROOM-32) to the ESP32-S3 and the PCM5102 DAC](BT_module_connect.png)

On an **ESP32-WROVER** module pins 16 and 17 belong to the PSRAM, and its
firmware runs the UART on others: S3 GPIO 13 to WROVER GPIO 33 (RX), S3 GPIO 14
to WROVER GPIO 32 (TX). The [module's flasher
page](https://jmper-ha.github.io/jradio-bt/) has a WROOM/WROVER switch for it.
The I2S bus is the same.

The resistors on the I2S lines are needed: when the bus master changes (the
S3 or the module), both sides can be outputs for an instant. The Bluetooth
item is on the menu whenever the board describes the module. If the module
does not answer over UART (disconnected, being reflashed, TX and RX swapped),
selecting it says "Bluetooth module not answering".

For the built-in DAC to stay silent while the sound goes to a Bluetooth
speaker, wire its XSMT pin to a free GPIO:

```c
#define AUDIO_DAC_MUTE_GPIO 15
```

On the purple PCM5102 modules this is the XMT pad, pulled to 3.3 V by a jumper
- cut the jumper and connect the pad to the GPIO (1 kΩ in series is fine).
Without this line the DAC simply always plays.

XSMT is needed with the "Sound through the S3" wire below as well: the speaker
gets its sound from the same data line as the DAC, and this pin is the only way
to silence the DAC. If GPIO 15 goes to the data from the module, move XSMT to
another pin - one pin cannot do both. GPIO 0 will do: XSMT through 1 kΩ and
with no pull-down, or the board starts in its flashing mode at power-on.

### Sound through the S3

One more wire, and the S3 always runs the bus while the phone's sound passes
through it like any other source. Tone and automatic level start working on
Bluetooth, and with the SSM3582 so does the sound itself. It takes module
firmware with protocol 2.

| S3 (jRadio) | WROOM (jradio-bt) | What |
|---|---|---|
| any free pin, for example GPIO 15 | GPIO 23 | data from the module, through 33-47 Ω |

```c
#define BT_I2S_DIN_GPIO 15
```

In the configurator this is the "DIN from the module" field. UART, BCLK and LRCK
stay. With it, the module's GPIO 22 wire is needed only to send to a Bluetooth
speaker: the module takes the radio's sound from that line. Without a speaker it
can be left off. Without
this line everything works as before: the module runs the bus and feeds the DAC
itself. With the pin set and old module firmware, Bluetooth does not open and the
screen asks for an update. With the SSM3582 the same message appears when sending
to a speaker: old firmware cannot read its bus.

## FM radio: the RDA5807 tuner

The tuner is controlled over I2C (address 0x11), so it needs a pair of pins of
its own: SPI3 leaves none free. With a tuner fitted the menu and the web page
offer an "FM radio" source: the frequency in large digits, the station's name
and radiotext from RDS, presets, a scan of the band and a picture for every
preset.

![Connecting the RDA5807FP to the ESP32-S3 and the PCM5102 DAC](RDA5807FP_connections.png)

Two variants of the chip, and the difference is the sound:

- The **RDA5807FP** (SOP16) sends its sound over an I2S bus. It is a slave on
  the same BCLK and LRCK as the DAC, and the data reaches the S3 on a pin of
  its own, DIN. The sound then goes the way every source's does: the volume
  knob, the VU meter and the log work as usual.
- The **RDA5807M** (the ordinary module) has no I2S on its pins, only an
  analogue output. The I2S lines are then left out, and the sound is taken
  from the module's output to an amplifier input; the knob sets the chip's
  own volume, in 16 steps.

```c
#define FM_TUNER FM_TUNER_RDA5807
#define FM_I2C_PERIPHERAL 0
#define FM_I2C_SDA_GPIO 8
#define FM_I2C_SCL_GPIO 3
// RDA5807FP only: the sound over I2S0, and the DIN pin - any free one
#define FM_I2S_PERIPHERAL 0
#define I2S_DIN_GPIO 39
```

| S3 (jRadio) | RDA5807FP | What |
|---|---|---|
| GPIO 8 | 8 (SDA) | I2C, a 4.7 kΩ pull-up to 3V3 |
| GPIO 3 | 7 (SCLK) | I2C, a 4.7 kΩ pull-up to 3V3 |
| GPIO 18 (BCLK) | 15 (GPIO3) | the clocks shared with the DAC |
| GPIO 17 (LRCK) | 1 (GPIO1) | the clocks shared with the DAC |
| a free GPIO (39 on the drawing) | 16 (GPIO2) | the tuner's data into the S3 (DIN); the pin is yours to choose |
| 3V3 | 10 (VDD) | 100 nF and 10 µF to ground next to the pin are advised (not on the drawing) |
| GND | 2, 3, 5, 6, 11, 14 | |
| | 4 (FMIN) | the aerial, for example a wire about 75 cm long |
| | 9 (RCLK) | a 32.768 kHz crystal to ground |

Pins 12 and 13 (ROUT, LOUT) are unused with digital sound. Any free pin will do
for DIN, and the choice is yours: it is 39 on the drawing, but 39 is also the
amplifier's pin by default (`AUDIO_AMP_GPIO`), and if the amplifier is fitted
too, DIN goes on another. In the wiring editor the
tuner's pins are chosen in its card; until they are, the check asks for them. The pull-ups on SDA and SCL are required. RDS is
sensitive to reception: on a weak signal a station's name may not come
together while the sound plays fine, and an aerial kept away from the board's
wires helps.

### The RDA5807M through a PCM1808 ADC

The RDA5807M (the ordinary module) has no I2S, only an analogue output. Its
sound can still go the way every source's does, by way of a PCM1808 ADC on the
same I2S0 bus: the volume knob, the VU meter and the pass to the DAC work as
they do for the RDA5807FP. The ADC is a slave of the DAC's clocks, sends its
samples into the S3 on the same DIN pin, and asks for a master clock of 256 x
fs on its SCKI pin, which the S3 puts out itself.

```c
#define FM_TUNER FM_TUNER_RDA5807
#define FM_I2C_PERIPHERAL 0
#define FM_I2C_SDA_GPIO 8
#define FM_I2C_SCL_GPIO 3
#define AUDIO_ADC AUDIO_ADC_PCM1808
#define I2S_DIN_GPIO 39
#define I2S_MCLK_GPIO 38
```

Instead of the I2S lines of the RDA5807FP, not with them: both want the one DIN
line. In the wiring editor it is all in one card, "FM tuner": the chip first
(RDA5807FP or RDA5807M). The FP's sound is always I2S and there is nothing to
choose: only the DIN pin appears. The M has a choice of sound - "Analogue
output" or "Through a PCM1808 ADC"; with the ADC an MCLK pin joins DIN.

![Connecting the RDA5807M through a PCM1808 to the ESP32-S3 and the PCM5102 DAC](PCM1808_connections.png)

| S3 (jRadio) | PCM1808 | What |
|---|---|---|
| GPIO 18 (BCLK) | BCK | the clocks shared with the DAC |
| GPIO 17 (LRCK) | LRCK | the clocks shared with the DAC |
| a free GPIO (39 on the drawing) | DOUT | the ADC's data into the S3; the pin is yours to choose (see the DIN note above) |
| a free GPIO (38 on the drawing) | SCKI | the master clock through 150 Ω; the pin is yours to choose |
| 3V3, GND | power | |
| GND | FMT, MD0, MD1 | I2S format, slave mode (256 x fs) |
| | LIN, RIN | the tuner's sound, see below |

From the RDA5807M take LOUT and ROUT (marked L and R on the module) and the
ground. **Put a capacitor in series in each channel**, 1-10 µF, plus towards
the tuner: the RDA5807M's output carries a DC offset, and the ADC's input has to
be AC-coupled. Many ready-made PCM1808 modules have the capacitors already; a
bare RDA5807M has none.

The master clock, 11.3 MHz at 44.1 kHz, has harmonics right in the FM band (the
8th at 90.3 MHz, the 9th at 101.6 MHz), and they sound exactly when it is
needed - while FM is received. So the wire to SCKI is best short, with a
100-220 Ω resistor in it (150 on the drawing) next to the S3: the resistor
softens the edges, and the high harmonics get weaker. While anything other than
FM plays, the ADC needs no clock, and the firmware turns it off. The tuner's
volume for this variant is 15 (the maximum), and the level is set by ear.

## Real-time clock: DS3231 or DS1307

Without one, after a power cut the radio does not know the time until a time
server answers, and the alarm switches Wi-Fi on ten minutes before the ring to
correct its clock. With one the time is there at power-up, network or not, and
the alarm's quiet wake needs no Wi-Fi. The time is read from the chip at boot
and written to it after every time-server answer (the chip holds UTC, so the
time zone never touches it).

The clock sits on the FM tuner's I2C0, on the same two pins - tuner or not:

```c
#define RTC_CHIP RTC_CHIP_DS3231      // or RTC_CHIP_DS1307
#define RTC_I2C_PERIPHERAL 0
#define FM_I2C_SDA_GPIO 8
#define FM_I2C_SCL_GPIO 3
```

In the hardware editor it is the "Real-time clock" card. Both chips answer at
0x68, so a board has one of them.

- **DS3231** runs on 3.3 V - power it so: the module's pull-ups go to its supply,
  and the S3's pins do not take 5 V. Its own temperature-compensated crystal
  drifts seconds a month. The module's pull-ups beside the tuner bus's own
  (4.7 k) come to about 2.2 k, which is fine.
- **DS1307** needs 5 V: below about 4.5 V it goes to its battery and drops
  I2C. Then take its module's pull-ups off and keep 3.3 V ones - it reads them
  fine. An external crystal, it drifts more.
- **The cell.** Many modules carry a charging circuit for a LIR cell (a
  resistor and a diode by the holder). With a plain CR cell it must come off.
  If the log says "DS3231 lost the time" after a power cut, the cell is flat.

## Second encoder

One more rotary encoder with a push button, on any three free pins. With it
the first stays the sound (volume, pause, the way to the home screen), and
the lists, scrubbing and tuning FM by hand go to the second - which does
what is in [How to use it](usage.en.md#two-encoders). Without it everything
works as before, on the one.

In the "Hardware" editor it is the "Second encoder" block: "Right (A)",
"Left (B)" and "Push"; all three are needed. In `board_options.h`:

```c
#define ENCODER2_RIGHT_GPIO 4
#define ENCODER2_LEFT_GPIO 8
#define ENCODER2_BUTTON_GPIO 14
```

The pull-ups are internal, as for the first: the encoder's common pin and the
button's other pin go to ground. If it turns the wrong way, swap A and B. The
boot log has a line `second encoder L=.. R=.. button=..`.

## Light sensor: BH1750

For auto brightness: the screen follows the light in the room, from 5% in the
dark to 100% in bright light (1000 lx and up). It is switched on by "Auto
brightness" in the web settings, under the brightness slider; the switch is
there only when the sensor is in the hardware description. While auto
brightness is on, the brightness is not changed by the encoder or on the web
page - it is only shown there - and the screensaver is lit at the screen's
level, with no idle brightness of its own.

The sensor sits on the tuner's and the clock's I2C0, on the same two pins:

```c
#define LIGHT_SENSOR LIGHT_SENSOR_BH1750
#define LIGHT_SENSOR_I2C_ADDRESS 0x23  // 0x5C with ADDR high
#define FM_I2C_SDA_GPIO 8
#define FM_I2C_SCL_GPIO 3
```

In the hardware editor it is the "Light sensor" card. The module's ADDR pin
sets the address: low or open is 0x23, high is 0x5C. It clashes with none of
the tuner (0x10/0x11), the clock (0x68) or the touch panel (0x38).

- **3.3 V supply**, as for the clock: the module's pull-ups go to its supply.
- **Point the sensor's window** out into the room, away from the backlight:
  it would take the screen's own light for the room's.
- A hand passing over the sensor does not change the brightness; covered for
  longer, the screen dims smoothly within a couple of seconds.
- If the sensor does not answer, the log says `BH1750 at 0x23 does not
  answer` and the brightness stays where it was; once it answers, `BH1750
  answers again`.

## Touch panel: FT6336U

It sits on the 3.5" 480x320 module itself and comes out on its header: on the
ST7796S module, where it has been tried in landscape and in portrait, and on
some ILI9488 modules. The firmware maps a touch by the display's size and
rotation, so either works, and Hardware offers the panel with both. The
resistive touch (XPT2046) that ILI9488 modules carry more often is not
supported. It shares I2C0 with the tuner and the clock, on the same two
pins.

```c
#define TOUCH_CHIP TOUCH_CHIP_FT6336U
#define TOUCH_I2C_PERIPHERAL 0
#define FM_I2C_SDA_GPIO 8
#define FM_I2C_SCL_GPIO 3
#define TOUCH_INT_GPIO 38             // CTP_INT, optional
```

Without `TOUCH_INT_GPIO` the panel is polled over the bus. With it, while nobody
is touching the screen the bus is left alone and the firmware only looks at the
pin.

The module's `CTP_RST` goes to 3.3 V. It is the touch chip's active-low reset,
and the firmware does not drive it. Some modules pull it up on the board and
work with it left open; on others it floats, the touch chip does not answer,
and the log says `no FT6336U on SDA … / SCL …`.

## Ethernet: the W5500 module

A network cable beside the Wi-Fi, through a W5500 module (the blue "W5500
Lite" boards, WIZ850io clones). The cable gets an address of its own by
DHCP. While the cable has an address the Wi-Fi is off, and the status strip
shows a network mark in place of the Wi-Fi bars; pull the cable and the
Wi-Fi comes back and connects by itself, and whatever was playing goes on
from where it was. The module
sits on SPI3 with the microSD card - the same SCK, MOSI and MISO - with a CS
of its own. Without a card the bus is the same, and its pins are named the
same way.

```c
#define ETH_W5500_CS_GPIO 14
#define ETH_W5500_INT_GPIO 15         // INT, optional
#define ETH_W5500_RST_GPIO 13         // RST, optional
#define SDC_SCK_GPIO 41               // SPI3: the card's three pins
#define SDC_MISO_GPIO 40
#define SDC_MOSI_GPIO 42
```

In the configurator it is the "Ethernet (W5500)" section. Without INT the
firmware polls the chip every 10 ms. RST is pulled up on the modules, and
without it the chip is reset by a command over the bus. It can also go to
the S3 module's RST (EN), like the display's - "The module's RST" in the
configurator, `ETH_W5500_RST_TO_EN 1` in `board_options.h`: the chip then
restarts with the S3 on power-up and on the button, with no GPIO spent.

Power it from a 3.3 V that holds under load: with the link up the chip
takes up to 150 mA. Better not from the board's 3V3 pin when the board
itself runs off a weak USB port: on the bench, with 4.4 V at the input, the
3V3 sagged, the board went into reboots and the chip read as missing
(`W5500 version mismatched, expected 0x04, got 0x00` in the log). When the
chip does not answer the firmware starts without the cable, and the card on
the same bus works as usual.

## The Guition JC3248W535 board

### In the flasher

On the "Hardware" page, choose "Guition JC3248W535" under "Board" (in place
of "ESP32-S3 (DevKitC-1)") and the description fills in with what is soldered
on the board: the display (lying down or standing up - that choice stays) on
QSPI 47, 21, 48, 40, 39 with CS 45, TE 38 and the backlight on 1; the touch
panel on I2C 4/8 with its INT on 3; the NS4168 amplifier on I2S 42/2/41 with
the mono mix; the SD card on 10-13; the battery divider on 5. What is
soldered is grey and does not change.
Beside the module's picture a "Board connectors" card appears: P1-P4 as the
board comes, by its schematic, with what is on their pins now. It is a
reference: the pins are still picked on the module, so a board with its
connectors rewired or new ones added is described all the same.

The board has no encoder, buttons or the rest - they are off, and the touch
panel drives the menus. In the plain mode the lists offer only the free
connector pins: 6, 7, 9, 14-18 and 46 - for an encoder, buttons, an infrared
receiver. A Bluetooth module goes on P3/P4 in the plain mode: UART TX on 17,
RX on 18; without the module 17 and 18 are free. The board brings no I2C out
(its bus is the touch panel's, inside), so the FM tuner, the clock and the
SSM3582 are there in the expert mode only - once P4 is rewired onto 4/8.

Another DAC can be chosen in the plain mode: the NS4168 stays on its pins
and the new DAC goes on free ones; choosing the NS4168 again brings its pins
back.

A USB drive on this board is for the expert mode too, with a catch. The one
USB-C is the chip's own USB, which carries flashing, the log and the Wi-Fi
setup over Improv. A drive takes it over: the log and Improv are left on the
USB-UART at connector P1 only (GPIO 43/44; P1 has no EN or IO0), and flashing
over the USB-C is by hand - hold BOOT and press RST - or over the network.
The USB-C gives the drive no power: by the schematic VBUS feeds the board
through diode D1 and is not fed from it, so an OTG cable with its own power
is needed.

"Expert mode" on the board's card opens up what is soldered but can come
off: the SD card can be switched off and 10-13 are free, the battery
divider's GPIO 5, the Bluetooth module's UART pins. While the card is on it
is on 10-13, and the NS4168 on 42/2/41, in either mode. A row that differs from the board is marked with
an asterisk; a description with such changes opens in the expert mode.

### Clicks from the on-board amplifier

The NS4168 amplifier on this board clicks and crackles now and then: once in
a few minutes, on any source and under any firmware (FusionEdge does it too).
Quieter at a low volume, none at zero; another power supply or speaker does
not help. No firmware can fix it - it is one resistor.

The NS4168's pin 1 (CTRL) picks the stereo channel it plays: 0.9-1.15 V is
the left, 1.5 V up to the supply the right, the level between them is
undefined, and short pulses on it are read as commands. On the board CTRL
goes to 5 V (VOUT-BAT) through R23, 1 MOhm, with no capacitor, and sits at
1.1 V - 50 mV from the threshold. Supply ripple and pickup push it across,
and the amplifier trips for a moment. A finger on pin 1 makes the speaker
crackle without a pause.

The cure is to move CTRL to the right channel, well clear of the thresholds,
either way:

- **100 kOhm across R23** (pin 1 to the same 5 V line) - the pin then reads
  about 4.4 V; tried, and the clicks were gone;
- or **10 kOhm from pin 1 to 3.3 V** - what a user did in a
  [Home Assistant thread](https://community.home-assistant.io/t/guition-3-5-320x480-jc3248w535en-lcd-dev-board-working-example/774022),
  where it cured a very quiet sound.

After the change pins 1 and 7 should read over 2.5 V. It is safe: CTRL takes
up to the amplifier's own supply. The amplifier is mono, and after the change
it plays the right stereo channel, so the firmware mixes the two down and
sends (L+R)/2 on both: the whole recording is heard, not its right half. In
the flasher it is "Plays one channel (mix to mono)" on the DAC's card, switched
on by itself when the JC3248W535 board is chosen; in `board_options.h`,
`#define AUDIO_DAC_MONO 1`. S/PDIF stays stereo.

NS4168 pins (ESOP-8, top view): 1 CTRL, 2 LRCLK, 3 BCLK, 4 SDATA, 5 VoN,
6 VDD, 7 GND, 8 VoP.

One click at power-on remains - it was there before the change.

## The LCDwiki ES3C28P and ES3N28P boards

A 2.8" ESP32-S3 N16R8 board: an ILI9341V IPS 320x240 display, an FT6336G
touch chip, an ES8311 codec with an FM8002E speaker amplifier, and a microSD
slot. The ES3N28P is the same board without the touch chip. They have no
firmware of their own - it is the usual ILI9341 build, and what is soldered
comes from the board description.

### In the flasher

On the "Hardware" page, choose "LCDwiki ES3C28P" under "Board" and the
description fills in with what is soldered on the board: the display (lying
down or standing up - that choice stays) with CS 10, D/C 46 and the
backlight on 45; the touch chip and the codec on I2C 16/15, the touch INT on
17; the codec on I2S 5/7/8 with its master clock (MCLK) on 4; the amplifier
enabled low on 1; the SD card's slot in SPI mode - CLK 38, CMD 40, DAT0 39,
DAT3 47. What is soldered is grey and does not change. The board is told
apart by the display's soldered pins (CS 10, D/C 46, backlight 45), and the
ES3C28P from the ES3N28P by the touch chip, so a saved description opens
again as the same board.

For the ES3N28P choose "LCDwiki ES3N28P": the same, without the touch chip.
Nothing drives it until an encoder is wired - the flasher asks for its
pins, for instance 21, 14 and 3 on the expansion socket.

The board has no encoder or buttons - the touch panel drives the menus. In
the plain mode only the expansion socket's four pins are free: 21, 14, 3 and
2 (left to right, components up and the sockets on top; it has no supply
pins) - for an encoder, buttons, an infrared receiver. A DS3231/DS1307 clock
can go on the I2C socket (SDA 16, SCL 15, GND, 3.3 V) beside the touch chip
and the codec. There is no FM tuner or Bluetooth module on this board: the
I2S bus goes to the codec alone and is not brought out.

A DAC or amplifier of one's own can take the codec's place: a PCM5102
or ES9038Q2M on three of the expansion socket's pins (BCLK, LRCK,
DIN), an SSM3582 on the I2C socket as well, at any address but 0x18 - the
codec's, which stays on the bus. Choose it under "DAC" and assign the pins.
The board's codec and speaker amplifier are then unused, and the amplifier's
switch is freed - for one's own amplifier, if it has an enable input. With
only four pins in the plain mode, a DAC of one's own beside an encoder
(the ES3N28P) fits only in the expert mode, on the card slot's lines.

"Expert mode" opens up what takes soldering or the USB-C:

- a USB drive on the USB-C. It is the chip's own USB, carrying flashing, the
  log and Improv; with a drive the log and Improv are left on the UART
  socket (GPIO 43/44) through an external USB-UART, and flashing over the
  USB-C is by hand - hold BOOT and press RESET - or over the network.
  Whether the board gives the drive 5 V is not checked: an OTG cable with
  its own power may be needed;
- a W5500 on the card's SPI with a CS of its own;
- the SD card switched off: 38-41, 47 and 48 become free. Those lines are on
  no socket - the wires to them are soldered to the slot's contacts.

The codec is set up at boot: a slave on the I2S, 16 bits, the DAC at 0 dB -
the volume, the tone and the automatic level control stay the firmware's,
as on any other DAC. The board's microphone is not used.

## What the home screen shows

The home screen shows exactly what is on the board and enabled in the build:

- **hardware** - by the wiring: a USB or microSD block in `board_options.h`
  means a source;
- **features** - by the `YANDEX_MUSIC` and `DLNA` lines.

Internet radio and Settings are always there. If nothing but those two is left
in a build, the home screen is not shown at all: the device boots straight
into the station list, and a long press of the encoder switches between the
list and the settings.
