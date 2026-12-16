#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

/* What the minimal style's screens share: its colours, its status row and
 * the few ways it makes an object. The player (ui_minimal.c) and the lists
 * (ui_minimal_list.c) are drawn from these, so a row of one and a row of the
 * other cannot drift apart. Not for the classic screens. */

/* The style's own colours. Fixed here until the themes are split per style:
 * the classic themes' roles were chosen for a different screen and do not
 * map onto this one. The greys are the ones the bench probe settled on
 * (2026-12-15) - the mockups' were "pale, barely readable" on the glass. */
#define UI_MIN_COLOR_GROUND 0x0b0b0cU
#define UI_MIN_COLOR_TEXT 0xf2f2efU
#define UI_MIN_COLOR_ARTIST 0xd8d8d4U
#define UI_MIN_COLOR_STATION 0xb8b8b4U
#define UI_MIN_COLOR_CAPTION 0xa8a8a4U
#define UI_MIN_COLOR_DIM 0x9a9a96U
#define UI_MIN_COLOR_ACCENT 0xffb347U
#define UI_MIN_COLOR_PARAMS 0xe8a443U
#define UI_MIN_COLOR_RULE 0x262625U
#define UI_MIN_COLOR_BUFFER 0x6a6a66U
#define UI_MIN_COLOR_CELL_ON 0x6a6a66U
#define UI_MIN_COLOR_CELL_OFF 0x1c1c1bU
#define UI_MIN_COLOR_BAR_OFF 0x333331U
// A mark that is off - mono, no RDS - stays in its place in this, so the row does not shift.
#define UI_MIN_COLOR_MARK_OFF 0x4a4a47U
// The classic style's colours for where the sound goes, kept so a speaker reads the same.
#define UI_MIN_COLOR_BLUETOOTH 0x4f9cffU
#define UI_MIN_COLOR_SPDIF 0xffb347U

#define UI_MIN_WIFI_BARS 4

/* The status row's readings, gathered once by ui.c for whichever minimal
 * screen is up. */
typedef struct {
    const char *clock;
    // Empty while there is no weather to show.
    const char *temperature;
    uint8_t wifi_bars;
} ui_minimal_status_t;

typedef struct {
    // The left end, with the name in it; a screen may add marks after it.
    lv_obj_t *left;
    lv_obj_t *title;
    lv_obj_t *wifi;
    lv_obj_t *temperature;
    lv_obj_t *clock;
    uint8_t wifi_bars;
} ui_min_status_t;

void ui_min_status_create(ui_min_status_t *status, lv_obj_t *panel);
void ui_min_status_update(ui_min_status_t *status, const ui_minimal_status_t *input);

/* Set only on a change: a label rewritten with its own text still redraws,
 * and these run every pass. */
void ui_min_set_text(lv_obj_t *label, const char *text);
void ui_min_set_hidden(lv_obj_t *object, bool hidden);
/* Bare and not clickable: the touch is ui.c's, worked out from where these
 * stand, and an object that took the press would end it here. */
lv_obj_t *ui_min_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h);
lv_obj_t *ui_min_fill_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h,
                          uint32_t colour);
lv_obj_t *ui_min_label(lv_obj_t *parent, const lv_font_t *font, uint32_t colour);
