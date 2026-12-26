#pragma once

#include "board_parts.h"
#include "board_options_guard.h"

/* Which external parts are fitted, and how they are wired.
 *
 * This is the one file to edit when repeating the board, swapping a part or
 * moving one to a different pin. It holds nothing else: everything that
 * *follows* from a choice made here - a panel's resolution, the I2S sample
 * format, DMA sizing - lives in the profile header for that part
 * (board_display_profile.h, board_audio_format.h), because those are
 * properties of the part and of the driver, not decisions about this board.
 *
 * The last section is the one exception to "parts and wiring": the optional
 * features, which are not on the board but are decided the same way and want
 * to be found in the same place. board_features.h turns them into the 0/1
 * everything else tests.
 *
 * Values are plain numbers rather than driver enums so the file also compiles
 * in the host test build, which has no ESP-IDF headers.
 *
 * Board revision 1, ESP32-S3 QFN56, 16 MB flash, 8 MB PSRAM.
 *
 * The names here are unprefixed and so share ESP-IDF's namespace; include
 * this header *after* the driver headers, as every file does.
 * board_options_guard.h says why, and turns a collision into a build error.
 */

/* ======================================================================
 * Display - TFT panel on SPI
 * ====================================================================== */

/* The panel, and with it which way up it is mounted. The choice lays out every
 * screen in the firmware, and it picks the boot splash to match - both are
 * compiled in, so changing this line needs no regeneration.
 *
 * One line, one panel: uncomment the one that is fitted and comment the rest.
 * Each part appears twice because the orientation is part of the selection -
 * _320_240 is the module lying down, _240_320 the same glass stood on end.
 * See board_parts.h for the catalogue and display/<part>.h for what each
 * choice decides. */
/* #define DISPLAY DISPLAY_ILI9341_320_240 */
/* #define DISPLAY DISPLAY_ILI9341_240_320 */
/* #define DISPLAY DISPLAY_ST7789_320_240 */
/* #define DISPLAY DISPLAY_ST7789_240_320 */
/* #define DISPLAY DISPLAY_ILI9488_480_320 */
/* #define DISPLAY DISPLAY_ILI9488_320_480 */
#define DISPLAY DISPLAY_ST7796S_480_320
/* #define DISPLAY DISPLAY_ST7796S_320_480 */
/* The 1.9" module, landscape only - see board_parts.h. */
/* #define DISPLAY DISPLAY_ST7789_320_170 */
/* The 428x142 bar module, landscape only - see board_parts.h. */
/* #define DISPLAY DISPLAY_NV3007_428_142 */

/* SPI peripheral index: 2 selects SPI2, 3 selects SPI3. Mapped to the driver's
 * host enum in board.c, since the numbering of that enum is not the peripheral
 * number. */
#define DISPLAY_SPI_PERIPHERAL 2

#define TFT_CS_GPIO 10
#define TFT_DC_GPIO 47
#define TFT_MOSI_GPIO 11
#define TFT_SCLK_GPIO 12
/* No MISO: the panel is written to and never read back.
 * No RST pin either - the ILI9341 module's reset is tied to the ESP32 reset
 * line, so it costs no GPIO and cannot be driven separately. Most ST7789
 * breakouts instead bring RST out and need it driven: without it the
 * controller comes up initialised only some of the time, which reads as an
 * intermittently dead panel rather than as a missing wire. Wire it and
 * uncomment this line; left out, the driver is told there is none. */
/* #define TFT_RESET_GPIO 4 */

/* ======================================================================
 * Display backlight - PWM on a single pin
 * ====================================================================== */

#define TFT_BACKLIGHT_GPIO 2

/* ======================================================================
 * Controls - rotary encoder with push button, plus four function buttons
 * ====================================================================== */

#define ENCODER_RIGHT_GPIO 5
#define ENCODER_LEFT_GPIO 7
#define ENCODER_BUTTON_GPIO 6
/* 1: three buttons instead of the encoder, on the same three lines - "+" on
 * ENCODER_RIGHT_GPIO, "-" on ENCODER_LEFT_GPIO, OK on ENCODER_BUTTON_GPIO.
 * They do what a turn and a push do; held, + and - repeat, faster the longer
 * they are held. Asked for by users who would rather not fit an encoder. */
#define ENCODER_AS_BUTTONS 0

/* A second encoder, optional. With it the first keeps the volume, the pause
 * on its press and the way home on its hold, and the second takes the rest:
 * its press opens the list, a double press scrubs a file or tunes FM by
 * hand, its hold closes the list. Without it all of that stays on the one.
 * Any three free pins; the pull-ups are internal, as for the first. */
// #define ENCODER2_RIGHT_GPIO 4
// #define ENCODER2_LEFT_GPIO 8
// #define ENCODER2_BUTTON_GPIO 14

/* Three of the four are named for what they do rather than for the
 * silkscreen: the third and fourth buttons are the track keys everywhere they
 * do anything at all, and the first is the one that sleeps and wakes the
 * board, so a name that says F3 only makes the wiring harder to read back.
 * The second is the quick panel and is named for that; F2 is what the
 * silkscreen calls it.
 *
 * Any of the four may be left out: a line that is missing means the button
 * is not wired, and board_input.h defaults it to "not wired" rather than
 * failing the build - that button then never fires. The encoder cannot be
 * left out.
 *
 * The sleep button (F1 on the silkscreen) has to sit on an RTC-capable pin -
 * the S3 has RTC_GPIO 0-21 - because only those can wake the chip. F1 and F2
 * were swapped on the bench for exactly that, 2026-09-16; anywhere else and
 * the board is simply never offered the sleep. */
#define BUTTON_SLEEP_GPIO 21
#define BUTTON_QUICK_MENU_GPIO 45
#define BUTTON_PREV_GPIO 46
#define BUTTON_NEXT_GPIO 9

/* The internal pull-ups are always on, for the encoder and the buttons alike
 * (2026-10-20). They were a choice per group, and users who wired a button
 * with no pull-up of its own and left the choice off got a Sleep button that
 * pressed itself on noise. On top of an external pull-up the internal one
 * costs nothing that matters; without one it is the difference.
 *
 * There is no hardware debouncing on either group, and no interrupt line for
 * the encoder: both are polled and filtered in board_input.c. */

/* ======================================================================
 * Audio output - I2S DAC, line out
 * ====================================================================== */

/* DAC_NONE for a board with S/PDIF alone (AUDIO_SPDIF_GPIO below, then
 * required): the sound always goes out there. The I2S pins are still wanted
 * for a tuner over I2S or the Bluetooth module, which run on that bus. */
#define AUDIO_DAC DAC_PCM5102
/* DAC_ES9038Q2M instead: a four-wire decoder board (DATA, FSCLK = LRCK, BCLK,
 * GND) that clocks itself and needs no MCLK. Its slots are 32 bits wide,
 * BCLK = 64 x Fs; the data in them stays the 16-bit PCM jRadio sends. */

#define I2S_DOUT_GPIO 16
#define I2S_BCLK_GPIO 18
#define I2S_LRCK_GPIO 17
/* No MCLK pin: the firmware drives none, and the DAC derives its clock from
 * BCLK. */
/* 1 for an amplifier that plays one channel of the stereo - the NS4168 on
 * the JC3248W535, left or right by its CTRL pin: both channels then carry
 * (L+R)/2, so it plays the whole recording and not half of it. S/PDIF stays
 * stereo. */
/* #define AUDIO_DAC_MONO 1 */

/* The amplifier's MUTE / SD / standby input, for boards that drive speakers
 * instead of (or beside) the line output. The firmware holds it at
 * AUDIO_AMP_ON_LEVEL for as long as sound is actually being produced - by
 * this chip, or by the Bluetooth module while it has the I2S bus - and at the
 * other level the rest of the time, so a stopped player is not a quiet hiss
 * and a warm amplifier.
 *
 * Either polarity fits: AUDIO_AMP_ON_LEVEL is the level that lets the
 * amplifier play. Wire the pin so that its resting state - what the chip
 * leaves it at through reset and the first moments of boot, before anything
 * is driven - is the muted one, with a resistor to that rail; otherwise the
 * speakers get the DAC's power-up thump.
 *
 * This is not AUDIO_DAC_MUTE_GPIO below: that one is the DAC's own soft mute
 * and is asserted when the sound is being sent to a Bluetooth speaker. Both
 * can be wired at once, and then a muted DAC mutes the amplifier too. */
/* #define AUDIO_AMP_GPIO 39 */
/* #define AUDIO_AMP_ON_LEVEL 1 */

/* An SSM3582 instead of the DAC - AUDIO_DAC DAC_SSM3582 above: a class-D
 * amplifier with an I2S input, on the same three I2S wires and set up over
 * I2C0, the tuner's two pins (FM_I2C_SDA_GPIO, FM_I2C_SCL_GPIO, named so even
 * without a tuner, as for the clock). The address is what its ADDR0/ADDR1
 * strap, 0x10-0x1F; the analogue gain one of 13, 16, 19, 21 dB - pick it for
 * the supply: 13 dB already swings 6.3 V peak, more than a 5 V supply has. */
/* #define SSM3582_I2C_ADDRESS 0x10 */
/* #define SSM3582_GAIN_DB 13 */

/* ======================================================================
 * Deep sleep - cutting power to everything outside the module
 * ====================================================================== */

/* One pin driving the switch (a load switch, or a P-MOSFET high side) that
 * feeds the panel, the DAC, the card, the Bluetooth module and the USB port.
 * Asleep the chip itself costs microamps, and without this line those parts
 * go on drawing their milliamps regardless - the switch is what makes deep
 * sleep worth entering. Leave undefined when no such switch is fitted: the
 * board then sleeps with its peripherals still fed.
 *
 * PERIPHERAL_POWER_ON_LEVEL is the level that turns them ON, so either
 * polarity of switch fits. Wire the gate so that its resting state - the
 * level it sits at before the firmware drives anything - is the ON one, or
 * the board comes up dark after a plain reset.
 *
 * The pin is held across deep sleep (gpio_hold_en + the deep-sleep hold), so
 * it keeps the off level while everything else is isolated - on any pin but
 * 47 and 48, which sit on VDD_SPI: deep sleep switches that supply off, the
 * pin floats and no hold keeps the switch shut. The wiring check refuses
 * them. */
/* #define PERIPHERAL_POWER_GPIO 38 */
/* #define PERIPHERAL_POWER_ON_LEVEL 1 */

/* ======================================================================
 * USB host - flash drive, internal PHY
 * ====================================================================== */

#define USB_DM_GPIO 19
#define USB_DP_GPIO 20
/* VBUS is permanently powered and not switched by firmware, so there is no
 * pin for it. A drive left attached across an ESP32 reset is recovered by
 * power-cycling the root port logically (usb_host_lib_set_root_port_power),
 * which toggles the controller's PRTPWR bit and needs no GPIO of its own. */

/* ======================================================================
 * SD card - microSD in SPI mode, on its own bus
 * ====================================================================== */

/* The card is on SPI3, always - not a setting. A second SPI peripheral rather
 * than a share of the display's: the panel bus has no MISO wired at all, which
 * a card cannot work without, and the display driver owns its bus with its own
 * transactions - a card on it would have to interleave with every frame. */

#define SDC_CS_GPIO 1
#define SDC_SCK_GPIO 41
#define SDC_MISO_GPIO 40
#define SDC_MOSI_GPIO 42
/* GPIO 40, 41 and 42 are MTDO/MTDI/MTMS, so the bus takes over the external
 * JTAG header. No loss in practice: the built-in USB Serial/JTAG shares its
 * pins with the USB host port, which is already wired to the drive socket. */

/* No card-detect or write-protect line: the firmware reads none, and the
 * socket's switch pins are left unconnected. A card that appears after boot
 * cannot announce itself the way a USB drive does; insertion is found by
 * trying to mount. */

/* ======================================================================
 * Ethernet - a W5500 module on the card's SPI3  (not fitted)
 * ====================================================================== */

/* A W5500 shares SPI3 with the card - SDC_SCK/MISO/MOSI above are the bus's
 * pins, and are needed for it even on a board with no card - and has a CS
 * of its own. The cable gets an address by DHCP beside the Wi-Fi, and the
 * web interface answers on both. The interrupt is optional (without it the
 * driver polls the chip every 10 ms), and so is the reset: the module's
 * own pull-up holds RST high, and the driver resets the chip over SPI.
 * Power it from a 3V3 that holds under load: the chip takes up to 150 mA
 * with the link up, and on a board fed from a weak USB port the bench's
 * 3V3 sagged into brownouts and the chip read as missing. */
/* #define ETH_W5500_CS_GPIO 14 */
/* #define ETH_W5500_INT_GPIO 15 */
/* #define ETH_W5500_RST_GPIO 13 */
/* Or the W5500's RST on the module's EN, like the display's - no GPIO, and
 * the chip restarts with the S3 on power-up and on the button:
 * #define ETH_W5500_RST_TO_EN 1 */

/* ======================================================================
 * FM radio - an RDA5807 tuner on I2C  (not fitted)
 * ====================================================================== */

/* Nothing on revision 1 receives FM. With a tuner fitted the driver finds the
 * chip at boot and says so in the log, the player offers an FM source, and
 * RDS, the presets and the scan - on the web page's Stations, FM tab - come
 * with it.
 *
 * The bus is its own, not the card's: SPI3 has no spare pins left, and a
 * tuner is an I2C part anyway. */
// #define FM_TUNER FM_TUNER_RDA5807
// #define FM_I2C_PERIPHERAL 0
// #define FM_I2C_SDA_GPIO 8
// #define FM_I2C_SCL_GPIO 3

/* The tuner's sound, by one of three ways.
 *
 * With none of the lines below it is the module's own analogue output, to be
 * heard through whatever the module is wired to. The volume knob then sets the
 * chip's own volume, in its 16 steps.
 *
 * With the first two - an RDA5807FP, which has an I2S output - the chip sends its
 * samples to the DAC's I2S controller, which reads them on the DAC's own
 * clocks (BCLK and LRCK, the ones the DAC already has: the chip follows them
 * as a slave) and plays them through the DAC like any source: the volume, the
 * VU meter and the health log all work as they do for the radio. The data
 * line is the one new wire, into a pin of its own - 39 is the amplifier's
 * enable above, so when both are fitted take another free one. */
// #define FM_I2S_PERIPHERAL 0
// #define I2S_DIN_GPIO 39

/* Or, the third way: the RDA5807M has no I2S output, only an analogue one.
 * Its sound can still come through the DAC's path like any source's, by way
 * of a PCM1808 ADC on
 * the same I2S0: the ADC is a slave of the DAC's BCLK and LRCK, sends its
 * samples into the S3 on the data line, and wants a master clock of 256 x fs
 * on its SCKI pin, which the S3 brings out on I2S_MCLK_GPIO - only while FM
 * plays. Instead of the two lines above, not with them: the tuner's own I2S
 * output and an ADC would share the one data line. Any free pin will do for
 * the clock but the module's own RGB LED (see below - 48 on a v1.0 DevKit,
 * 38 on a v1.1), which a clock at 11 MHz lights white. */
// #define AUDIO_ADC AUDIO_ADC_PCM1808
// #define I2S_DIN_GPIO 39
// #define I2S_MCLK_GPIO 38

/* ======================================================================
 * Real-time clock - a DS3231 or DS1307 on I2C  (not fitted)
 * ====================================================================== */

/* Without one the board learns the time from the network after every power
 * cut, and the alarm's quiet wake brings up Wi-Fi to correct the night's
 * drift. With one the time is there at once, network or not: read at boot,
 * written back after every time-server answer.
 *
 * It shares I2C0 with the tuner - the same two pins, FM_I2C_SDA_GPIO and
 * FM_I2C_SCL_GPIO above, named whether a tuner is fitted or not. Both chips
 * answer at 0x68, so a board has one of them.
 *
 * Power: a DS3231 runs on 3.3 V - feed it that, since a module's own pull-ups
 * go to its supply and the S3's pins do not take 5 V. A DS1307 needs 5 V and
 * goes to its battery below about 4.5 V, I2C and all; feed it 5 V and take its
 * module's pull-ups off, leaving 3.3 V ones, which it reads fine. A module
 * built to charge a LIR cell must not hold a plain CR one. */
// #define RTC_CHIP RTC_CHIP_DS3231
// #define RTC_I2C_PERIPHERAL 0

/* ======================================================================
 * Light sensor (optional)
 * ====================================================================== */

/* A BH1750 for the automatic backlight, switched on in the web settings. It
 * shares I2C0 with the tuner and the clock - FM_I2C_SDA_GPIO and
 * FM_I2C_SCL_GPIO above. Its ADDR pin low or open puts it at 0x23, high at
 * 0x5C. A 3.3 V part: feed it that. */
// #define LIGHT_SENSOR LIGHT_SENSOR_BH1750
// #define LIGHT_SENSOR_I2C_ADDRESS 0x23

/* ======================================================================
 * Touch panel (optional)
 * ====================================================================== */

/* The FT6336U of an ST7796S module, on the same I2C0 pins as the tuner and the
 * clock. The module's header brings it out as CTP_SDA, CTP_SCL, CTP_INT and
 * CTP_RST - SDA and SCL are not side by side. CTP_RST goes with LCD_RST to the
 * board's reset; the firmware does not drive it.
 *
 * TOUCH_INT_GPIO is optional: without it the chip is asked over the bus on
 * every read. Feed the module 3.3 V, as on the bench: what its lines carry when
 * it runs from 5 V has not been measured. */
// #define TOUCH_CHIP TOUCH_CHIP_FT6336U
// #define TOUCH_I2C_PERIPHERAL 0
// #define TOUCH_INT_GPIO 38

/* ======================================================================
 * The module's own RGB LED
 * ====================================================================== */

/* A DevKitC-1 carries an RGB LED of its own on one pin - GPIO 48 on the v1.0,
 * 38 on the v1.1 - and it comes up lit, white, and stays so. Naming that pin
 * here turns it off at boot with a black frame. Not part of the wiring and not
 * in board.csv: it belongs to the module the board sits on. A pin the board
 * uses for something else must not be named. */
// #define BOARD_RGB_LED_OFF_GPIO 48

/* ======================================================================
 * Bluetooth audio - not possible on this part
 * ====================================================================== */

/* The ESP32-S3 has no classic Bluetooth at all - its radio is Wi-Fi and BLE -
 * and A2DP is a classic-Bluetooth profile. So on this chip it cannot be
 * fitted, and playing from a phone over Bluetooth is done by a module of its
 * own: jradio-bt, a second ESP32 on the same I2S bus, driven over a UART.
 * With it fitted, uncomment the three lines; the pins are free ones on this
 * board (13 and 14 are RTC-capable, in case the sleep button ever needs
 * them - then move these to 38/39). */
/* #define BLUETOOTH BLUETOOTH_JRADIO_BT */
/* #define BT_UART_TX_GPIO 13 */
/* #define BT_UART_RX_GPIO 14 */
/* #define BT_I2S_DIN_GPIO 15 */
/* The DAC's soft-mute line, when it is wired: while the module sends the
 * sound to a Bluetooth speaker the built-in output is muted, so the room
 * does not hear the same music twice, a few hundred milliseconds apart. On
 * the PCM5102A this is XSMT (low = mute), brought out on the purple modules
 * as the XMT pad; it is tied to 3.3 V there through a solder bridge or a
 * pull-up, which must be opened before the pin is driven. Leave undefined
 * when not wired: the output then plays on regardless. */
/* #define AUDIO_DAC_MUTE_GPIO 15 */
/* An S/PDIF output beside the DAC; the settings choose which one plays.
 * Any free GPIO but 0: the divider holds it near ground, and GPIO 0 low at
 * reset is download mode - the radio never starts. Coaxial through a divider to the 0.5 V the input expects:
 * GPIO - 220 R - node, node - 100 R - GND, node - 100 nF - RCA centre, RCA
 * shield to GND. Optical: a 3.3 V Toslink transmitter's input on the pin. Above 48 kHz the stream goes out at half or a quarter of
 * its rate - the S3 has no audio PLL, and a 96 kHz line from its divider
 * jitters past what a receiver locks to. Leave undefined for none. */
/* #define AUDIO_SPDIF_GPIO 8 */

/* An infrared receiver (TSOP38238, VS1838B and the like) for a remote
 * control: its output pin, idle high, low for the carrier. Any GPIO does -
 * the RMT peripheral reads it through the matrix - but one of the RTC pins,
 * 0-21, lets a remote wake the board from deep sleep. Feed the receiver from
 * the always-on 3.3 V rather than the switched peripheral rail, or it cannot
 * wake anything. Leave undefined and there is no remote. */
/* #define IR_RECEIVER_GPIO 4 */

/* ======================================================================
 * Optional features - what is built into this firmware
 * ====================================================================== */

/* Yandex Music. Not a part on the board, but the same kind of decision, and
 * made in the same place: built out, nothing on the device mentions an account
 * it cannot use - the source is absent from the home screen and its switch is
 * absent from Settings. Built in, the switch in Settings > General decides
 * whether the source appears, so a firmware that has it can still be run
 * without it.
 *
 * FEATURE_OFF and deleting the line mean the same thing. */
#define YANDEX_MUSIC FEATURE_ON

/* DLNA: browse a media server on the LAN and play from it.
 *
 * The direction matters, and this line used to promise the other one. A
 * renderer (DMR) is pushed to by a phone; this is a player (DMP) that goes and
 * fetches - it finds servers with an SSDP search, walks the tree a server
 * offers, and plays the tracks it names. That is the half worth having on a
 * device with a screen and an encoder, and it is nearly free: a server hands
 * out an ordinary HTTP URL with a MIME type, which is what internet_radio
 * already opens.
 *
 * On. What it costs when no server is on the network is one SSDP search when
 * the source is selected, and a line on the browser screen saying nothing
 * answered. */
#define DLNA FEATURE_ON

/* ======================================================================
 * The Guition JC3248W535 board, as it comes
 * ====================================================================== */

/* Not a panel on the wires above but a whole board with the S3 behind its
 * glass: the display on QSPI, the touch inside the same chip on I2C 4/8, an
 * NS4168 amplifier and a microSD card, all on the board's own tracks, and no
 * encoder or buttons. So it is not one more DISPLAY line in the list at the
 * top - that alone would build this README board with its encoder, keys and
 * card on pins the JC3248W535 has taken. Uncomment the whole block instead;
 * it is what the flasher's Hardware page writes for the board (Board ->
 * Guition JC3248W535 -> Download), which is also where anything added to its
 * connectors is best described. See doc/hardware.md. */
// #undef DISPLAY
// #define DISPLAY DISPLAY_AXS15231B_480_320  /* or DISPLAY_AXS15231B_320_480, standing */
// #undef TFT_CS_GPIO
// #define TFT_CS_GPIO 45
// #undef TFT_DC_GPIO
// #define TFT_DC_GPIO -1  /* QSPI: no D/C line */
// #undef TFT_BACKLIGHT_GPIO
// #define TFT_BACKLIGHT_GPIO 1
// #undef ENCODER_RIGHT_GPIO
// #define ENCODER_RIGHT_GPIO -1  /* no encoder: the touch panel drives the menus */
// #undef ENCODER_LEFT_GPIO
// #define ENCODER_LEFT_GPIO -1
// #undef ENCODER_BUTTON_GPIO
// #define ENCODER_BUTTON_GPIO -1
// #undef BUTTON_SLEEP_GPIO
// #undef BUTTON_QUICK_MENU_GPIO
// #undef BUTTON_PREV_GPIO
// #undef BUTTON_NEXT_GPIO
// #undef AUDIO_DAC
// #define AUDIO_DAC DAC_NS4168
// #undef I2S_DOUT_GPIO
// #define I2S_DOUT_GPIO 41
// #undef I2S_BCLK_GPIO
// #define I2S_BCLK_GPIO 42
// #undef I2S_LRCK_GPIO
// #define I2S_LRCK_GPIO 2
// #define AUDIO_DAC_MONO 1  /* the amplifier plays one channel: see doc/hardware.md */
// #undef USB_DM_GPIO
// #undef USB_DP_GPIO
// #undef SDC_CS_GPIO
// #define SDC_CS_GPIO 10
// #undef SDC_SCK_GPIO
// #define SDC_SCK_GPIO 12
// #undef SDC_MISO_GPIO
// #define SDC_MISO_GPIO 13
// #undef SDC_MOSI_GPIO
// #define SDC_MOSI_GPIO 11
// #define TOUCH_CHIP TOUCH_CHIP_AXS15231B
// #define TOUCH_I2C_PERIPHERAL 0
// #define TOUCH_INT_GPIO 3
// #define FM_I2C_SDA_GPIO 4
// #define FM_I2C_SCL_GPIO 8

/* A bench override, if the build has one - see the root CMakeLists.txt. */
#if __has_include("board_options.local.h")
#include "board_options.local.h"
#endif
