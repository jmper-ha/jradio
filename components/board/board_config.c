#include "board_config.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board_parts.h"

/* The file's keys, in flasher/hardware_core.js's FIELDS order, which is also
 * the order board_config_to_csv() writes them in. Kept as a table so a key
 * added there is one line here. */
typedef enum {
    KIND_IGNORED = 0,  // decided by the chip or the firmware: read past
    KIND_TEXT,
    KIND_PIN,          // a GPIO, required
    KIND_OPT_PIN,      // a GPIO or none
    KIND_FIXED_PIN,    // a pin the chip decides: its number or none
    KIND_CHOICE,
    KIND_BOOL,
} field_kind_t;

typedef enum {
    DEV_BOARD = 0,
    DEV_SPI2,
    DEV_SPI3,
    DEV_I2S0,
    DEV_UART1,
    DEV_I2C0,
    DEV_TFT,
    DEV_ENCODER,
    DEV_ENCODER2,
    DEV_BUTTONS,
    DEV_IR,
    DEV_DAC,
    DEV_AMP,
    DEV_POWER,
    DEV_USB,
    DEV_SD,
    DEV_ETH,
    DEV_BLUETOOTH,
    DEV_FM,
    DEV_ADC,
    DEV_RTC,
    DEV_LIGHT,
    DEV_TOUCH,
    DEV_FEATURES,
} device_t;

typedef struct {
    const char *name;
    uint8_t id;
} choice_t;

/* The widest choice is the SSM3582's address: sixteen and the closing NULL. */
#define CHOICES_MAX 17

typedef struct {
    const char *key;
    field_kind_t kind;
    device_t device;
    size_t offset;
    bool reset_ok;   // takes "rst", the module's reset pad
    // What IGNORED keys are written as.
    const char *fixed_text;
    choice_t choices[CHOICES_MAX];
} field_t;

#define AT(member) offsetof(board_config_t, member)

static const field_t k_fields[] = {
    {"board_format", KIND_IGNORED, DEV_BOARD, 0, false, "1", {{NULL, 0}}},
    {"board_name", KIND_TEXT, DEV_BOARD, AT(board_name), false, NULL, {{NULL, 0}}},
    {"module", KIND_CHOICE, DEV_BOARD, AT(module), false, NULL,
     {{"esp32s3_n16r8", BOARD_MODULE_N16R8}, {"esp32s3_n16r8v", BOARD_MODULE_N16R8V}, {NULL, 0}}},
    {"display", KIND_CHOICE, DEV_BOARD, AT(display), false, NULL,
     {{"st7796s_480_320", DISPLAY_ST7796S_480_320},
      {"st7796s_320_480", DISPLAY_ST7796S_320_480},
      {"ili9488_480_320", DISPLAY_ILI9488_480_320},
      {"ili9488_320_480", DISPLAY_ILI9488_320_480},
      {"ili9341_320_240", DISPLAY_ILI9341_320_240},
      {"ili9341_240_320", DISPLAY_ILI9341_240_320},
      {"st7789_320_240", DISPLAY_ST7789_320_240},
      {"st7789_240_320", DISPLAY_ST7789_240_320},
      {"st7789_320_170", DISPLAY_ST7789_320_170},
      {"nv3007_428_142", DISPLAY_NV3007_428_142},
      {"axs15231b_480_320", DISPLAY_AXS15231B_480_320},
      {"axs15231b_320_480", DISPLAY_AXS15231B_320_480},
      {NULL, 0}}},
    // SPI2's pins are the chip's own; a file cannot move them.
    {"spi2_sclk", KIND_IGNORED, DEV_SPI2, AT(spi2_sclk), false, "12", {{NULL, 0}}},
    {"spi2_mosi", KIND_IGNORED, DEV_SPI2, AT(spi2_mosi), false, "11", {{NULL, 0}}},
    {"spi3_sclk", KIND_OPT_PIN, DEV_SPI3, AT(spi3_sclk), false, NULL, {{NULL, 0}}},
    {"spi3_mosi", KIND_OPT_PIN, DEV_SPI3, AT(spi3_mosi), false, NULL, {{NULL, 0}}},
    {"spi3_miso", KIND_OPT_PIN, DEV_SPI3, AT(spi3_miso), false, NULL, {{NULL, 0}}},
    {"i2s0_bclk", KIND_OPT_PIN, DEV_I2S0, AT(i2s0_bclk), false, NULL, {{NULL, 0}}},
    {"i2s0_lrck", KIND_OPT_PIN, DEV_I2S0, AT(i2s0_lrck), false, NULL, {{NULL, 0}}},
    {"i2s0_dout", KIND_OPT_PIN, DEV_I2S0, AT(i2s0_dout), false, NULL, {{NULL, 0}}},
    {"i2s0_din", KIND_OPT_PIN, DEV_I2S0, AT(i2s0_din), false, NULL, {{NULL, 0}}},
    {"i2s0_mclk", KIND_OPT_PIN, DEV_I2S0, AT(i2s0_mclk), false, NULL, {{NULL, 0}}},
    {"uart1_tx", KIND_OPT_PIN, DEV_UART1, AT(uart1_tx), false, NULL, {{NULL, 0}}},
    {"uart1_rx", KIND_OPT_PIN, DEV_UART1, AT(uart1_rx), false, NULL, {{NULL, 0}}},
    {"i2c0_sda", KIND_OPT_PIN, DEV_I2C0, AT(i2c0_sda), false, NULL, {{NULL, 0}}},
    {"i2c0_scl", KIND_OPT_PIN, DEV_I2C0, AT(i2c0_scl), false, NULL, {{NULL, 0}}},
    {"tft_spi", KIND_IGNORED, DEV_TFT, 0, false, "2", {{NULL, 0}}},
    {"tft_cs", KIND_PIN, DEV_TFT, AT(tft_cs), false, NULL, {{NULL, 0}}},
    {"tft_dc", KIND_PIN, DEV_TFT, AT(tft_dc), false, NULL, {{NULL, 0}}},
    {"tft_reset", KIND_OPT_PIN, DEV_TFT, AT(tft_reset), true, NULL, {{NULL, 0}}},
    {"tft_backlight", KIND_PIN, DEV_TFT, AT(tft_backlight), false, NULL, {{NULL, 0}}},
    {"encoder_right", KIND_PIN, DEV_ENCODER, AT(encoder_right), false, NULL, {{NULL, 0}}},
    {"encoder_left", KIND_PIN, DEV_ENCODER, AT(encoder_left), false, NULL, {{NULL, 0}}},
    {"encoder_button", KIND_PIN, DEV_ENCODER, AT(encoder_button), false, NULL, {{NULL, 0}}},
    /* Always on (board_options.h): read past, written as 1, so a file from
     * before that says 0 still loads - and gets them. */
    {"encoder_pullups", KIND_IGNORED, DEV_ENCODER, AT(encoder_pullups), false, "1", {{NULL, 0}}},
    {"encoder_buttons", KIND_BOOL, DEV_ENCODER, AT(encoder_buttons), false, NULL, {{NULL, 0}}},
    /* A second encoder, optional: the lists, scrubbing and tuning on it,
     * the volume and the pause left on the first (ui_knobs.h). */
    {"encoder2_right", KIND_PIN, DEV_ENCODER2, AT(encoder2_right), false, NULL, {{NULL, 0}}},
    {"encoder2_left", KIND_PIN, DEV_ENCODER2, AT(encoder2_left), false, NULL, {{NULL, 0}}},
    {"encoder2_button", KIND_PIN, DEV_ENCODER2, AT(encoder2_button), false, NULL, {{NULL, 0}}},
    {"button_sleep", KIND_OPT_PIN, DEV_BUTTONS, AT(button_sleep), false, NULL, {{NULL, 0}}},
    {"button_quick_menu", KIND_OPT_PIN, DEV_BUTTONS, AT(button_quick_menu), false, NULL,
     {{NULL, 0}}},
    {"button_prev", KIND_OPT_PIN, DEV_BUTTONS, AT(button_prev), false, NULL, {{NULL, 0}}},
    {"button_next", KIND_OPT_PIN, DEV_BUTTONS, AT(button_next), false, NULL, {{NULL, 0}}},
    {"buttons_pullups", KIND_IGNORED, DEV_BUTTONS, AT(buttons_pullups), false, "1", {{NULL, 0}}},
    {"ir_receiver", KIND_OPT_PIN, DEV_IR, AT(ir_receiver), false, NULL, {{NULL, 0}}},
    {"dac", KIND_CHOICE, DEV_DAC, AT(dac), false, NULL,
     // The UDA1334A has a driver but has not been tried on a board yet.
     {{"pcm5102", DAC_PCM5102}, {"ns4168", DAC_NS4168}, {"ssm3582", DAC_SSM3582},
      {"es9038q2m", DAC_ES9038Q2M}, {"es8311", DAC_ES8311}, {"none", DAC_NONE}, {NULL, 0}}},
    {"dac_i2s", KIND_CHOICE, DEV_DAC, AT(dac_i2s), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"dac_mute", KIND_OPT_PIN, DEV_DAC, AT(dac_mute), false, NULL, {{NULL, 0}}},
    {"spdif_out", KIND_OPT_PIN, DEV_DAC, AT(spdif_out), false, NULL, {{NULL, 0}}},
    {"dac_mono", KIND_BOOL, DEV_DAC, AT(dac_mono), false, NULL, {{NULL, 0}}},
    {"dac_i2c", KIND_CHOICE, DEV_DAC, AT(dac_i2c), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"dac_address", KIND_CHOICE, DEV_DAC, AT(dac_address), false, NULL,
     {{"0x10", 0x10}, {"0x11", 0x11}, {"0x12", 0x12}, {"0x13", 0x13}, {"0x14", 0x14},
      {"0x15", 0x15}, {"0x16", 0x16}, {"0x17", 0x17}, {"0x18", 0x18}, {"0x19", 0x19},
      {"0x1a", 0x1A}, {"0x1b", 0x1B}, {"0x1c", 0x1C}, {"0x1d", 0x1D}, {"0x1e", 0x1E},
      {"0x1f", 0x1F}, {NULL, 0}}},
    {"dac_gain", KIND_CHOICE, DEV_DAC, AT(dac_gain), false, NULL,
     {{"13", 0}, {"16", 1}, {"19", 2}, {"21", 3}, {NULL, 0}}},
    {"amp_enable", KIND_OPT_PIN, DEV_AMP, AT(amp_enable), false, NULL, {{NULL, 0}}},
    {"amp_on_level", KIND_BOOL, DEV_AMP, AT(amp_on_level), false, NULL, {{NULL, 0}}},
    {"peripheral_power", KIND_OPT_PIN, DEV_POWER, AT(peripheral_power), false, NULL,
     {{NULL, 0}}},
    {"peripheral_power_on_level", KIND_BOOL, DEV_POWER, AT(peripheral_power_on_level), false,
     NULL, {{NULL, 0}}},
    {"usb_dp", KIND_FIXED_PIN, DEV_USB, AT(usb_dp), false, NULL, {{NULL, 0}}},
    {"usb_dm", KIND_FIXED_PIN, DEV_USB, AT(usb_dm), false, NULL, {{NULL, 0}}},
    {"sd_spi", KIND_CHOICE, DEV_SD, AT(sd_spi), false, NULL, {{"3", 3}, {NULL, 0}}},
    {"sd_cs", KIND_OPT_PIN, DEV_SD, AT(sd_cs), false, NULL, {{NULL, 0}}},
    {"eth_spi", KIND_CHOICE, DEV_ETH, AT(eth_spi), false, NULL, {{"3", 3}, {NULL, 0}}},
    {"eth_cs", KIND_OPT_PIN, DEV_ETH, AT(eth_cs), false, NULL, {{NULL, 0}}},
    {"eth_int", KIND_OPT_PIN, DEV_ETH, AT(eth_int), false, NULL, {{NULL, 0}}},
    {"eth_rst", KIND_OPT_PIN, DEV_ETH, AT(eth_rst), true, NULL, {{NULL, 0}}},
    {"bluetooth", KIND_CHOICE, DEV_BLUETOOTH, AT(bluetooth), false, NULL,
     {{"none", BLUETOOTH_NONE}, {"jradio_bt", BLUETOOTH_JRADIO_BT}, {NULL, 0}}},
    {"bt_uart", KIND_CHOICE, DEV_BLUETOOTH, AT(bt_uart), false, NULL, {{"1", 1}, {NULL, 0}}},
    {"bt_i2s", KIND_CHOICE, DEV_BLUETOOTH, AT(bt_i2s), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"bt_din", KIND_OPT_PIN, DEV_BLUETOOTH, AT(bt_din), false, NULL, {{NULL, 0}}},
    {"fm_tuner", KIND_CHOICE, DEV_FM, AT(fm_tuner), false, NULL,
     {{"none", FM_TUNER_NONE}, {"rda5807", FM_TUNER_RDA5807}, {NULL, 0}}},
    {"fm_i2c", KIND_CHOICE, DEV_FM, AT(fm_i2c), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"fm_i2s", KIND_CHOICE, DEV_FM, AT(fm_i2s), false, NULL,
     {{"none", BOARD_BUS_NONE}, {"0", 0}, {NULL, 0}}},
    {"adc", KIND_CHOICE, DEV_ADC, AT(adc), false, NULL,
     {{"none", AUDIO_ADC_NONE}, {"pcm1808", AUDIO_ADC_PCM1808}, {NULL, 0}}},
    {"adc_i2s", KIND_CHOICE, DEV_ADC, AT(adc_i2s), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"rtc", KIND_CHOICE, DEV_RTC, AT(rtc), false, NULL,
     {{"none", RTC_CHIP_NONE}, {"ds3231", RTC_CHIP_DS3231}, {"ds1307", RTC_CHIP_DS1307},
      {NULL, 0}}},
    {"rtc_i2c", KIND_CHOICE, DEV_RTC, AT(rtc_i2c), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"light_sensor", KIND_CHOICE, DEV_LIGHT, AT(light_sensor), false, NULL,
     {{"none", LIGHT_SENSOR_NONE}, {"bh1750", LIGHT_SENSOR_BH1750}, {NULL, 0}}},
    {"light_i2c", KIND_CHOICE, DEV_LIGHT, AT(light_i2c), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"light_address", KIND_CHOICE, DEV_LIGHT, AT(light_address), false, NULL,
     {{"0x23", 0x23}, {"0x5c", 0x5C}, {NULL, 0}}},
    {"touch", KIND_CHOICE, DEV_TOUCH, AT(touch), false, NULL,
     {{"none", TOUCH_CHIP_NONE}, {"ft6336u", TOUCH_CHIP_FT6336U},
      {"axs15231b", TOUCH_CHIP_AXS15231B}, {NULL, 0}}},
    {"touch_i2c", KIND_CHOICE, DEV_TOUCH, AT(touch_i2c), false, NULL, {{"0", 0}, {NULL, 0}}},
    {"touch_int", KIND_OPT_PIN, DEV_TOUCH, AT(touch_int), false, NULL, {{NULL, 0}}},
    {"yandex_music", KIND_BOOL, DEV_FEATURES, AT(yandex_music), false, NULL, {{NULL, 0}}},
    {"dlna", KIND_BOOL, DEV_FEATURES, AT(dlna), false, NULL, {{NULL, 0}}},
};

#define FIELD_COUNT (sizeof(k_fields) / sizeof(k_fields[0]))

// The pins of the chip that reach the DevKitC-1's headers: 22-34 are the
// flash's and the PSRAM's and are not brought out.
// The JC3248W535's glass, either way up: on its own QSPI tracks, no D/C.
static bool board_config_display_qspi(uint8_t display)
{
    return display == DISPLAY_AXS15231B_480_320 || display == DISPLAY_AXS15231B_320_480;
}

static bool on_header(int gpio)
{
    return (gpio >= 0 && gpio <= 21) || (gpio >= 35 && gpio <= 48);
}

#define RTC_GPIO_MAX 21
#define USB_DP_PIN 20
#define USB_DM_PIN 19
#define SPI2_IOMUX_CS 10

static int8_t *pin_at(const board_config_t *config, const field_t *field)
{
    return (int8_t *)((uintptr_t)config + field->offset);
}

static uint8_t *byte_at(const board_config_t *config, const field_t *field)
{
    return (uint8_t *)((uintptr_t)config + field->offset);
}

static const field_t *field_named(const char *key, size_t length)
{
    for (size_t i = 0U; i < FIELD_COUNT; ++i) {
        if (strlen(k_fields[i].key) == length && memcmp(k_fields[i].key, key, length) == 0) {
            return &k_fields[i];
        }
    }
    return NULL;
}

static bool is_pin_kind(field_kind_t kind)
{
    return kind == KIND_PIN || kind == KIND_OPT_PIN || kind == KIND_FIXED_PIN;
}

void board_config_clear(board_config_t *config)
{
    if (config == NULL) return;
    memset(config, 0, sizeof(*config));
    for (size_t i = 0U; i < FIELD_COUNT; ++i) {
        if (is_pin_kind(k_fields[i].kind)) *pin_at(config, &k_fields[i]) = BOARD_PIN_NONE;
    }
    config->spi2_sclk = 12;
    config->spi2_mosi = 11;
    config->encoder_pullups = 1U;
    config->buttons_pullups = 1U;
    config->display = DISPLAY_NONE;
    config->dac = DAC_PCM5102;
    config->bluetooth = BLUETOOTH_NONE;
    config->fm_tuner = FM_TUNER_NONE;
    config->rtc = RTC_CHIP_NONE;
    config->touch = TOUCH_CHIP_NONE;
    config->touch_i2c = 0U;
    config->module = BOARD_MODULE_N16R8;
    config->rtc_i2c = 0U;
    config->light_sensor = LIGHT_SENSOR_NONE;
    config->light_i2c = 0U;
    config->light_address = 0x23U;
    config->fm_i2s = BOARD_BUS_NONE;
    config->adc = AUDIO_ADC_NONE;
    config->adc_i2s = 0U;
    config->sd_spi = 3U;
    config->eth_spi = 3U;
    config->dac_i2s = 0U;
    config->dac_i2c = 0U;
    config->dac_address = 0x10U;
    config->dac_gain = 0U;
    config->bt_uart = 1U;
    config->bt_i2s = 0U;
    config->bt_din = -1;
    config->spdif_out = -1;
}

/* A whole decimal integer and nothing else. Out of int8_t's range reads as
 * a pin that is on no header - which the rules then say, rather than the
 * number wrapping round into one that is. */
static bool parse_integer(const char *text, size_t length, long *out)
{
    if (length == 0U || length > 12U) return false;
    char buffer[16];
    memcpy(buffer, text, length);
    buffer[length] = '\0';
    char *end = NULL;
    const long value = strtol(buffer, &end, 10);
    if (end == buffer || *end != '\0') return false;
    *out = value;
    return true;
}

static bool equals(const char *text, size_t length, const char *word)
{
    return strlen(word) == length && memcmp(text, word, length) == 0;
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

static void trim(const char **text, size_t *length)
{
    while (*length > 0U && is_space(**text)) {
        ++*text;
        --*length;
    }
    while (*length > 0U && is_space((*text)[*length - 1U])) --*length;
}

// False for a value that is not of the field's kind: the line is then bad.
static bool read_value(board_config_t *config, const field_t *field, const char *value,
                       size_t length)
{
    long number = 0;
    switch (field->kind) {
    case KIND_IGNORED:
        return true;
    case KIND_TEXT: {
        char *text = (char *)((uintptr_t)config + field->offset);
        const size_t kept = length < BOARD_CONFIG_NAME_MAX - 1U ? length : BOARD_CONFIG_NAME_MAX - 1U;
        memcpy(text, value, kept);
        text[kept] = '\0';
        return true;
    }
    case KIND_PIN:
    case KIND_OPT_PIN:
    case KIND_FIXED_PIN:
        if (length == 0U || equals(value, length, "none")) {
            *pin_at(config, field) = BOARD_PIN_NONE;
        } else if (field->reset_ok && equals(value, length, "rst")) {
            *pin_at(config, field) = BOARD_PIN_RESET;
        } else if (parse_integer(value, length, &number)) {
            *pin_at(config, field) = (number < 0 || number > INT8_MAX) ? INT8_MAX : (int8_t)number;
        } else {
            return false;
        }
        return true;
    case KIND_BOOL:
        if (!parse_integer(value, length, &number)) return false;
        *byte_at(config, field) = (number == 0 || number == 1) ? (uint8_t)number : BOARD_CONFIG_INVALID;
        return true;
    case KIND_CHOICE:
        *byte_at(config, field) = BOARD_CONFIG_INVALID;
        for (size_t i = 0U; i < CHOICES_MAX && field->choices[i].name != NULL; ++i) {
            if (equals(value, length, field->choices[i].name)) {
                *byte_at(config, field) = field->choices[i].id;
                break;
            }
        }
        return true;
    }
    return false;
}

void board_config_parse_csv(const char *text, size_t length, board_config_t *config,
                            board_config_parse_result_t *result)
{
    board_config_parse_result_t local;
    if (result == NULL) result = &local;
    memset(result, 0, sizeof(*result));
    if (text == NULL || config == NULL) return;

    size_t line_number = 0U;
    size_t at = 0U;
    while (at < length) {
        size_t end = at;
        while (end < length && text[end] != '\n') ++end;
        ++line_number;
        const char *line = text + at;
        size_t line_length = end - at;
        at = end + 1U;
        trim(&line, &line_length);
        if (line_length == 0U || line[0] == '#') continue;

        const char *comma = memchr(line, ',', line_length);
        bool good = comma != NULL;
        if (good) {
            const char *key = line;
            size_t key_length = (size_t)(comma - line);
            const char *value = comma + 1;
            size_t value_length = line_length - key_length - 1U;
            trim(&key, &key_length);
            trim(&value, &value_length);
            const field_t *field = field_named(key, key_length);
            if (field == NULL) {
                ++result->unknown_keys;
                continue;
            }
            good = read_value(config, field, value, value_length);
        }
        if (!good) {
            if (result->bad_lines == 0U) result->first_bad_line = line_number;
            ++result->bad_lines;
        }
    }
}

bool board_config_dac_fits(uint8_t wired, uint8_t built)
{
    if (wired == built) return true;
    // No DAC is S/PDIF alone, which any of these builds makes.
    const bool wired_pcm = wired == DAC_PCM5102 || wired == DAC_NS4168 || wired == DAC_SSM3582 ||
                           wired == DAC_ES9038Q2M || wired == DAC_ES8311 || wired == DAC_NONE;
    const bool built_pcm = built == DAC_PCM5102 || built == DAC_NS4168 || built == DAC_SSM3582 ||
                           built == DAC_ES9038Q2M || built == DAC_ES8311;
    return wired_pcm && built_pcm;
}

/* ---- The rules ------------------------------------------------------- */

// The DACs that are set up over I2C0 before they play.
static bool dac_on_i2c0(const board_config_t *config)
{
    return (config->dac == DAC_SSM3582 || config->dac == DAC_ES8311) && config->dac_i2c == 0U;
}

static bool device_enabled(const board_config_t *config, device_t device)
{
    switch (device) {
    case DEV_IR: return config->ir_receiver != BOARD_PIN_NONE;
    case DEV_AMP: return config->amp_enable != BOARD_PIN_NONE;
    case DEV_POWER: return config->peripheral_power != BOARD_PIN_NONE;
    case DEV_USB: return config->usb_dp != BOARD_PIN_NONE;
    case DEV_SD: return config->sd_cs != BOARD_PIN_NONE;
    case DEV_ETH: return config->eth_cs != BOARD_PIN_NONE;
    case DEV_BLUETOOTH: return config->bluetooth != BLUETOOTH_NONE;
    case DEV_FM: return config->fm_tuner != FM_TUNER_NONE;
    case DEV_ADC: return config->adc != AUDIO_ADC_NONE;
    case DEV_RTC: return config->rtc != RTC_CHIP_NONE;
    case DEV_LIGHT: return config->light_sensor != LIGHT_SENSOR_NONE;
    case DEV_TOUCH: return config->touch != TOUCH_CHIP_NONE;
    /* Off is all three lines none: a board run from its touch panel alone,
     * the JC3248W535's way. One line left is an encoder half wired. */
    case DEV_ENCODER:
        return config->encoder_right != BOARD_PIN_NONE || config->encoder_left != BOARD_PIN_NONE ||
               config->encoder_button != BOARD_PIN_NONE;
    // Likewise: all three none is no second encoder, one of them a half-wired one.
    case DEV_ENCODER2:
        return config->encoder2_right != BOARD_PIN_NONE ||
               config->encoder2_left != BOARD_PIN_NONE || config->encoder2_button != BOARD_PIN_NONE;
    default: return true;
    }
}

/* A bus is in use while a device that is on the board names it; one nobody
 * is on holds no pins, so its numbers kept for later conflict with nothing. */
static bool bus_used(const board_config_t *config, device_t bus)
{
    const bool bt = device_enabled(config, DEV_BLUETOOTH);
    switch (bus) {
    case DEV_SPI2: return true;  // the display's, and the display is always there
    case DEV_SPI3:
        return (device_enabled(config, DEV_SD) && config->sd_spi == 3U) ||
               (device_enabled(config, DEV_ETH) && config->eth_spi == 3U);
    case DEV_I2S0:
        return (config->dac != DAC_NONE && config->dac_i2s == 0U) ||
               (bt && config->bt_i2s == 0U) ||
               (device_enabled(config, DEV_FM) && config->fm_i2s == 0U) ||
               (device_enabled(config, DEV_ADC) && config->adc_i2s == 0U);
    case DEV_UART1: return bt && config->bt_uart == 1U;
    case DEV_I2C0:
        return (device_enabled(config, DEV_FM) && config->fm_i2c == 0U) ||
               (device_enabled(config, DEV_RTC) && config->rtc_i2c == 0U) ||
               (device_enabled(config, DEV_LIGHT) && config->light_i2c == 0U) ||
               (device_enabled(config, DEV_TOUCH) && config->touch_i2c == 0U) ||
               dac_on_i2c0(config);
    default: return false;
    }
}

static bool is_bus(device_t device)
{
    return device == DEV_SPI2 || device == DEV_SPI3 || device == DEV_I2S0 || device == DEV_UART1 ||
           device == DEV_I2C0;
}

/* Whether a pin field owns its pin right now. The SPI2 pins are not in the
 * table as pins - a file cannot move them - but they are signals all the
 * same, and are added by hand below. */
static bool signal_live(const board_config_t *config, const field_t *field)
{
    if (!is_pin_kind(field->kind)) return false;
    if (!device_enabled(config, field->device)) return false;
    if (is_bus(field->device) && !bus_used(config, field->device)) return false;
    /* The two lines only the tuner's sound needs are not on the bus until it
     * does: the data line while the sound comes in over I2S - from the chip or
     * from an ADC - and the master clock while an ADC is on the board. A
     * number left in the file for either is not a wire. */
    const bool tuner_i2s = device_enabled(config, DEV_FM) && config->fm_i2s == 0U;
    const bool adc = device_enabled(config, DEV_ADC) && config->adc_i2s == 0U;
    if (strcmp(field->key, "i2s0_din") == 0) return tuner_i2s || adc;
    // And the ES8311 runs off it whenever it plays.
    if (strcmp(field->key, "i2s0_mclk") == 0) return adc || config->dac == DAC_ES8311;
    if (strcmp(field->key, "tft_dc") == 0) return !board_config_display_qspi(config->display);
    return true;
}

static void add_issue(board_config_report_t *report, bool warning, board_issue_code_t code,
                      const char *key, const char *detail, int gpio)
{
    board_issue_t *list = warning ? report->warnings : report->errors;
    size_t *count = warning ? &report->warning_count : &report->error_count;
    if (*count >= BOARD_CONFIG_ISSUES_MAX) {
        ++report->dropped;
        return;
    }
    list[(*count)++] = (board_issue_t){.code = code, .key = key, .detail = detail, .gpio = gpio};
}

typedef struct {
    const char *key;
    device_t device;
    int gpio;  // -1 for none or the reset pad
    bool required;
} signal_t;

#define SIGNALS_MAX (FIELD_COUNT + 6U)

/* The JC3248W535's glass is on the board's own QSPI tracks, not on SPI2's
 * IOMUX pair, and has no D/C line: see board_parts.h. */
static bool display_on_qspi(const board_config_t *config)
{
    return board_config_display_qspi(config->display);
}

static size_t collect_signals(const board_config_t *config, signal_t *signals)
{
    size_t count = 0U;
    if (display_on_qspi(config)) {
        signals[count++] = (signal_t){"tft_qspi_sclk", DEV_SPI2, AXS15231B_QSPI_SCLK_GPIO, false};
        signals[count++] = (signal_t){"tft_qspi_d0", DEV_SPI2, AXS15231B_QSPI_D0_GPIO, false};
        signals[count++] = (signal_t){"tft_qspi_d1", DEV_SPI2, AXS15231B_QSPI_D1_GPIO, false};
        signals[count++] = (signal_t){"tft_qspi_d2", DEV_SPI2, AXS15231B_QSPI_D2_GPIO, false};
        signals[count++] = (signal_t){"tft_qspi_d3", DEV_SPI2, AXS15231B_QSPI_D3_GPIO, false};
        signals[count++] = (signal_t){"tft_qspi_te", DEV_SPI2, AXS15231B_TE_GPIO, false};
    } else {
        signals[count++] = (signal_t){"spi2_sclk", DEV_SPI2, config->spi2_sclk, false};
        signals[count++] = (signal_t){"spi2_mosi", DEV_SPI2, config->spi2_mosi, false};
    }
    for (size_t i = 0U; i < FIELD_COUNT; ++i) {
        const field_t *field = &k_fields[i];
        if (!signal_live(config, field)) continue;
        const int8_t value = *pin_at(config, field);
        signals[count++] = (signal_t){field->key, field->device, value >= 0 ? value : -1,
                                      field->kind == KIND_PIN};
    }
    return count;
}

static const char *device_name(device_t device)
{
    switch (device) {
    case DEV_TFT: return "tft";
    case DEV_SD: return "sd";
    case DEV_ETH: return "eth";
    case DEV_DAC: return "dac";
    case DEV_BLUETOOTH: return "bluetooth";
    case DEV_FM: return "fm";
    case DEV_ADC: return "adc";
    case DEV_RTC: return "rtc";
    case DEV_LIGHT: return "light";
    case DEV_TOUCH: return "touch";
    default: return "";
    }
}

/* What a device needs of its bus: the bus's pins by key. */
static void check_bus(const board_config_t *config, board_config_report_t *report,
                      device_t device, const char *const *keys, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const field_t *field = field_named(keys[i], strlen(keys[i]));
        if (field == NULL) continue;
        if (*pin_at(config, field) < 0) {
            add_issue(report, false, BOARD_ISSUE_BUS_UNWIRED, device_name(device), keys[i], -1);
        }
    }
}

void board_config_validate(const board_config_t *config, board_config_report_t *report)
{
    if (report == NULL) return;
    memset(report, 0, sizeof(*report));
    if (config == NULL) return;

    signal_t signals[SIGNALS_MAX];
    const size_t count = collect_signals(config, signals);

    /* One pin, one signal. A bus is one signal however many devices share
     * it, so sharing one is never a conflict - and a bus pin reused as a
     * chip select is. Reported once per pin. */
    for (size_t i = 0U; i < count; ++i) {
        if (signals[i].gpio < 0) continue;
        bool first = true;
        bool shared = false;
        for (size_t j = 0U; j < count; ++j) {
            if (j == i || signals[j].gpio != signals[i].gpio) continue;
            shared = true;
            if (j < i) first = false;
        }
        if (shared && first) {
            add_issue(report, false, BOARD_ISSUE_PIN_CONFLICT, signals[i].key, NULL,
                      signals[i].gpio);
        }
    }

    for (size_t i = 0U; i < count; ++i) {
        const signal_t *signal = &signals[i];
        const int gpio = signal->gpio;
        if (gpio < 0) {
            if (signal->required) {
                add_issue(report, false, BOARD_ISSUE_PIN_MISSING, signal->key, NULL, -1);
            }
            continue;
        }
        if (!on_header(gpio)) {
            add_issue(report, false, BOARD_ISSUE_PIN_NOT_ON_HEADER, signal->key, NULL, gpio);
            continue;
        }
        // The module is always the N16R8: octal PSRAM drives 35-37 itself.
        if (gpio >= 35 && gpio <= 37) {
            add_issue(report, false, BOARD_ISSUE_PIN_PSRAM, signal->key, NULL, gpio);
        } else if (gpio == 43 || gpio == 44) {
            add_issue(report, false, BOARD_ISSUE_PIN_CONSOLE, signal->key, NULL, gpio);
        } else if ((gpio == USB_DP_PIN || gpio == USB_DM_PIN) && signal->device != DEV_USB) {
            add_issue(report, false, BOARD_ISSUE_PIN_USB, signal->key, NULL, gpio);
        } else if ((gpio == 47 || gpio == 48) && config->module == BOARD_MODULE_N16R8V) {
            add_issue(report, true, BOARD_ISSUE_PIN_1V8, signal->key, NULL, gpio);
        }
    }

    // The USB pair is the chip's, not a choice.
    if (config->usb_dp >= 0 && config->usb_dp != USB_DP_PIN) {
        add_issue(report, false, BOARD_ISSUE_USB_PIN_FIXED, "usb_dp", NULL, config->usb_dp);
    }
    if (config->usb_dm >= 0 && config->usb_dm != USB_DM_PIN) {
        add_issue(report, false, BOARD_ISSUE_USB_PIN_FIXED, "usb_dm", NULL, config->usb_dm);
    }

    static const char *const k_spi2[] = {"spi2_sclk", "spi2_mosi"};
    static const char *const k_spi3[] = {"spi3_sclk", "spi3_mosi", "spi3_miso"};
    static const char *const k_i2s0[] = {"i2s0_bclk", "i2s0_lrck", "i2s0_dout"};
    static const char *const k_uart1[] = {"uart1_tx", "uart1_rx"};
    static const char *const k_i2c0[] = {"i2c0_sda", "i2c0_scl"};
    // The tuner sends on the DAC's clocks and has a data line of its own.
    static const char *const k_i2s0_in[] = {"i2s0_bclk", "i2s0_lrck", "i2s0_din"};
    // An ADC is a slave of the DAC's clocks, and wants a master clock as well.
    static const char *const k_i2s0_adc[] = {"i2s0_bclk", "i2s0_lrck", "i2s0_din", "i2s0_mclk"};
    (void)k_spi2;  // SPI2's pins are fixed and always there
    if (device_enabled(config, DEV_SD) && config->sd_spi == 3U) {
        check_bus(config, report, DEV_SD, k_spi3, 3U);
    }
    if (device_enabled(config, DEV_ETH) && config->eth_spi == 3U) {
        check_bus(config, report, DEV_ETH, k_spi3, 3U);
    }
    if (config->dac != DAC_NONE && config->dac_i2s == 0U) {
        check_bus(config, report, DEV_DAC, k_i2s0, 3U);
    }
    // The ES8311 has no clock of its own.
    static const char *const k_i2s0_mclk[] = {"i2s0_mclk"};
    if (config->dac == DAC_ES8311 && config->dac_i2s == 0U) {
        check_bus(config, report, DEV_DAC, k_i2s0_mclk, 1U);
    }
    // Without a DAC the sound has only S/PDIF to go out on.
    if (config->dac == DAC_NONE && config->spdif_out < 0) {
        add_issue(report, false, BOARD_ISSUE_PIN_MISSING, "spdif_out", NULL, -1);
    }
    /* The divider to an RCA socket holds the pin near ground through some
     * hundred ohms, and GPIO 0 low at reset is the ROM's download mode: the
     * radio stopped starting for a user who chose it. The other strapping
     * pins read low as their default and boot as usual. */
    if (config->spdif_out == 0) {
        add_issue(report, false, BOARD_ISSUE_SPDIF_ON_BOOT_PIN, "spdif_out", NULL, 0);
    }
    // The SSM3582 and the ES8311 play nothing until they are set up over I2C.
    if (dac_on_i2c0(config)) {
        check_bus(config, report, DEV_DAC, k_i2c0, 2U);
        /* The RDA5807 answers at 0x10 and 0x11 whatever is strapped, and
         * would take the amplifier's setup for its own. */
        if (device_enabled(config, DEV_FM) && config->fm_i2c == 0U &&
            (config->dac_address == 0x10U || config->dac_address == 0x11U)) {
            add_issue(report, false, BOARD_ISSUE_DAC_ADDRESS_TAKEN, "dac_address", "fm_tuner",
                      -1);
        }
    }
    if (device_enabled(config, DEV_BLUETOOTH)) {
        if (config->bt_uart == 1U) check_bus(config, report, DEV_BLUETOOTH, k_uart1, 2U);
        if (config->bt_i2s == 0U) check_bus(config, report, DEV_BLUETOOTH, k_i2s0, 3U);
        /* Left to clock the bus itself the module runs it at 32 x Fs, and this
         * amplifier wants 50 at least: silence. */
        if (config->dac == DAC_SSM3582 && config->bt_din < 0) {
            add_issue(report, false, BOARD_ISSUE_BT_NEEDS_DIN, "bt_din", "bluetooth", -1);
        }
        /* Left to itself the module plays a phone into the DAC; without one
         * the phone has to come through the S3 to reach S/PDIF. */
        if (config->dac == DAC_NONE && config->bt_din < 0) {
            add_issue(report, false, BOARD_ISSUE_BT_NEEDS_DIN_NO_DAC, "bt_din", "bluetooth", -1);
        }
    }
    if (device_enabled(config, DEV_FM) && config->fm_i2c == 0U) {
        check_bus(config, report, DEV_FM, k_i2c0, 2U);
    }
    if (device_enabled(config, DEV_FM) && config->fm_i2s == 0U) {
        check_bus(config, report, DEV_FM, k_i2s0_in, 3U);
    }
    if (device_enabled(config, DEV_RTC) && config->rtc_i2c == 0U) {
        check_bus(config, report, DEV_RTC, k_i2c0, 2U);
    }
    if (device_enabled(config, DEV_LIGHT) && config->light_i2c == 0U) {
        check_bus(config, report, DEV_LIGHT, k_i2c0, 2U);
    }
    if (device_enabled(config, DEV_TOUCH) && config->touch_i2c == 0U) {
        check_bus(config, report, DEV_TOUCH, k_i2c0, 2U);
    }
    if (device_enabled(config, DEV_ADC) && config->adc_i2s == 0U) {
        check_bus(config, report, DEV_ADC, k_i2s0_adc, 4U);
        /* One input line, one source of what comes down it. */
        if (device_enabled(config, DEV_FM) && config->fm_i2s == 0U) {
            add_issue(report, false, BOARD_ISSUE_ADC_WITH_FM_I2S, "adc", "fm_i2s", -1);
        }
    }

    /* Something has to drive the menus: a board with neither could only be
     * reached from the web, and not at all before its Wi-Fi is set. */
    if (!device_enabled(config, DEV_ENCODER) && !device_enabled(config, DEV_TOUCH)) {
        add_issue(report, false, BOARD_ISSUE_PIN_MISSING, "encoder_right", NULL, -1);
    }

    // Only RTC pins can wake the chip.
    if (config->button_sleep >= 0 && config->button_sleep > RTC_GPIO_MAX) {
        add_issue(report, true, BOARD_ISSUE_SLEEP_NOT_RTC, "button_sleep", NULL,
                  config->button_sleep);
    }
    if (config->ir_receiver >= 0 && config->ir_receiver > RTC_GPIO_MAX) {
        add_issue(report, true, BOARD_ISSUE_IR_NOT_RTC, "ir_receiver", NULL, config->ir_receiver);
    }
    /* GPIO 47 and 48 are powered from VDD_SPI, which is switched off in deep
     * sleep: a peripheral switch there floats while the board sleeps, and the
     * hold that keeps it off on any other pin cannot. */
    if (config->peripheral_power == 47 || config->peripheral_power == 48) {
        add_issue(report, false, BOARD_ISSUE_POWER_ON_VDD_SPI, "peripheral_power", NULL,
                  config->peripheral_power);
    }
    // The panel's 40 MHz bus holds on SPI2's own pins; the select may stray.
    if (!display_on_qspi(config) && config->tft_cs >= 0 && config->tft_cs != SPI2_IOMUX_CS) {
        add_issue(report, true, BOARD_ISSUE_SPI_NOT_IOMUX, "tft_cs", NULL, config->tft_cs);
    }

    for (size_t i = 0U; i < FIELD_COUNT; ++i) {
        const field_t *field = &k_fields[i];
        if ((field->kind == KIND_CHOICE || field->kind == KIND_BOOL) &&
            *byte_at(config, field) == BOARD_CONFIG_INVALID) {
            add_issue(report, false, BOARD_ISSUE_BAD_VALUE, field->key, NULL, -1);
        }
    }
}

const char *board_config_display_name(unsigned display)
{
    for (size_t index = 0U; index < sizeof(k_fields) / sizeof(k_fields[0]); ++index) {
        if (strcmp(k_fields[index].key, "display") != 0) continue;
        for (const choice_t *choice = k_fields[index].choices; choice->name != NULL; ++choice) {
            if (choice->id == display) return choice->name;
        }
    }
    return NULL;
}

const char *board_config_issue_name(board_issue_code_t code)
{
    switch (code) {
    case BOARD_ISSUE_PIN_CONFLICT: return "pin_conflict";
    case BOARD_ISSUE_PIN_MISSING: return "pin_missing";
    case BOARD_ISSUE_PIN_NOT_ON_HEADER: return "pin_not_on_header";
    case BOARD_ISSUE_PIN_PSRAM: return "pin_psram";
    case BOARD_ISSUE_PIN_CONSOLE: return "pin_console";
    case BOARD_ISSUE_PIN_USB: return "pin_usb";
    case BOARD_ISSUE_USB_PIN_FIXED: return "usb_pin_fixed";
    case BOARD_ISSUE_BUS_UNWIRED: return "bus_unwired";
    case BOARD_ISSUE_BAD_VALUE: return "bad_value";
    case BOARD_ISSUE_ADC_WITH_FM_I2S: return "adc_with_fm_i2s";
    case BOARD_ISSUE_DAC_ADDRESS_TAKEN: return "dac_address_taken";
    case BOARD_ISSUE_BT_NEEDS_DIN: return "bt_needs_din";
    case BOARD_ISSUE_BT_NEEDS_DIN_NO_DAC: return "bt_needs_din_no_dac";
    case BOARD_ISSUE_SPDIF_ON_BOOT_PIN: return "spdif_on_boot_pin";
    case BOARD_ISSUE_SLEEP_NOT_RTC: return "sleep_not_rtc";
    case BOARD_ISSUE_IR_NOT_RTC: return "ir_not_rtc";
    case BOARD_ISSUE_SPI_NOT_IOMUX: return "spi_not_iomux";
    case BOARD_ISSUE_POWER_ON_VDD_SPI: return "power_on_vdd_spi";
    case BOARD_ISSUE_PIN_1V8: return "pin_1v8";
    }
    return "";
}

/* ---- Writing ---------------------------------------------------------- */

static size_t append(char *out, size_t capacity, size_t used, const char *format, const char *a,
                     const char *b)
{
    char scratch[1];
    char *at = used < capacity ? out + used : scratch;
    const size_t room = used < capacity ? capacity - used : 0U;
    const int written = snprintf(at, room, format, a, b);
    return written > 0 ? used + (size_t)written : used;
}

size_t board_config_to_csv(const board_config_t *config, char *out, size_t capacity)
{
    if (out != NULL && capacity > 0U) out[0] = '\0';
    if (config == NULL) return 0U;
    if (out == NULL) capacity = 0U;
    size_t used = append(out, capacity, 0U, "%s%s\n", "# key,value", "");
    for (size_t i = 0U; i < FIELD_COUNT; ++i) {
        const field_t *field = &k_fields[i];
        char value[BOARD_CONFIG_NAME_MAX];
        value[0] = '\0';
        switch (field->kind) {
        case KIND_IGNORED:
            snprintf(value, sizeof(value), "%s", field->fixed_text);
            break;
        case KIND_TEXT:
            snprintf(value, sizeof(value), "%s", (const char *)((uintptr_t)config + field->offset));
            break;
        case KIND_PIN:
        case KIND_OPT_PIN:
        case KIND_FIXED_PIN: {
            const int8_t pin = *pin_at(config, field);
            if (pin == BOARD_PIN_RESET) snprintf(value, sizeof(value), "rst");
            else if (pin < 0) snprintf(value, sizeof(value), "none");
            else snprintf(value, sizeof(value), "%d", (int)pin);
            break;
        }
        case KIND_BOOL:
            snprintf(value, sizeof(value), "%u", (unsigned)*byte_at(config, field));
            break;
        case KIND_CHOICE: {
            const uint8_t id = *byte_at(config, field);
            for (size_t c = 0U; c < CHOICES_MAX && field->choices[c].name != NULL; ++c) {
                if (field->choices[c].id == id) {
                    snprintf(value, sizeof(value), "%s", field->choices[c].name);
                    break;
                }
            }
            break;
        }
        }
        used = append(out, capacity, used, "%s,%s\n", field->key, value);
    }
    return used;
}

/* ---- The partition ---------------------------------------------------- */

uint32_t board_config_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}

static uint32_t read_le32(const uint8_t *at)
{
    return (uint32_t)at[0] | ((uint32_t)at[1] << 8) | ((uint32_t)at[2] << 16) |
           ((uint32_t)at[3] << 24);
}

static void write_le32(uint8_t *at, uint32_t value)
{
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
    at[2] = (uint8_t)(value >> 16);
    at[3] = (uint8_t)(value >> 24);
}

board_blob_status_t board_config_blob_read(const uint8_t *blob, size_t blob_size,
                                           const char **text, size_t *text_length)
{
    if (text != NULL) *text = NULL;
    if (text_length != NULL) *text_length = 0U;
    if (blob == NULL || blob_size < BOARD_BLOB_HEADER_SIZE ||
        memcmp(blob, BOARD_BLOB_MAGIC, 4U) != 0) {
        return BOARD_BLOB_EMPTY;
    }
    const uint32_t version = (uint32_t)blob[4] | ((uint32_t)blob[5] << 8);
    if (version != BOARD_BLOB_VERSION) return BOARD_BLOB_VERSION_UNKNOWN;
    const uint32_t length = read_le32(blob + 8);
    if (length > blob_size - BOARD_BLOB_HEADER_SIZE) return BOARD_BLOB_DAMAGED;
    const uint8_t *payload = blob + BOARD_BLOB_HEADER_SIZE;
    if (board_config_crc32(payload, length) != read_le32(blob + 12)) return BOARD_BLOB_DAMAGED;
    if (text != NULL) *text = (const char *)payload;
    if (text_length != NULL) *text_length = length;
    return BOARD_BLOB_OK;
}

size_t board_config_blob_write(const char *text, size_t text_length, uint8_t *out,
                               size_t capacity)
{
    if (text == NULL || out == NULL || capacity < BOARD_BLOB_HEADER_SIZE ||
        text_length > capacity - BOARD_BLOB_HEADER_SIZE || text_length > UINT32_MAX) {
        return 0U;
    }
    memcpy(out, BOARD_BLOB_MAGIC, 4U);
    out[4] = (uint8_t)BOARD_BLOB_VERSION;
    out[5] = (uint8_t)(BOARD_BLOB_VERSION >> 8);
    out[6] = 0U;
    out[7] = 0U;
    write_le32(out + 8, (uint32_t)text_length);
    write_le32(out + 12, board_config_crc32((const uint8_t *)text, text_length));
    memcpy(out + BOARD_BLOB_HEADER_SIZE, text, text_length);
    return BOARD_BLOB_HEADER_SIZE + text_length;
}
