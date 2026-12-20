#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "ui_theme.h"

/* What the minimal style's screens share: its colours, its status row and
 * the few ways it makes an object. The player (ui_minimal.c) and the lists
 * (ui_minimal_list.c) are drawn from these, so a row of one and a row of the
 * other cannot drift apart. Not for the classic screens. */

/* The style's colours, read from its theme when they are used: a colour a
 * draw callback or an update picks is always the theme in force. Those given
 * an object when it is built go through the shared styles below instead, so a
 * new theme rewrites a style rather than every create function running again.
 * Its own theme, not the classic one's roles - those were chosen for a
 * different screen and do not map onto this one. */
#define UI_MIN_COLOR_GROUND ui_min_rgb(UI_MIN_ROLE_GROUND)
#define UI_MIN_COLOR_TEXT ui_min_rgb(UI_MIN_ROLE_TEXT)
#define UI_MIN_COLOR_ARTIST ui_min_rgb(UI_MIN_ROLE_ARTIST)
#define UI_MIN_COLOR_STATION ui_min_rgb(UI_MIN_ROLE_STATION)
#define UI_MIN_COLOR_CAPTION ui_min_rgb(UI_MIN_ROLE_CAPTION)
#define UI_MIN_COLOR_DIM ui_min_rgb(UI_MIN_ROLE_DIM)
#define UI_MIN_COLOR_ACCENT ui_min_rgb(UI_MIN_ROLE_ACCENT)
#define UI_MIN_COLOR_PARAMS ui_min_rgb(UI_MIN_ROLE_PARAMS)
#define UI_MIN_COLOR_RULE ui_min_rgb(UI_MIN_ROLE_RULE)
#define UI_MIN_COLOR_BUFFER ui_min_rgb(UI_MIN_ROLE_BUFFER)
#define UI_MIN_COLOR_CELL_ON ui_min_rgb(UI_MIN_ROLE_SPECTRUM)
#define UI_MIN_COLOR_CELL_OFF ui_min_rgb(UI_MIN_ROLE_CELL_OFF)
#define UI_MIN_COLOR_BAR_OFF ui_min_rgb(UI_MIN_ROLE_BAR_OFF)
// A mark that is off - mono, no RDS - stays in its place in this, so the row does not shift.
#define UI_MIN_COLOR_MARK_OFF ui_min_rgb(UI_MIN_ROLE_MARK_OFF)
#define UI_MIN_COLOR_ROW_SELECTED ui_min_rgb(UI_MIN_ROLE_ROW_SELECTED)
#define UI_MIN_COLOR_ROW_TEXT ui_min_rgb(UI_MIN_ROLE_ROW_TEXT)
#define UI_MIN_COLOR_LEAD ui_min_rgb(UI_MIN_ROLE_LEAD)
/* The classic style's colour for the speaker, kept so it reads the same, and
 * in no theme: Bluetooth is blue whatever the ground is. S/PDIF was the
 * accent there and is here. */
#define UI_MIN_COLOR_BLUETOOTH 0x4f9cffU
#define UI_MIN_COLOR_SPDIF UI_MIN_COLOR_ACCENT

uint32_t ui_min_rgb(ui_min_role_t role);
/* The theme in force. Set before the first minimal object is made; set again,
 * it rewrites the shared styles and says whether anything changed - what an
 * object was given locally is its owner's to set again. */
bool ui_min_set_palette(const ui_min_palette_t *palette);

typedef enum {
    UI_MIN_PAINT_TEXT = 0,
    UI_MIN_PAINT_BG,
    UI_MIN_PAINT_BORDER,
    UI_MIN_PAINT_RECOLOR,
    UI_MIN_PAINT_COUNT,
} ui_min_paint_t;

// A colour that follows the theme, for a part that never changes it.
void ui_min_paint(lv_obj_t *object, ui_min_paint_t paint, ui_min_role_t role);

#define UI_MIN_WIFI_BARS 4

/* The one mark before the temperature, as on the standard strip: the sleep
 * timer's crescent with what is left of it, or the alarm's bell. */
typedef enum {
    UI_MIN_MARK_NONE = 0,
    UI_MIN_MARK_ALARM,
    UI_MIN_MARK_SLEEP,
} ui_min_mark_t;

/* The status row's readings, gathered once by ui.c for whichever minimal
 * screen is up. */
typedef struct {
    const char *clock;
    // Empty while there is no weather to show.
    const char *temperature;
    uint8_t wifi_bars;
    // On the cable: a socket in the bars' place.
    bool wired;
    ui_min_mark_t mark;
    // The timer's minutes (or ":45" seconds); empty beside the bell.
    const char *mark_text;
} ui_minimal_status_t;

typedef struct {
    // The left end, with the name in it; a screen may add marks after it.
    lv_obj_t *left;
    lv_obj_t *title;
    lv_obj_t *wifi;
    lv_obj_t *temperature;
    lv_obj_t *clock;
    lv_obj_t *mark;
    lv_obj_t *mark_text;
    uint8_t wifi_bars;
    bool wired;
    ui_min_mark_t mark_shown;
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
                          ui_min_role_t role);
lv_obj_t *ui_min_label(lv_obj_t *parent, const lv_font_t *font, ui_min_role_t role);
