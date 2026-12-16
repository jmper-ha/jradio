#include "ui_minimal_list.h"

#include <string.h>

#include "ui_fonts.h"

#define UI_MIN_COLOR_ROW_SELECTED 0x161615U
// The list's rows read lighter than the mockup's: its grey was pale on the glass.
#define UI_MIN_COLOR_ROW_TEXT 0xc8c8c4U
#define UI_MIN_COLOR_ROW_DISABLED 0x6a6a66U
#define UI_MIN_COLOR_TRACK 0x1e1e1dU
#define UI_MIN_COLOR_THUMB 0x5a5a57U

/* The scroll bar in the right margin, clear of the rows' notes. */
#define UI_MIN_LIST_BAR_W 2
#define UI_MIN_LIST_BAR_X (TFT_WIDTH - UI_MIN_PAD_X / 2 - UI_MIN_LIST_BAR_W)
#define UI_MIN_LIST_H (UI_MIN_LIST_ROWS * UI_MIN_LIST_ROW_H)
// The stripe stops short of the row's edges, as on the mockups.
#define UI_MIN_LIST_STRIPE_INSET (UI_MIN_LIST_ROW_H / 5)
#define UI_MIN_LIST_STRIPE_W 3

void ui_min_list_create(ui_min_list_t *list, lv_obj_t *screen)
{
    if (list == NULL || screen == NULL || list->panel != NULL) return;
    list->panel = ui_min_fill_box(screen, 0, 0, TFT_WIDTH, TFT_HEIGHT, UI_MIN_COLOR_GROUND);
    ui_min_status_create(&list->status, list->panel);

    for (size_t row = 0; row < UI_MIN_LIST_ROWS; ++row) {
        lv_obj_t *box = ui_min_fill_box(list->panel, 0,
                                        UI_MIN_LIST_Y + (int32_t)row * UI_MIN_LIST_ROW_H,
                                        TFT_WIDTH, UI_MIN_LIST_ROW_H, UI_MIN_COLOR_GROUND);
        list->rows[row] = box;
        list->texts[row] = ui_min_label(box, UI_MIN_FONT_BODY, UI_MIN_COLOR_ROW_TEXT);
        lv_label_set_long_mode(list->texts[row], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(list->texts[row], UI_MIN_W);
        lv_obj_align(list->texts[row], LV_ALIGN_LEFT_MID, UI_MIN_PAD_X, 0);
        list->notes[row] = ui_min_label(box, UI_MIN_FONT_CAPTION, UI_MIN_COLOR_ACCENT);
        lv_obj_set_style_text_letter_space(list->notes[row], 1, 0);
        lv_obj_align(list->notes[row], LV_ALIGN_RIGHT_MID, -UI_MIN_PAD_X, 0);
        lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
        list->states[row] = UI_MIN_ROW_HIDDEN;
    }
    list->stripe = ui_min_fill_box(list->panel, 0, 0, UI_MIN_LIST_STRIPE_W,
                                   UI_MIN_LIST_ROW_H - 2 * UI_MIN_LIST_STRIPE_INSET,
                                   UI_MIN_COLOR_ACCENT);
    lv_obj_add_flag(list->stripe, LV_OBJ_FLAG_HIDDEN);

    list->track = ui_min_fill_box(list->panel, UI_MIN_LIST_BAR_X, UI_MIN_LIST_Y, UI_MIN_LIST_BAR_W,
                                  UI_MIN_LIST_H, UI_MIN_COLOR_TRACK);
    list->thumb = ui_min_fill_box(list->track, 0, 0, UI_MIN_LIST_BAR_W, UI_MIN_LIST_H,
                                  UI_MIN_COLOR_THUMB);
    lv_obj_add_flag(list->track, LV_OBJ_FLAG_HIDDEN);
}

bool ui_min_list_active(const ui_min_list_t *list)
{
    return list != NULL && list->panel != NULL;
}

void ui_min_list_set_title(ui_min_list_t *list, const char *title)
{
    if (!ui_min_list_active(list)) return;
    ui_min_set_text(list->status.title, title);
}

void ui_min_list_set_row(ui_min_list_t *list, size_t row, ui_min_row_state_t state,
                         const char *text, const char *note)
{
    if (!ui_min_list_active(list) || row >= UI_MIN_LIST_ROWS) return;
    ui_min_set_text(list->texts[row], text != NULL ? text : "");
    note = note != NULL ? note : "";
    const char *shown = lv_label_get_text(list->notes[row]);
    if (shown == NULL || strcmp(shown, note) != 0) {
        lv_label_set_text(list->notes[row], note);
        // The text stops short of the note rather than running under it.
        int32_t room = UI_MIN_W;
        if (note[0] != '\0') {
            lv_point_t size = {0};
            lv_text_get_size(&size, note, UI_MIN_FONT_CAPTION, 1, 0, LV_COORD_MAX,
                             LV_TEXT_FLAG_NONE);
            room -= size.x + 12;
        }
        lv_obj_set_width(list->texts[row], room);
    }
    if (state == list->states[row]) return;

    /* Styles only on a change: a style set redraws its object even with the
     * value it already has. */
    list->states[row] = state;
    ui_min_set_hidden(list->rows[row], state == UI_MIN_ROW_HIDDEN);
    if (state == UI_MIN_ROW_HIDDEN) return;
    const bool selected = state == UI_MIN_ROW_SELECTED || state == UI_MIN_ROW_SELECTED_DISABLED;
    const bool disabled = state == UI_MIN_ROW_DISABLED || state == UI_MIN_ROW_SELECTED_DISABLED;
    lv_obj_set_style_bg_color(
        list->rows[row],
        lv_color_hex(selected ? UI_MIN_COLOR_ROW_SELECTED : UI_MIN_COLOR_GROUND), 0);
    lv_obj_set_style_text_font(list->texts[row], selected ? UI_MIN_FONT_EMPH : UI_MIN_FONT_BODY,
                               0);
    lv_obj_set_style_text_color(list->texts[row],
                                lv_color_hex(disabled   ? UI_MIN_COLOR_ROW_DISABLED
                                             : selected ? UI_MIN_COLOR_TEXT
                                                        : UI_MIN_COLOR_ROW_TEXT),
                                0);

    /* One stripe, moved to whichever row holds the cursor; none when the
     * cursor is off the window. */
    bool any_selected = false;
    for (size_t index = 0; index < UI_MIN_LIST_ROWS; ++index) {
        const ui_min_row_state_t each = list->states[index];
        if (each != UI_MIN_ROW_SELECTED && each != UI_MIN_ROW_SELECTED_DISABLED) continue;
        any_selected = true;
        lv_obj_set_y(list->stripe, UI_MIN_LIST_Y + (int32_t)index * UI_MIN_LIST_ROW_H +
                                       UI_MIN_LIST_STRIPE_INSET);
        break;
    }
    ui_min_set_hidden(list->stripe, !any_selected);
}

void ui_min_list_set_scroll(ui_min_list_t *list, size_t top, size_t total)
{
    if (!ui_min_list_active(list)) return;
    if (top == list->scroll_top && total == list->scroll_total) return;
    list->scroll_top = top;
    list->scroll_total = total;
    const bool fits = total <= UI_MIN_LIST_ROWS;
    ui_min_set_hidden(list->track, fits);
    if (fits) return;
    // The thumb is the window's share of the list, standing where the window does.
    int32_t thumb_h = (int32_t)(UI_MIN_LIST_H * UI_MIN_LIST_ROWS / total);
    if (thumb_h < 8) thumb_h = 8;
    const size_t last_top = total - UI_MIN_LIST_ROWS;
    const int32_t y = (int32_t)((UI_MIN_LIST_H - thumb_h) * (top > last_top ? last_top : top) /
                                last_top);
    lv_obj_set_height(list->thumb, thumb_h);
    lv_obj_set_y(list->thumb, y);
}

void ui_min_list_update_status(ui_min_list_t *list, const ui_minimal_status_t *status)
{
    if (!ui_min_list_active(list)) return;
    ui_min_status_update(&list->status, status);
}

lv_obj_t *ui_min_list_row(const ui_min_list_t *list, size_t row)
{
    return ui_min_list_active(list) && row < UI_MIN_LIST_ROWS ? list->rows[row] : NULL;
}
