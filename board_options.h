#pragma once
/* board_options.h - the wiring of one board, for the jRadio firmware.
 * Written by the wiring editor; module ESP32-S3-WROOM-1 N16R8.
 * Put it at the root of the project in place of the one there and build. */
#include "board_parts.h"
#include "board_options_guard.h"

/* The display: which panel, how it stands, and its SPI2 pins. */
#define DISPLAY DISPLAY_ILI9488_480_320
#define DISPLAY_SPI_PERIPHERAL 2
#define TFT_CS_GPIO 18
#define TFT_DC_GPIO 17
/* TFT_RESET_GPIO: the panel's RST is tied to the module's RST pad. */
#define TFT_MOSI_GPIO 11
#define TFT_SCLK_GPIO 12
#define TFT_BACKLIGHT_GPIO 14

/* The encoder and the buttons. A button that is not wired has no line. */
#define ENCODER_RIGHT_GPIO 4
#define ENCODER_LEFT_GPIO 6
#define ENCODER_BUTTON_GPIO 5
#define ENCODER_AS_BUTTONS 0

/* No infrared receiver: IR_RECEIVER_GPIO would go here. */

/* The DAC on I2S0. */
#define AUDIO_DAC DAC_PCM5102
#define I2S_DOUT_GPIO 38
#define I2S_BCLK_GPIO 21
#define I2S_LRCK_GPIO 47

/* No USB port: USB_DM_GPIO and USB_DP_GPIO would go here. */

/* microSD over SPI3. */
#define SDC_CS_GPIO 2
/* SPI3, the card's bus and the W5500's. */
#define SDC_SCK_GPIO 41
#define SDC_MISO_GPIO 40
#define SDC_MOSI_GPIO 42

/* No Bluetooth module: BLUETOOTH and the BT_UART_* lines would go here. */

/* No FM tuner: FM_TUNER and the FM_I2C_* lines would go here. */

/* No ADC: AUDIO_ADC and I2S_MCLK_GPIO would go here. */

/* No real-time clock: RTC_CHIP would go here. */

/* No light sensor: LIGHT_SENSOR would go here. */

/* No touch panel: TOUCH_CHIP would go here. */

/* Sources that need no wiring; a built-in one also has a switch in the settings. */
#define YANDEX_MUSIC FEATURE_ON
#define DLNA FEATURE_ON

/* WS2812B external strip */
#define WS2812_GPIO 1
#define WS2812_COUNT 8
#define WS2812_BRIGHTNESS 40