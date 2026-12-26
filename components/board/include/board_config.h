#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The board as a file: board.csv, the wiring the firmware reads at boot
 * instead of taking every pin from board_options.h at compile time.
 *
 * One binary per panel shape can then serve every board built around it -
 * the web flasher writes the wiring from its form into the `board`
 * partition, and a build writes the one its header describes. The file's
 * vocabulary is the wiring editor's (flasher/hardware_core.js): buses own
 * their pins, devices name the bus they sit on and add their own. The two
 * readers of it - that page and this - are held to the same answers by
 * tests/fixtures/board_cases.json, which both test suites run.
 *
 * Pure: no ESP-IDF here, so the parsing and the rules are tested on the
 * host. Reading the partition is board_config_load(), device only. */

/* A pin that is not wired, and the display's reset tied to the module's
 * own RST pad - which costs no GPIO and cannot be driven. */
#define BOARD_PIN_NONE ((int8_t)-1)
#define BOARD_PIN_RESET ((int8_t)-2)

#define BOARD_CONFIG_NAME_MAX 48
#define BOARD_CONFIG_INVALID 0xFFU
// A device's bus that is not wired: its "none".
#define BOARD_BUS_NONE 0xFEU
#define BOARD_CONFIG_FORMAT 1
/* The module, for the one thing about it the wiring has to know: the plain
 * N16R8 runs its memory at 3.3 V, the "V" ones (N16R8V, N32R8V) at 1.8 V, and
 * GPIO 47/48 follow the memory's supply. */
#define BOARD_MODULE_N16R8 0U
#define BOARD_MODULE_N16R8V 1U

typedef struct {
    char board_name[BOARD_CONFIG_NAME_MAX];
    /* The part ids of board_parts.h: DISPLAY_*, DAC_*, BLUETOOTH_*. The
     * display is only checked against the one compiled in - it decides the
     * layouts, which are compiled - never switched at run time. */
    uint8_t display;
    uint8_t dac;
    uint8_t bluetooth;
    uint8_t fm_tuner;  // FM_TUNER_*
    uint8_t rtc;       // RTC_CHIP_*
    uint8_t light_sensor;  // LIGHT_SENSOR_*
    uint8_t touch;     // TOUCH_CHIP_*
    /* BOARD_MODULE_*: which N16R8 it is. The firmware is the same for both;
     * what differs is GPIO 47 and 48, which sit on the memory's supply
     * (VDD_SPI) - 1.8 V on the "V" modules - and are checked against it. */
    uint8_t module;
    /* The switches below are 0 or 1. They are bytes rather than bools, and a
     * choice above holds BOARD_CONFIG_INVALID, when the file said something
     * else: the editor reports that as bad_value, and a bool could not hold
     * it long enough for the rules to see it. */

    // SPI2 is the display's and its pins are the chip's own (IOMUX).
    int8_t spi2_sclk;
    int8_t spi2_mosi;
    int8_t spi3_sclk;
    int8_t spi3_mosi;
    int8_t spi3_miso;
    int8_t i2s0_bclk;
    int8_t i2s0_lrck;
    int8_t i2s0_dout;
    int8_t i2s0_din;
    /* The Bluetooth module's samples coming in, when the board clocks the bus
     * and plays them itself; absent, the module drives the DAC directly. */
    int8_t bt_din;
    int8_t i2s0_mclk;
    int8_t uart1_tx;
    int8_t uart1_rx;
    int8_t i2c0_sda;
    int8_t i2c0_scl;

    int8_t tft_cs;
    int8_t tft_dc;
    int8_t tft_reset;
    int8_t tft_backlight;

    int8_t encoder_right;
    int8_t encoder_left;
    int8_t encoder_button;
    uint8_t encoder_pullups;
    // Three buttons on the encoder's lines instead of the encoder; see board_options.h.
    uint8_t encoder_buttons;
    int8_t encoder2_right;
    int8_t encoder2_left;
    int8_t encoder2_button;
    int8_t button_sleep;
    int8_t button_quick_menu;
    int8_t button_prev;
    int8_t button_next;
    uint8_t buttons_pullups;

    int8_t ir_receiver;
    int8_t touch_int;
    int8_t dac_mute;
    /* An S/PDIF output, coaxial or optical, encoded in software on I2S0: the settings
     * then choose it or the DAC. Its own pin, so a board keeps both. */
    int8_t spdif_out;
    /* The DAC plays one channel of the two, so both carry (L+R)/2. */
    uint8_t dac_mono;
    int8_t amp_enable;
    uint8_t amp_on_level;
    int8_t peripheral_power;
    uint8_t peripheral_power_on_level;
    // Fixed at 20/19 by the chip; BOARD_PIN_NONE when the port is not fitted.
    int8_t usb_dp;
    int8_t usb_dm;
    int8_t sd_cs;
    /* A W5500 Ethernet chip on the card's SPI3, with a CS of its own. The
     * interrupt and the reset lines are optional: without the interrupt the
     * driver polls the chip, without the reset it resets it over SPI. The
     * reset may be tied to the module's own, BOARD_PIN_RESET, like the
     * display's: the chip then restarts with the S3 on power-up and on the
     * button. */
    int8_t eth_cs;
    int8_t eth_int;
    int8_t eth_rst;

    uint8_t yandex_music;
    uint8_t dlna;

    /* Which bus each device names. Each has one possible value today and is
     * kept only so a file naming another is refused rather than obeyed:
     * tft_spi 2, sd_spi 3, eth_spi 3, dac_i2s 0, bt_uart 1, bt_i2s 0, fm_i2c 0, adc_i2s 0,
     * rtc_i2c 0 - the clock shares I2C0 with the tuner, and touch_i2c 0 - so
     * does the touch panel.
     * The tuner's sound is the one a device may go without: fm_i2s is 0 when
     * its own I2S output is wired to the S3 (the RDA5807FP), BOARD_BUS_NONE
     * when only its analogue output is used - which an ADC may carry in
     * instead: `adc` is AUDIO_ADC_PCM1808 when one is wired to I2S0's input
     * line, and then the data comes from it, not from the tuner. Never both. */
    uint8_t sd_spi;
    uint8_t eth_spi;
    uint8_t dac_i2s;
    uint8_t bt_uart;
    uint8_t bt_i2s;
    uint8_t fm_i2c;
    uint8_t fm_i2s;
    uint8_t adc;
    uint8_t adc_i2s;
    uint8_t rtc_i2c;
    // The light sensor's bus and the address its ADDR pin straps.
    uint8_t light_i2c;
    uint8_t light_address;
    uint8_t touch_i2c;
    /* The SSM3582's control: its bus (I2C0, beside the tuner and the clock),
     * the address its ADDR0/ADDR1 strap (0x10-0x1F), and the analogue gain as
     * its ANA_GAIN code - 0..3 for 13, 16, 19, 21 dB, chosen against the
     * supply: 13 dB already reaches 6.3 V peak. Read only when `dac` is the
     * SSM3582; a PCM5102 board keeps them at their defaults. */
    uint8_t dac_i2c;
    uint8_t dac_address;
    uint8_t dac_gain;
} board_config_t;

typedef enum {
    BOARD_ISSUE_PIN_CONFLICT = 0,
    BOARD_ISSUE_PIN_MISSING,
    BOARD_ISSUE_PIN_NOT_ON_HEADER,
    BOARD_ISSUE_PIN_PSRAM,
    BOARD_ISSUE_PIN_CONSOLE,
    BOARD_ISSUE_PIN_USB,
    BOARD_ISSUE_USB_PIN_FIXED,
    BOARD_ISSUE_BUS_UNWIRED,
    BOARD_ISSUE_BAD_VALUE,
    // The tuner's own I2S output and an ADC both claim I2S0's input line.
    BOARD_ISSUE_ADC_WITH_FM_I2S,
    /* The SSM3582 strapped to 0x10 or 0x11, which the RDA5807 on the same
     * bus answers at - the bench's tuner answered for it, 2026-10-29. */
    BOARD_ISSUE_DAC_ADDRESS_TAKEN,
    BOARD_ISSUE_BT_NEEDS_DIN,
    // No DAC, and Bluetooth with no line into the S3: a phone would play nowhere.
    BOARD_ISSUE_BT_NEEDS_DIN_NO_DAC,
    /* S/PDIF on GPIO 0: the coaxial divider ties it to ground, the chip
     * reads that at reset as "download mode" and never starts - a user's
     * radio, 2026-11-24. */
    BOARD_ISSUE_SPDIF_ON_BOOT_PIN,
    // Warnings: the board works, but not the way its builder expects.
    BOARD_ISSUE_SLEEP_NOT_RTC,
    BOARD_ISSUE_IR_NOT_RTC,
    /* The peripheral power switch on GPIO 47 or 48: those sit on VDD_SPI,
     * which deep sleep switches off, so the pin floats and no hold keeps the
     * switch shut - a user's LED on 48 glowed dimly all night. An error. */
    BOARD_ISSUE_POWER_ON_VDD_SPI,
    /* Anything on GPIO 47 or 48 of a module with 1.8 V memory: those pins
     * swing 1.8 V there, short of what a 3.3 V part reads as high. */
    BOARD_ISSUE_PIN_1V8,
    BOARD_ISSUE_SPI_NOT_IOMUX,
} board_issue_code_t;

typedef struct {
    board_issue_code_t code;
    // The key the issue is about; for BUS_UNWIRED the device, for CONFLICT
    // the first of the keys sharing the pin.
    const char *key;
    // For BUS_UNWIRED: the bus pin's key, "spi3_miso".
    const char *detail;
    int gpio;
} board_issue_t;

#define BOARD_CONFIG_ISSUES_MAX 24

typedef struct {
    board_issue_t errors[BOARD_CONFIG_ISSUES_MAX];
    size_t error_count;
    board_issue_t warnings[BOARD_CONFIG_ISSUES_MAX];
    size_t warning_count;
    // Past the arrays: counted, so a long list is not mistaken for a short one.
    size_t dropped;
} board_config_report_t;

typedef struct {
    // Keys this firmware does not know: a newer file, kept rather than failed.
    size_t unknown_keys;
    // Lines that are not "key,value", or a value that is not of its kind.
    size_t bad_lines;
    // The first bad line, 1-based, for the log; 0 when there is none.
    size_t first_bad_line;
} board_config_parse_result_t;

/* Every pin none, every switch off, the fixed buses at their one value. What
 * a parse starts from when nothing else is given. */
void board_config_clear(board_config_t *config);

/* The board this firmware was built for, out of board_options.h: what a key
 * the file leaves out falls back to. */
void board_config_compiled(board_config_t *config);

/* Reads board.csv over `config`, which holds the defaults: a key the file
 * does not name keeps its value, which is what makes a short file - or one
 * from an older page - mean "the compiled board, except". Keys the chip or
 * the firmware decide (board_format, module, tft_spi, spi2_*) are read past.
 * Never fails as a whole: see the result. */
void board_config_parse_csv(const char *text, size_t length, board_config_t *config,
                            board_config_parse_result_t *result);

/* The rules of the wiring editor's validate(), for the same answers. Errors
 * make a board unusable; warnings are notes. */
void board_config_validate(const board_config_t *config, board_config_report_t *report);

/* Whether a file naming the DAC `wired` suits a binary built for `built`.
 * The I2S format is compiled for one DAC, but the SSM3582 and the ES9038Q2M
 * take the PCM5102's - their wider slots are set at run time - so one binary
 * serves all three, and the web flasher's one firmware per panel serves them. */
bool board_config_dac_fits(uint8_t wired, uint8_t built);

/* A DISPLAY_* id as board.csv, the editor and the release files name it:
 * "ili9341_320_240". NULL for an id there is no firmware for. */
const char *board_config_display_name(unsigned display);

/* The code as the editor names it: "pin_conflict", "bus_unwired". */
const char *board_config_issue_name(board_issue_code_t code);

/* Writes the board as board.csv, every key in the editor's order. Returns
 * the length it needed, like snprintf; the text is cut but terminated when
 * that is more than `capacity`. */
size_t board_config_to_csv(const board_config_t *config, char *out, size_t capacity);

/* ---- The `board` partition --------------------------------------------
 *
 * board.csv behind a 16-byte header: "JRBD", a version, the length of the
 * text and its CRC32, all little-endian. An erased partition reads as all
 * 0xFF and fails the magic; a torn write fails the CRC. Either way the
 * compiled board is used - a half-written wiring must never be obeyed. */
#define BOARD_BLOB_MAGIC "JRBD"
#define BOARD_BLOB_VERSION 1U
#define BOARD_BLOB_HEADER_SIZE 16U
// The partition's size; the text has to fit behind the header.
#define BOARD_BLOB_MAX 4096U

typedef enum {
    BOARD_BLOB_OK = 0,
    BOARD_BLOB_EMPTY,     // erased or never written
    BOARD_BLOB_VERSION_UNKNOWN,
    BOARD_BLOB_DAMAGED,   // length past the end, or the CRC does not match
} board_blob_status_t;

/* Finds the text in a partition image. On OK, `*text` points into `blob`. */
board_blob_status_t board_config_blob_read(const uint8_t *blob, size_t blob_size,
                                           const char **text, size_t *text_length);

/* Puts `text` behind a header. Returns the blob's length, or 0 when it does
 * not fit in `capacity`. */
size_t board_config_blob_write(const char *text, size_t text_length, uint8_t *out,
                               size_t capacity);

// IEEE CRC-32 (zlib's), the one the flasher's page computes too.
uint32_t board_config_crc32(const uint8_t *data, size_t length);

/* ---- On the device ------------------------------------------------------
 *
 * Reads the `board` partition once, early in app_main, and keeps the answer:
 * the file over the compiled board when it is there and passes the rules,
 * the compiled board otherwise. Says which in the log, with every issue the
 * rules found. */
typedef enum {
    BOARD_CONFIG_SOURCE_COMPILED = 0,
    BOARD_CONFIG_SOURCE_PARTITION,
} board_config_source_t;

void board_config_load(void);
const board_config_t *board_config_get(void);
board_config_source_t board_config_source(void);

/* Whether the part is on this board, by the wiring. The code for each is in
 * every build; these decide whether it is started, and whether the menus and
 * the page offer it. */
bool board_has_usb(void);
bool board_has_sd_card(void);
bool board_has_ethernet(void);
bool board_has_ir(void);
bool board_has_spdif(void);
// A DAC or the SSM3582 on I2S0; without one the sound is S/PDIF's alone.
bool board_has_dac(void);
// An amplifier that plays one channel: the stereo is mixed down for it.
bool board_dac_mono(void);
bool board_has_bluetooth(void);
// Whether a phone's sound comes in through the S3 (bt_din wired).
bool board_bt_through_s3(void);
bool board_has_fm_tuner(void);
/* RTC_CHIP_DS3231 or RTC_CHIP_DS1307 when the wiring has one, else
 * RTC_CHIP_NONE. */
unsigned board_rtc_chip(void);
// LIGHT_SENSOR_BH1750 when the wiring has one, else LIGHT_SENSOR_NONE.
unsigned board_light_sensor(void);

bool board_has_touch(void);
// The wiring has a second encoder, all three of its lines.
bool board_has_second_encoder(void);
/* The RDA5807FP's own I2S output is wired to the S3: the chip is set to send
 * on it. */
bool board_fm_chip_i2s(void);
// An ADC is wired to the S3's I2S input (and the tuner's sound is its input).
bool board_has_adc(void);
/* The tuner's sound reaches the S3 over I2S, from the chip or from the ADC:
 * the player reads it from the input line and plays it through the DAC. */
bool board_fm_captured(void);

#ifdef __cplusplus
}
#endif
