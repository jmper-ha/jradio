#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

#include "ui_layout.h"
#include "ui_minimal_parts.h"
#include "ui_text_scroll.h"

/* A list in the minimal style: the menu, the station list, the settings.
 *
 * Like the player, an opaque panel over the classic screen it replaces, so
 * every "is this screen up" in ui.c keeps its answer. The rows are drawn from
 * what ui.c hands in - which item stands in which row is the screen's model's
 * business, not the list's.
 *
 * A row is, left to right: the dot of the row that plays, in the margin; a
 * lead (a station's number, or a folder's mark); its text; and at the right
 * end a note. The row under the cursor is
 * raised: a darker ground, an accent stripe at the left edge, the text white
 * and a step larger, and travelling when it is too long to read whole - only
 * that one, as a screen of marquees at once is unreadable. The rest are grey,
 * and a row that cannot be used now is dimmer still. A thin bar at the right
 * edge says where the window stands in a list longer than the screen. */

#define UI_MIN_LIST_ROWS_MAX 12
_Static_assert(UI_MIN_LIST_ROWS <= UI_MIN_LIST_ROWS_MAX,
               "a minimal list shows more rows than UI_MIN_LIST_ROWS_MAX keeps");

typedef enum {
    UI_MIN_ROW_HIDDEN = 0,
    UI_MIN_ROW_NORMAL,
    UI_MIN_ROW_SELECTED,
    // Shown, but it cannot be used now - a source with no network under it.
    UI_MIN_ROW_DISABLED,
    UI_MIN_ROW_SELECTED_DISABLED,
} ui_min_row_state_t;

typedef struct {
    ui_min_row_state_t state;
    const char *text;
    // At the right, in the accent and in capitals: "ИГРАЕТ". NULL for none.
    const char *note;
    /* Or a setting's value there instead, in the accent in the row's own
     * face - a value is read, not glanced at like a note. */
    const char *value;
    // The lead, one or the other: a number in grey, or an LVGL symbol glyph.
    const char *number;
    const char *mark;
    // The accent dot in the left margin: the row that plays.
    bool dot;
} ui_min_row_t;

typedef struct {
    lv_obj_t *panel;
    ui_min_status_t status;
    lv_obj_t *rows[UI_MIN_LIST_ROWS_MAX];
    // The text's clip box, which the text travels inside when it is too long.
    lv_obj_t *views[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *texts[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *leads[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *notes[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *dots[UI_MIN_LIST_ROWS_MAX];
    ui_min_row_state_t states[UI_MIN_LIST_ROWS_MAX];
    // The lead's kind last drawn per row: 0 none, 1 number, 2 mark.
    uint8_t lead_kinds[UI_MIN_LIST_ROWS_MAX];
    // Whether a row's right end holds a value rather than a note.
    bool values[UI_MIN_LIST_ROWS_MAX];
    size_t row_count;
    lv_obj_t *stripe;
    // A sentence in place of the rows, when there is nothing to list yet.
    lv_obj_t *message_box;
    lv_obj_t *message;
    lv_obj_t *track;
    lv_obj_t *thumb;
    size_t scroll_top;
    size_t scroll_total;
    // The travelling row's start and last offset.
    uint32_t scroll_started_ms;
    int32_t scroll_x;
    uint32_t now_ms;
} ui_min_list_t;

void ui_min_list_create(ui_min_list_t *list, lv_obj_t *screen);

/* With fewer rows than fit, for a screen that keeps a line of its own under
 * them - the settings' address band. */
void ui_min_list_create_rows(ui_min_list_t *list, lv_obj_t *screen, size_t rows);

// How many rows the list was built with.
size_t ui_min_list_rows(const ui_min_list_t *list);

// Whether the list was built - the minimal style was chosen at this boot.
/* After ui_min_set_palette: the rows' colours, which follow their state, set
 * again in the new theme. */
void ui_min_list_repaint(ui_min_list_t *list);
bool ui_min_list_active(const ui_min_list_t *list);

/* Puts the panel up or takes it down, for a screen that is a list only some
 * of the time - Yandex shows a code to link the account in the same place. */
void ui_min_list_set_shown(ui_min_list_t *list, bool shown);

/* Puts a sentence in place of the rows - "loading the stations" - or, with
 * NULL, takes it away and shows the rows again. "" clears the rows without a
 * sentence, for a screen that draws its own thing there. */
void ui_min_list_set_message(ui_min_list_t *list, const char *text);

// The screen's name, in the status row; in capitals, as the style writes it.
void ui_min_list_set_title(ui_min_list_t *list, const char *title);

void ui_min_list_set_row(ui_min_list_t *list, size_t row, const ui_min_row_t *content);

/* Where the window stands: the cursor at `position` of `total` items. A list
 * that fits has no bar. */
void ui_min_list_set_scroll(ui_min_list_t *list, size_t position, size_t total);

void ui_min_list_update_status(ui_min_list_t *list, const ui_minimal_status_t *status);

// Moves the selected row's text one frame, when it is too long to read whole.
void ui_min_list_tick(ui_min_list_t *list, ui_text_scroll_mode_t mode, uint32_t now_ms);

// A row's object, for ui.c's touch to find where the rows stand.
lv_obj_t *ui_min_list_row(const ui_min_list_t *list, size_t row);

// The scroll bar's track, for the touch to find it; NULL without the list.
lv_obj_t *ui_min_list_bar(const ui_min_list_t *list);
