#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The backlight following the room: a light sensor's reading, in lux, turned
 * into the panel's level - UI_AUTO_BACKLIGHT_MIN in the dark, 100 in the
 * brightest light - while the switch on the web settings page is on. The
 * manual level is left alone underneath and comes back when it is off
 * (Ден, 2026-12-23).
 *
 * On a log scale, as the eye sees it: a lamp switched on in a dark room is a
 * far bigger change than a second one in a lit room, for the same lux. A
 * reading unlike both of the two before it is passed over (the middle of the
 * three is taken), so a hand passing over the sensor does not blink the
 * panel; what is left is smoothed over about a second, and the level moves
 * only when it would move by
 * UI_AUTO_BACKLIGHT_DEADBAND or more - or reaches either end - so a room on
 * the edge between two levels does not flicker between them. Pure, and
 * tested on the host. */

#define UI_AUTO_BACKLIGHT_MIN 5U
#define UI_AUTO_BACKLIGHT_MAX 100U
// At or below this the panel is at its lowest, at or above it at its highest.
#define UI_AUTO_BACKLIGHT_DARK_LUX 1U
#define UI_AUTO_BACKLIGHT_BRIGHT_LUX 1000U
#define UI_AUTO_BACKLIGHT_DEADBAND 3U
/* How often a reading is taken: the BH1750 measures for 120 ms, and four a
 * second with a quarter of the way each time is the second of smoothing. */
#define UI_AUTO_BACKLIGHT_PERIOD_MS 250U

typedef struct {
    bool primed;
    // The readings' log2, in 1/256ths: the last two, and smoothed.
    int32_t recent_q8[2];
    int32_t smoothed_q8;
    uint8_t level;
} ui_auto_backlight_t;

void ui_auto_backlight_reset(ui_auto_backlight_t *auto_backlight);

// The level a steady reading settles at.
uint8_t ui_auto_backlight_target(uint32_t lux);

/* One reading. The first one after a reset is taken as it is, so the panel is
 * right at once when the switch goes on; after that the smoothing and the
 * dead band apply. True when the level changed. */
bool ui_auto_backlight_update(ui_auto_backlight_t *auto_backlight, uint32_t lux);

// The level to show, or `fallback` before any reading.
uint8_t ui_auto_backlight_level(const ui_auto_backlight_t *auto_backlight, uint8_t fallback);
