#include "board_display_profile.h"
#include "board_options.h"

#if DISPLAY == DISPLAY_ILI9341_320_240 || DISPLAY == DISPLAY_ILI9341_240_320

#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_lcd_ili9341.h"
#include "esp_lcd_panel_ops.h"

#include "display/board_panel.h"

static const char *TAG = "board.ili9341";

/* Adafruit_ILI9341's start-up whole - power, VCOM, frame rate, gamma - in
 * its order and before sleep-out, where the vendor driver writes its own
 * set after. Only the gamma and VCOM went over the vendor's until
 * 2026-12-05: an IPS module on the forum showed a whitish halo that took
 * fifteen minutes to fade, and Adafruit's power registers cut that to five.
 * The VCOM offset (C7) is 0x60 rather than Adafruit's 0x86: of 0x9A, 0x90,
 * 0x86, 0x80, 0x70 and 0x60 the owner found 0x80 the cleanest first and then
 * 0x60 - deep black and no halo at all, 2026-12-06 - and the bench's TN
 * module looks no worse on it. The halo fading by itself over minutes is a
 * VCOM that does not suit the glass, not the panel's power: a cheap module's
 * OTP holds no tuned value to fall back on. MADCTL, the inversion and
 * display-on are board.c's, the same register on every controller in the
 * catalogue. */
static const struct {
    uint8_t command;
    uint8_t length;
    uint8_t data[15];
    uint16_t delay_ms;
} k_init[] = {
    {0xEF, 3, {0x03, 0x80, 0x02}, 0},
    {0xCF, 3, {0x00, 0xC1, 0x30}, 0},
    {0xED, 4, {0x64, 0x03, 0x12, 0x81}, 0},
    {0xE8, 3, {0x85, 0x00, 0x78}, 0},
    {0xCB, 5, {0x39, 0x2C, 0x00, 0x34, 0x02}, 0},
    {0xF7, 1, {0x20}, 0},
    {0xEA, 2, {0x00, 0x00}, 0},
    {0xC0, 1, {0x23}, 0},
    {0xC1, 1, {0x10}, 0},
    {0xC5, 2, {0x3E, 0x28}, 0},
    {0xC7, 1, {0x60}, 0},
    {0x37, 1, {0x00}, 0},
    {0x3A, 1, {0x55}, 0},
    {0xB1, 2, {0x00, 0x18}, 0},
    {0xB6, 3, {0x08, 0x82, 0x27}, 0},
    {0xF2, 1, {0x00}, 0},
    {0x26, 1, {0x01}, 0},
    {0xE0, 15, {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E,
                0x09, 0x00}, 0},
    {0xE1, 15, {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31,
                0x36, 0x0F}, 0},
    {0x11, 0, {0}, 150},
};

/* The vendor driver is kept for its reset and its draw calls; its init is
 * not run - see k_init. */
esp_err_t board_panel_create(esp_lcd_panel_io_handle_t io,
                             esp_lcd_panel_handle_t *out_panel)
{
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = board_panel_reset_gpio(),
        .rgb_ele_order = TFT_RGB_ORDER_BGR ? LCD_RGB_ELEMENT_ORDER_BGR :
                                             LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ili9341(io, &panel_config, &panel), TAG,
                        "create ILI9341 panel failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "reset ILI9341 failed");
    vTaskDelay(pdMS_TO_TICKS(150));
    for (size_t index = 0; index < sizeof(k_init) / sizeof(k_init[0]); ++index) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, k_init[index].command,
                                                      k_init[index].length ? k_init[index].data
                                                                           : NULL,
                                                      k_init[index].length),
                            TAG, "initialize ILI9341 failed");
        if (k_init[index].delay_ms != 0U) vTaskDelay(pdMS_TO_TICKS(k_init[index].delay_ms));
    }
    *out_panel = panel;
    return ESP_OK;
}

#else

/* Not the selected panel. Keeping one declaration means the translation unit
 * is still valid C rather than empty. */
typedef int board_panel_ili9341_unselected_t;

#endif
