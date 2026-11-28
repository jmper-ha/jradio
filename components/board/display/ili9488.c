#include "board_display_profile.h"
#include "board_options.h"

#if DISPLAY == DISPLAY_ILI9488_480_320 || DISPLAY == DISPLAY_ILI9488_320_480

#include "esp_check.h"
#include "esp_lcd_ili9488.h"
#include "esp_lcd_panel_ops.h"

#include "display/board_panel.h"

static const char *TAG = "board.ili9488";

/* Reset and init are the vendor driver's own sequence. Two arguments here are
 * not the shape the other panels' create functions have, and both are forced
 * by the same fact - this controller takes only 18-bit colour over SPI:
 *
 * - bits_per_pixel is 18, and passing 16 is not a smaller picture but a driver
 *   that sends two bytes where the panel expects three, which puts noise on
 *   the glass rather than an error in the log;
 * - the driver converts RGB565 to RGB666 into a buffer of its own, and that
 *   buffer's size is ours to choose. It has to hold a whole band, because a
 *   band is what board.c hands over in one call, and the driver takes it from
 *   MALLOC_CAP_DMA - internal SRAM - at three bytes a pixel. LCD_DRAW_LINES is
 *   set to ten in this panel's profile for exactly that reason.
 *
 * The start-up is the driver's IPS one, on every glass. The default writes
 * power, VCOM and gamma for a TN glass, and on a forum user's 4.0" IPS module
 * (LiangHaoCai, red board) that drew a pale halo and a ghost of the previous
 * screen over anything but black. Three builds were tried there on 2026-11-26:
 * the module's own OTP values changed nothing, LovyanGFX's Panel_ILI9488 list
 * was worse, and the IPS one - the bytes of LovyanGFX's Panel_ILI9488IPS -
 * cured it (his word, 2026-11-28). The bench's TN glass, photographed under
 * both, looks the same either way, so one start-up serves both glasses and
 * nobody has to know which one they bought.
 *
 * Two things that start-up does besides are not the glass's business and are
 * taken back. It sends INVON: the inversion below sends INVOFF again unless
 * the profile asks for it, so a TN glass looks as it always has and an IPS
 * one takes the "invert colours" switch, as it does on yoRadio. And it sets
 * SS in 0xB6, which turns the source lines round: TFT_PANEL_MIRRORS_X in this
 * panel's profile has board.c undo that with MX.
 *
 * The rotation is not set here on purpose - MADCTL is the same register on
 * every controller in the catalogue, so board.c applies TFT_SWAP_XY and the
 * mirror baseline once for all of them. Worth knowing while reading that code
 * against a MADCTL dump: this driver inverts the sense of mirror_x, clearing
 * the MX bit for true where the ILI9341's sets it. It cancels out, because the
 * baseline in this panel's profile was measured through the same call. */
esp_err_t board_panel_create(esp_lcd_panel_io_handle_t io,
                             esp_lcd_panel_handle_t *out_panel)
{
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = board_panel_reset_gpio(),
        .rgb_ele_order = TFT_RGB_ORDER_BGR ? LCD_RGB_ELEMENT_ORDER_BGR :
                                             LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 18,
    };
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ili9488_ips(io, &panel_config,
                                                      TFT_WIDTH * LCD_DRAW_LINES,
                                                      &panel), TAG,
                        "create ILI9488 panel failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "reset ILI9488 failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "initialize ILI9488 failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, TFT_INVERT_COLOR), TAG,
                        "set ILI9488 inversion failed");
    *out_panel = panel;
    return ESP_OK;
}

#else

/* Not the selected panel. Keeping one declaration means the translation unit
 * is still valid C rather than empty. */
typedef int board_panel_ili9488_unselected_t;

#endif
