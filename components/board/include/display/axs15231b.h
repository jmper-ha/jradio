#pragma once

#include "board_options.h"

/* The Guition JC3248W535: an ESP32-S3 board with a 3.5" 320x480 IPS glass on
 * an AXS15231B, wired over QSPI. Lying down, so 480x320 to the firmware.
 *
 * Two things this controller will not do, both from official sources
 * (2026-12-05), and between them they decide how it is driven:
 *
 *   - it takes no row address in QSPI mode. The datasheet lists RASET, but
 *     Espressif's driver does not send it on QSPI, on the panel maker's advice,
 *     and its README says a frame goes as one bitmap or as full-width strips
 *     top to bottom from row 0 (esp-iot-solution #666). So there is no
 *     redrawing a rectangle in the middle of the glass;
 *   - it turns a picture by 90 degrees only up to 360 columns (datasheet
 *     V0.5, p.7 item 13), and this glass lying down is 480.
 *
 * So the firmware keeps the frame itself: TFT_SHADOW_FRAME. LVGL draws its
 * bands as on every other panel; board.c turns each into the glass's own
 * portrait order in a 300 KB frame in PSRAM, and once a redraw is complete
 * the whole frame goes down the bus - 307,200 bytes, about 15 ms at 40 MHz on
 * four lines. The hardware scroll is not used: the clock screensaver stands
 * still on this board (Ден, 2026-12-05). */
#define TFT_SHADOW_FRAME 1
// See board_display_present().
#define TFT_FRAME_MIN_INTERVAL_US (50 * 1000)
#define TFT_NATIVE_WIDTH 320
#define TFT_NATIVE_HEIGHT 480

/* Standing up (DISPLAY_AXS15231B_320_480) the screen is the glass's own
 * shape and the frame takes it as it is; only lying down is there a turn. */
#if DISPLAY == DISPLAY_AXS15231B_320_480
#define TFT_WIDTH 320
#define TFT_HEIGHT 480
#define BOARD_DISPLAY_PORTRAIT 1
#else
#define TFT_WIDTH 480
#define TFT_HEIGHT 320
#define BOARD_DISPLAY_PORTRAIT 0
#endif
// The turn is the firmware's (see above); MADCTL stays as the controller wakes.
#define TFT_SWAP_XY 0
/* The baseline of the user's two flips. Which way round the turn lands is
 * the first thing to check on the glass: a picture upside down is these two
 * set. */
#define TFT_MIRROR_X 0
#define TFT_MIRROR_Y 0

// ESPHome's model for this board: RGB, and no inversion asked for.
#define TFT_RGB_ORDER_BGR 0
#define TFT_INVERT_COLOR 0

#define LCD_DRAW_LINES 10

/* Espressif's QSPI default and ESPHome's for this board. The four data lines
 * and the clock are the S3's general GPIO matrix here, not SPI2's IOMUX pins. */
#define DISPLAY_PIXEL_CLOCK_HZ (40 * 1000 * 1000)
#define DISPLAY_PIN_DRIVE 2

/* The board's own wiring: the glass is behind the S3 on the same PCB, so none
 * of this is a choice. See board_parts.h. */
#define TFT_QSPI_SCLK_GPIO AXS15231B_QSPI_SCLK_GPIO
#define TFT_QSPI_D0_GPIO AXS15231B_QSPI_D0_GPIO
#define TFT_QSPI_D1_GPIO AXS15231B_QSPI_D1_GPIO
#define TFT_QSPI_D2_GPIO AXS15231B_QSPI_D2_GPIO
#define TFT_QSPI_D3_GPIO AXS15231B_QSPI_D3_GPIO

#define TFT_SCROLL_REVERSED 0

/* esp_lcd_axs15231b 2.1.1 hooks disp_on_off to a function that takes the flag
 * as "off": esp_lcd_panel_disp_on_off(panel, true) sends DISPOFF. The first
 * builds for this board lit the backlight on a black glass for exactly that
 * reason. The init table ends in DISPON, so board.c sends nothing more. */
#define TFT_SKIP_DISPON 1

#define BOARD_PANEL_NAME "AXS15231B"
