#include "board_display_profile.h"
#include "board_options.h"

#if DISPLAY == DISPLAY_AXS15231B_480_320 || DISPLAY == DISPLAY_AXS15231B_320_480

#include "esp_check.h"
#include "esp_lcd_axs15231b.h"
#include "esp_lcd_panel_ops.h"

#include "display/board_panel.h"

static const char *TAG = "board.axs15231b";

/* No vendor block at all: the controller keeps its power, VCOM and gamma in
 * OTP, written by whoever made the glass, and this only wakes it - as
 * FusionEdge does on this board, confirmed by its users. Guition's demo table
 * (and Arduino_GFX's copy of it, two bytes of 0xD0 apart) overwrites all of
 * that with values for some other batch of glass: under either the picture
 * went pale over an hour and kept ghosts of earlier screens, through a power
 * cycle too (2026-12-06) - a DC bias across the cells. ESPHome's three
 * registers left it striped.
 *
 * SWRESET first because the board has no reset line: without it registers a
 * previous firmware wrote live on for as long as the board has power. COLMOD
 * again after it, since the reset undoes the one the driver sent. */
static const axs15231b_lcd_init_cmd_t k_init[] = {
    {0x01, NULL, 0, 250},
    {0x13, NULL, 0, 0},
    {0x11, NULL, 0, 200},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x29, NULL, 0, 200},
};

esp_err_t board_panel_create(esp_lcd_panel_io_handle_t io,
                             esp_lcd_panel_handle_t *out_panel)
{
    const axs15231b_vendor_config_t vendor_config = {
        .init_cmds = k_init,
        .init_cmds_size = sizeof(k_init) / sizeof(k_init[0]),
        .flags.use_qspi_interface = 1,
    };
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = board_panel_reset_gpio(),
        .rgb_ele_order = TFT_RGB_ORDER_BGR ? LCD_RGB_ELEMENT_ORDER_BGR :
                                             LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = (void *)&vendor_config,
    };
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_axs15231b(io, &panel_config, &panel), TAG,
                        "create AXS15231B panel failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "reset AXS15231B failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "initialize AXS15231B failed");
    *out_panel = panel;
    return ESP_OK;
}

#else

typedef int board_panel_axs15231b_unselected_t;

#endif
