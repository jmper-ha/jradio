#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "lvgl.h"

#include "ui_layout.h"
#include "ui_minimal_parts.h"

/* A list in the minimal style: the menu, the station list, the settings.
 *
 * Like the player, an opaque panel over the classic screen it replaces, so
 * every "is this screen up" in ui.c keeps its answer. The rows are drawn from
 * what ui.c hands in - which item stands in which row is the screen's model's
 * business, not the list's.
 *
 * A row is its text on the left and a note on the right. The row under the
 * cursor is raised: a darker ground, an accent stripe at the left edge, the
 * text white and a step larger. The rest are grey, and a row that cannot be
 * used now is dimmer still. A thin bar at the right edge says where the
 * window stands in a list longer than the screen. */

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
    lv_obj_t *panel;
    ui_min_status_t status;
    lv_obj_t *rows[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *texts[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *notes[UI_MIN_LIST_ROWS_MAX];
    ui_min_row_state_t states[UI_MIN_LIST_ROWS_MAX];
    lv_obj_t *stripe;
    lv_obj_t *track;
    lv_obj_t *thumb;
    size_t scroll_top;
    size_t scroll_total;
} ui_min_list_t;

void ui_min_list_create(ui_min_list_t *list, lv_obj_t *screen);

// Whether the list was built - the minimal style was chosen at this boot.
bool ui_min_list_active(const ui_min_list_t *list);

// The screen's name, in the status row; in capitals, as the style writes it.
void ui_min_list_set_title(ui_min_list_t *list, const char *title);

void ui_min_list_set_row(ui_min_list_t *list, size_t row, ui_min_row_state_t state,
                         const char *text, const char *note);

/* Where the window stands: `top` of `total` items, UI_MIN_LIST_ROWS at a
 * time. A list that fits has no bar. */
void ui_min_list_set_scroll(ui_min_list_t *list, size_t top, size_t total);

void ui_min_list_update_status(ui_min_list_t *list, const ui_minimal_status_t *status);

// A row's object, for ui.c's touch to find where the rows stand.
lv_obj_t *ui_min_list_row(const ui_min_list_t *list, size_t row);
