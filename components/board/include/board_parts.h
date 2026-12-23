#pragma once

/* Catalogue of the external parts this firmware has drivers for, and the
 * vocabulary board_options.h uses to select them.
 *
 * board_options.h picks one of each with a single line; the matching profile
 * header then supplies everything that follows from that choice. Keeping the
 * identifiers here rather than in board_options.h means a typo in a selection
 * is an unknown name and fails, instead of quietly evaluating to 0 in the
 * preprocessor the way an undefined identifier would.
 *
 * A part number carries the variant that changes the driver's behaviour - the
 * ILI9341 exists in panels of different resolutions, and the resolution is not
 * something the board wiring can tell us.
 */

#define DISPLAY_NONE 0
/* ILI9341 controller over SPI, in the two ways this firmware can drive it.
 *
 * The same module both times - the resolution written into the name is the
 * panel as the firmware addresses it, not two different parts. Which way up it
 * is mounted decides the layout of all six screens, and like the resolution it
 * is not something the wiring can tell us, so it belongs in the part number
 * for the same reason the resolution already did.
 *
 * A build option and deliberately not a setting: every screen's geometry is
 * compiled for one shape, and a box is mounted one way round once. See
 * board_display_profile.h for everything the choice decides. */
#define DISPLAY_ILI9341_320_240 1
#define DISPLAY_ILI9341_240_320 2
/* ST7789 controller over SPI, the same two ways. Read as one part with two
 * orientations, exactly like the pair above.
 *
 * Not yet seen on a panel: display/st7789.h has the constants the datasheet
 * and the usual wiring of these modules give, and says which of them can only
 * be settled by looking at the screen. The driver itself is ESP-IDF's own -
 * esp_lcd carries ST7789 in the box, unlike the ILI9341, which arrives as a
 * managed component. */
#define DISPLAY_ST7789_320_240 3
#define DISPLAY_ST7789_240_320 4
/* ST7789 controller on the 1.9" 320x170 module - the same controller, the
 * same wiring, and a third of the glass missing: the controller's memory is
 * 240 columns and the panel shows the middle 170 of them, so the driver
 * addresses the picture 35 columns in. Landscape only; nobody has mounted one
 * on end, and the layout a screen this short needs was drawn for lying
 * down. The number is out of sequence with its two siblings because it was
 * added after the two 480x320 parts. */
#define DISPLAY_ST7789_320_170 9
/* NV3007 controller on a 142x428 bar module, lying down: 428 wide, 142 tall.
 * The controller's memory is 168 columns and the glass shows 142 of them, so
 * like the 320x170 module the picture is addressed a few columns in. Its
 * register set is not Sitronix's: the vendor block behind the 0xFF/0xA5 unlock
 * is the panel maker's, taken from LVGL's driver. Landscape only. */
#define DISPLAY_NV3007_428_142 10
/* ILI9488 controller over SPI, on the 480x320 panel. Read the same way as the
 * pairs above - one part, two orientations - with one difference that is not
 * cosmetic: this controller cannot be driven at 16 bits per pixel over SPI at
 * all. Three bytes go down the wire for every pixel, which is why its profile
 * carries TFT_PIXEL_WIRE_BYTES and why an ILI9341 driver cannot be pointed at
 * it however similar the wiring looks.
 *
 * Measured on the panel 2026-09-04: 320x480 native, BGR, no inversion, 20 MHz.
 * The 480x320 name is the one this board uses - the module is mounted lying
 * down, which the probe established by drawing a pattern and being told which
 * corner each colour landed in. */
#define DISPLAY_ILI9488_480_320 5
#define DISPLAY_ILI9488_320_480 6
/* ST7796S controller, on the same 480x320 module footprint as the ILI9488 -
 * one part, two orientations, read like the pairs above.
 *
 * Fitted in place of the ILI9488 on 2026-09-11 and it came up on the ILI9488's
 * own firmware: same glass size, and both controllers answer the standard MIPI
 * DCS commands a picture needs. That makes it a drop-in and not a driver.
 * Driven by its own because this one takes 16-bit colour over SPI, where the
 * ILI9488 takes only 18 - two bytes a pixel instead of three, and no conversion
 * buffer in internal SRAM. See display/st7796s.h for the arithmetic.
 *
 * The 480x320 name is the one this board uses: the module is mounted lying
 * down, in the same enclosure and the same way round as the panel it
 * replaced. */
#define DISPLAY_ST7796S_480_320 7
#define DISPLAY_ST7796S_320_480 8
/* AXS15231B controller over QSPI, the 3.5" 320x480 glass of the Guition
 * JC3248W535 board, lying down. Not a module on our wires but a whole board
 * with the S3 behind the glass, so its pins are the board's and sit in the
 * profile. The controller takes no row address in QSPI mode and will not turn
 * a 480-column picture (datasheet V0.5, p.7 item 13), so the firmware keeps
 * the frame itself and sends it whole: see display/axs15231b.h. */
#define DISPLAY_AXS15231B_480_320 11
// The same board standing up: the glass's own 320x480, with no turn to make.
#define DISPLAY_AXS15231B_320_480 12
/* Its five bus lines are the board's tracks, not a wiring choice: here, so
 * the profile drives them and the board check counts them as taken. Data
 * line order as the board's ESPHome configs give it. */
#define AXS15231B_QSPI_SCLK_GPIO 47
#define AXS15231B_QSPI_D0_GPIO 21
#define AXS15231B_QSPI_D1_GPIO 48
#define AXS15231B_QSPI_D2_GPIO 40
#define AXS15231B_QSPI_D3_GPIO 39
/* Soldered to the S3 as well though the firmware does not read it: the
 * glass's tearing line. The board check counts it as taken. (The touch
 * chip's interrupt is on 3, which board.csv names as touch_int.) */
#define AXS15231B_TE_GPIO 38

#define DAC_NONE 0
/* PCM5102 / PCM5102A I2S stereo DAC, no MCLK input, line level out. */
#define DAC_PCM5102 1
/* UDA1334A I2S stereo DAC, no MCLK input, line level out. Same three wires
 * and the same fixed format as the PCM5102; the module has to be strapped for
 * Philips I2S rather than the LSB-justified mode some breakouts default to.
 * What differs is the stop: this chip does not mute itself when the clock
 * stops under it, so the firmware decays the output first - see
 * AUDIO_DAC_STOP_DECAY in board_audio_format.h. */
#define DAC_UDA1334A 2
/* SSM3582 class-D stereo amplifier with an I2S input: the DAC and the speaker
 * amplifier in one chip. Same three I2S wires, but it takes no 32 x Fs bit
 * clock (its datasheet, table 13), so its slots are 32 bits wide - 64 x Fs -
 * and it does nothing until it is set up over I2C0: the format, the rate
 * band, the analogue gain, its own power-down for the mute. The volume stays
 * the samples', as for the other DACs. Selected at run time from board.csv;
 * see board_ssm3582.c. */
#define DAC_SSM3582 3
/* ES9038Q2M I2S decoder board: four wires - DATA, FSCLK (LRCK), BCLK and GND.
 * It clocks itself and needs no MCLK from the S3. As with the SSM3582 its slots
 * are 32 bits wide (64 x Fs); unlike it there is no I2C setup. Picked at run
 * time from board.csv. The chip's 32-bit and DSD modes stay the board's own -
 * jRadio only sends 16-bit PCM in those slots. */
#define DAC_ES9038Q2M 4
/* NS4168 class-D mono amplifier with an I2S input, the JC3248W535's speaker
 * amplifier. The PCM5102's wires and format, no MCLK and no setup; it plays
 * one channel of the two, chosen by its CTRL pin, so its boards want
 * AUDIO_DAC_MONO. Named for the log and the flasher rather than different. */
#define DAC_NS4168 5
/* ES8311 codec, the ES3C28P's: a DAC (and an ADC, unused) that does nothing
 * until it is set up over I2C0, and that runs off a master clock of 256 x Fs
 * on its MCLK pin - I2S_MCLK_GPIO, sent whenever the sound is. 16-bit slots
 * as the PCM5102's; the speaker amplifier behind it is AUDIO_AMP_GPIO.
 * Picked at run time from board.csv; see board_es8311.c. */
#define DAC_ES8311 6

#define FM_TUNER_NONE 0
/* RDA5807 receiver: FM band, I2C control (components/fm_tuner). The M module
 * has a line-level output of its own, which is all it has; the FP adds an I2S
 * output. Either one's sound reaches the S3 over I2S0's input line - the FP
 * directly, the M through an ADC (AUDIO_ADC_PCM1808) - and plays through the
 * DAC like any source. */
#define FM_TUNER_RDA5807 1

#define RTC_CHIP_NONE 0
/* Real-time clocks on I2C0, both at address 0x68, both keeping the time with
 * a coin cell while the board is off - so a radio that powers up with no
 * network has the time anyway, and the alarm's quiet wake needs no Wi-Fi to
 * correct the night's drift. The DS3231 has a temperature-compensated crystal
 * of its own (a couple of seconds a month); the DS1307 runs on an external
 * 32 kHz crystal and drifts more, and is a 5 V part whose I2C wants 3.3 V
 * pull-ups here. See board_rtc.c. */
#define RTC_CHIP_DS3231 1
#define RTC_CHIP_DS1307 2

#define LIGHT_SENSOR_NONE 0
/* An ambient light sensor on I2C0, for the automatic backlight: the BH1750,
 * at 0x23 with its ADDR pin low or open and at 0x5C with it high. See
 * board_light.c. */
#define LIGHT_SENSOR_BH1750 1

#define TOUCH_CHIP_NONE 0
/* FT6336U capacitive touch on I2C0 at 0x38, on the flex of an ST7796S module.
 * See board_touch.c. */
#define TOUCH_CHIP_FT6336U 1
/* The touch half of the AXS15231B display controller, on I2C0 at 0x3B: the
 * JC3248W535's glass. It has no registers to read - a fixed command asks for
 * the report. See touch_chip.h. */
#define TOUCH_CHIP_AXS15231B 2

#define AUDIO_ADC_NONE 0
/* PCM1808 stereo ADC: line-level analogue in, I2S out. A slave of the DAC's
 * clocks, and it wants a master clock of 256 x fs on its SCKI pin, which the
 * S3 brings out of its I2S0 (I2S_MCLK_GPIO). Here it takes the RDA5807M's
 * analogue output into the S3; it could as well take a line input. */
#define AUDIO_ADC_PCM1808 1

#define BLUETOOTH_NONE 0
/* Classic Bluetooth A2DP sink on this chip. Named but unreachable: the
 * ESP32-S3 radio does BLE only, so an audio sink needs a module of its own.
 * Selecting it on an S3 is a mistake worth catching by name rather than by
 * silence. */
#define BLUETOOTH_A2DP_SINK 1
/* That module: jradio-bt, a second ESP32 (classic) on the same I2S bus,
 * taking orders over a UART - see BT_UART_TX_GPIO / BT_UART_RX_GPIO. The
 * host asks it to drive the bus while a phone plays and takes the bus back
 * afterwards; the protocol between them is components/bt_link/jbt_proto.h,
 * the same file on both sides. */
#define BLUETOOTH_JRADIO_BT 2

/* For the options that are not a part but a yes/no: whether a feature is built
 * into this firmware at all. Prefixed rather than plain ON/OFF, which are far
 * too common as identifiers to take over as macros. */
#define FEATURE_OFF 0
#define FEATURE_ON 1
