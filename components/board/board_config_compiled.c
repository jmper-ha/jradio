#include "board_config.h"

#include <stdio.h>

#include "board_options.h"
// For its defaults: a button left out is "not wired", and BUTTON_F2_GPIO is
// still read as the quick-menu button's older name.
#include "board_input.h"

/* The board this firmware was built for, out of board_options.h: what every
 * key a board.csv leaves out falls back to, and what the whole board falls
 * back to when the partition is empty or does not pass the rules.
 *
 * Every optional line of the header is optional here in the same way: a
 * #define that is missing is a part that is not fitted. */

#ifdef TFT_RESET_GPIO
#define COMPILED_TFT_RESET TFT_RESET_GPIO
#else
// Left out, the panel's RST is tied to the module's reset pad.
#define COMPILED_TFT_RESET BOARD_PIN_RESET
#endif

#define PIN(value) ((int8_t)(value))

void board_config_compiled(board_config_t *config)
{
    board_config_clear(config);
#ifdef DISPLAY
    config->display = (uint8_t)DISPLAY;
#endif
    config->tft_cs = PIN(TFT_CS_GPIO);
    config->tft_dc = PIN(TFT_DC_GPIO);
    config->tft_reset = PIN(COMPILED_TFT_RESET);
    config->tft_backlight = PIN(TFT_BACKLIGHT_GPIO);

    config->encoder_right = PIN(ENCODER_RIGHT_GPIO);
    config->encoder_left = PIN(ENCODER_LEFT_GPIO);
    config->encoder_button = PIN(ENCODER_BUTTON_GPIO);
    // Always on (board_options.h); kept in the record for the files' sake.
    config->encoder_pullups = 1U;
    config->encoder_buttons = ENCODER_AS_BUTTONS ? 1U : 0U;
#if defined(ENCODER2_RIGHT_GPIO) && defined(ENCODER2_LEFT_GPIO) && defined(ENCODER2_BUTTON_GPIO)
    config->encoder2_right = PIN(ENCODER2_RIGHT_GPIO);
    config->encoder2_left = PIN(ENCODER2_LEFT_GPIO);
    config->encoder2_button = PIN(ENCODER2_BUTTON_GPIO);
#endif
#ifdef BUTTON_SLEEP_GPIO
    config->button_sleep = PIN(BUTTON_SLEEP_GPIO);
#endif
#ifdef BUTTON_QUICK_MENU_GPIO
    config->button_quick_menu = PIN(BUTTON_QUICK_MENU_GPIO);
#endif
#ifdef BUTTON_PREV_GPIO
    config->button_prev = PIN(BUTTON_PREV_GPIO);
#endif
#ifdef BUTTON_NEXT_GPIO
    config->button_next = PIN(BUTTON_NEXT_GPIO);
#endif
    config->buttons_pullups = 1U;
#ifdef IR_RECEIVER_GPIO
    config->ir_receiver = PIN(IR_RECEIVER_GPIO);
#endif

#ifdef AUDIO_DAC
    config->dac = (uint8_t)AUDIO_DAC;
#endif
#if defined(AUDIO_DAC) && AUDIO_DAC == DAC_ES8311
#ifdef ES8311_I2C_ADDRESS
    config->dac_address = (uint8_t)ES8311_I2C_ADDRESS;
#else
    config->dac_address = 0x18U;  // CE low, the ES3C28P's
#endif
    config->i2s0_mclk = PIN(I2S_MCLK_GPIO);
#if defined(FM_I2C_SDA_GPIO) && defined(FM_I2C_SCL_GPIO)
    config->i2c0_sda = PIN(FM_I2C_SDA_GPIO);
    config->i2c0_scl = PIN(FM_I2C_SCL_GPIO);
#endif
#endif
#if defined(AUDIO_DAC) && AUDIO_DAC == DAC_SSM3582
#ifdef SSM3582_I2C_ADDRESS
    config->dac_address = (uint8_t)SSM3582_I2C_ADDRESS;
#endif
#ifdef SSM3582_GAIN_DB
    config->dac_gain = SSM3582_GAIN_DB >= 21 ? 3U : SSM3582_GAIN_DB >= 19 ? 2U
                       : SSM3582_GAIN_DB >= 16 ? 1U : 0U;
#endif
    // Its control is on I2C0, under the tuner's pin names - as for the clock.
#if defined(FM_I2C_SDA_GPIO) && defined(FM_I2C_SCL_GPIO)
    config->i2c0_sda = PIN(FM_I2C_SDA_GPIO);
    config->i2c0_scl = PIN(FM_I2C_SCL_GPIO);
#endif
#endif
    config->i2s0_bclk = PIN(I2S_BCLK_GPIO);
    config->i2s0_lrck = PIN(I2S_LRCK_GPIO);
    config->i2s0_dout = PIN(I2S_DOUT_GPIO);
#ifdef AUDIO_DAC_MUTE_GPIO
    config->dac_mute = PIN(AUDIO_DAC_MUTE_GPIO);
#endif
#ifdef AUDIO_SPDIF_GPIO
    config->spdif_out = PIN(AUDIO_SPDIF_GPIO);
#endif
#if defined(AUDIO_DAC_MONO) && AUDIO_DAC_MONO
    config->dac_mono = 1U;
#endif
#ifdef AUDIO_AMP_GPIO
    config->amp_enable = PIN(AUDIO_AMP_GPIO);
#endif
#ifdef AUDIO_AMP_ON_LEVEL
    config->amp_on_level = AUDIO_AMP_ON_LEVEL ? 1U : 0U;
#else
    config->amp_on_level = 1U;
#endif
#ifdef PERIPHERAL_POWER_GPIO
    config->peripheral_power = PIN(PERIPHERAL_POWER_GPIO);
#endif
#ifdef PERIPHERAL_POWER_ON_LEVEL
    config->peripheral_power_on_level = PERIPHERAL_POWER_ON_LEVEL ? 1U : 0U;
#else
    config->peripheral_power_on_level = 1U;
#endif

#if defined(USB_DP_GPIO) && defined(USB_DM_GPIO)
    config->usb_dp = PIN(USB_DP_GPIO);
    config->usb_dm = PIN(USB_DM_GPIO);
#endif
#ifdef SDC_CS_GPIO
    config->sd_cs = PIN(SDC_CS_GPIO);
#endif
    // The bus's pins: the card's and the W5500's alike.
#if defined(SDC_CS_GPIO) || defined(ETH_W5500_CS_GPIO)
    config->spi3_sclk = PIN(SDC_SCK_GPIO);
    config->spi3_mosi = PIN(SDC_MOSI_GPIO);
    config->spi3_miso = PIN(SDC_MISO_GPIO);
#endif
#ifdef ETH_W5500_CS_GPIO
    config->eth_cs = PIN(ETH_W5500_CS_GPIO);
#ifdef ETH_W5500_INT_GPIO
    config->eth_int = PIN(ETH_W5500_INT_GPIO);
#endif
#ifdef ETH_W5500_RST_GPIO
    config->eth_rst = PIN(ETH_W5500_RST_GPIO);
#elif defined(ETH_W5500_RST_TO_EN) && ETH_W5500_RST_TO_EN
    config->eth_rst = BOARD_PIN_RESET;
#endif
#endif
#if defined(BLUETOOTH) && BLUETOOTH == BLUETOOTH_JRADIO_BT
    config->bluetooth = BLUETOOTH_JRADIO_BT;
    config->uart1_tx = PIN(BT_UART_TX_GPIO);
    config->uart1_rx = PIN(BT_UART_RX_GPIO);
#ifdef BT_I2S_DIN_GPIO
    config->bt_din = PIN(BT_I2S_DIN_GPIO);
#endif
#endif
#if defined(FM_TUNER) && FM_TUNER == FM_TUNER_RDA5807
    config->fm_tuner = FM_TUNER_RDA5807;
    config->i2c0_sda = PIN(FM_I2C_SDA_GPIO);
    config->i2c0_scl = PIN(FM_I2C_SCL_GPIO);
#if defined(FM_I2S_PERIPHERAL) && defined(I2S_DIN_GPIO)
    config->fm_i2s = (uint8_t)FM_I2S_PERIPHERAL;
    config->i2s0_din = PIN(I2S_DIN_GPIO);
#endif
#endif
/* The clock shares I2C0 with the tuner, so its pins are the same two
 * defines; a board with a clock and no tuner names them all the same. */
#if defined(RTC_CHIP) && (RTC_CHIP == RTC_CHIP_DS3231 || RTC_CHIP == RTC_CHIP_DS1307)
    config->rtc = (uint8_t)RTC_CHIP;
#if defined(FM_I2C_SDA_GPIO) && defined(FM_I2C_SCL_GPIO)
    config->i2c0_sda = PIN(FM_I2C_SDA_GPIO);
    config->i2c0_scl = PIN(FM_I2C_SCL_GPIO);
#endif
#endif
/* And so does the light sensor. */
#if defined(LIGHT_SENSOR) && LIGHT_SENSOR == LIGHT_SENSOR_BH1750
    config->light_sensor = (uint8_t)LIGHT_SENSOR;
#ifdef LIGHT_SENSOR_I2C_ADDRESS
    config->light_address = (uint8_t)LIGHT_SENSOR_I2C_ADDRESS;
#endif
#if defined(FM_I2C_SDA_GPIO) && defined(FM_I2C_SCL_GPIO)
    config->i2c0_sda = PIN(FM_I2C_SDA_GPIO);
    config->i2c0_scl = PIN(FM_I2C_SCL_GPIO);
#endif
#endif
/* And so does the touch panel. */
#if defined(TOUCH_CHIP) && (TOUCH_CHIP == TOUCH_CHIP_FT6336U || TOUCH_CHIP == TOUCH_CHIP_AXS15231B)
    config->touch = (uint8_t)TOUCH_CHIP;
#if defined(TOUCH_INT_GPIO)
    config->touch_int = PIN(TOUCH_INT_GPIO);
#endif
#if defined(FM_I2C_SDA_GPIO) && defined(FM_I2C_SCL_GPIO)
    config->i2c0_sda = PIN(FM_I2C_SDA_GPIO);
    config->i2c0_scl = PIN(FM_I2C_SCL_GPIO);
#endif
#endif
#if defined(AUDIO_ADC) && AUDIO_ADC == AUDIO_ADC_PCM1808
    config->adc = AUDIO_ADC_PCM1808;
    config->i2s0_din = PIN(I2S_DIN_GPIO);
    config->i2s0_mclk = PIN(I2S_MCLK_GPIO);
#endif
#if defined(YANDEX_MUSIC)
    config->yandex_music = YANDEX_MUSIC == FEATURE_ON ? 1U : 0U;
#endif
#if defined(DLNA)
    config->dlna = DLNA == FEATURE_ON ? 1U : 0U;
#endif
}
