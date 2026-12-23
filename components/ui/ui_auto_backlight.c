#include "ui_auto_backlight.h"

#include <stddef.h>

/* log2 in 1/256ths, the mantissa taken as a straight line between powers of
 * two: at most a tenth of a bit off, under one percent of the level. No libm
 * for a number that is turned into a percentage. */
static int32_t log2_q8(uint32_t value)
{
    if (value < 1U) value = 1U;
    int32_t bits = 0;
    while ((value >> (bits + 1)) != 0U) ++bits;
    const uint64_t scaled = ((uint64_t)value << 8) >> bits;
    return bits * 256 + (int32_t)(scaled - 256U);
}

static uint8_t level_of(int32_t log_q8)
{
    const int32_t dark = log2_q8(UI_AUTO_BACKLIGHT_DARK_LUX);
    const int32_t bright = log2_q8(UI_AUTO_BACKLIGHT_BRIGHT_LUX);
    if (log_q8 <= dark) return UI_AUTO_BACKLIGHT_MIN;
    if (log_q8 >= bright) return UI_AUTO_BACKLIGHT_MAX;
    const int32_t span = (int32_t)(UI_AUTO_BACKLIGHT_MAX - UI_AUTO_BACKLIGHT_MIN);
    const int32_t level = (int32_t)UI_AUTO_BACKLIGHT_MIN +
                          ((log_q8 - dark) * span + (bright - dark) / 2) / (bright - dark);
    return (uint8_t)level;
}

static int32_t middle_of(int32_t a, int32_t b, int32_t c)
{
    if (a > b) {
        const int32_t swap = a;
        a = b;
        b = swap;
    }
    // a <= b now: c below a, above b, or between.
    if (c < a) return a;
    if (c > b) return b;
    return c;
}

void ui_auto_backlight_reset(ui_auto_backlight_t *auto_backlight)
{
    if (auto_backlight == NULL) return;
    *auto_backlight = (ui_auto_backlight_t){0};
}

uint8_t ui_auto_backlight_target(uint32_t lux)
{
    return level_of(log2_q8(lux));
}

bool ui_auto_backlight_update(ui_auto_backlight_t *auto_backlight, uint32_t lux)
{
    if (auto_backlight == NULL) return false;
    const int32_t reading = log2_q8(lux);
    if (!auto_backlight->primed) {
        auto_backlight->primed = true;
        auto_backlight->recent_q8[0] = reading;
        auto_backlight->recent_q8[1] = reading;
        auto_backlight->smoothed_q8 = reading;
        auto_backlight->level = level_of(reading);
        return true;
    }
    const int32_t middle = middle_of(auto_backlight->recent_q8[0], auto_backlight->recent_q8[1], reading);
    auto_backlight->recent_q8[0] = auto_backlight->recent_q8[1];
    auto_backlight->recent_q8[1] = reading;
    auto_backlight->smoothed_q8 += (middle - auto_backlight->smoothed_q8) / 4;
    const uint8_t target = level_of(auto_backlight->smoothed_q8);
    const uint8_t level = auto_backlight->level;
    if (target == level) return false;
    const unsigned distance = target > level ? (unsigned)(target - level) : (unsigned)(level - target);
    /* The ends are let through under the dead band: the smoothing comes to
     * rest a step or two short of them, and a dark room left at 7 instead of
     * 5 is the level nobody asked for. */
    const bool end = target == UI_AUTO_BACKLIGHT_MIN || target == UI_AUTO_BACKLIGHT_MAX;
    if (distance < UI_AUTO_BACKLIGHT_DEADBAND && !end) return false;
    auto_backlight->level = target;
    return true;
}

uint8_t ui_auto_backlight_level(const ui_auto_backlight_t *auto_backlight, uint8_t fallback)
{
    if (auto_backlight == NULL || !auto_backlight->primed) return fallback;
    return auto_backlight->level;
}
