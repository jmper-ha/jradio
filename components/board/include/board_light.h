#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The ambient light sensor the wiring names (`light_sensor` in board.csv,
 * LIGHT_SENSOR in board_options.h): a BH1750 on I2C0, measuring on its own
 * all the time once it is told to, so a read only collects the last result.
 *
 * What the reading does to the backlight is ui_auto_backlight.c's. */

/* The light in lux, 0..54612. False when the wiring has no sensor or it did
 * not answer; the next call sets it up again, so one that lost its supply
 * (the peripheral rail, a loose wire) comes back on its own. */
bool board_light_read_lux(uint32_t *lux);
