#include "ui_minimal_list.h"

#include <string.h>

#include "ui_fonts.h"


/* The scroll bar in the right margin, clear of the rows' notes. */
#define UI_MIN_LIST_BAR_W 2
#define UI_MIN_LIST_BAR_X (TFT_WIDTH - UI_MIN_PAD_X / 2 - UI_MIN_LIST_BAR_W)
// The stripe stops short of the row's edges, as on the mockups.
#define UI_MIN_LIST_STRIPE_INSET (UI_MIN_LIST_ROW_H / 5)
#define UI_MIN_LIST_STRIPE_W 3
#define UI_MIN_LIST_DOT 6
// Between the lead and the text, and between the text and what ends the row.
#define UI_MIN_LIST_GAP 12
/* The lead column: three digits of the small face, which is as many as a
 * playlist reaches, so a name starts at the same x on every row. */
#define UI_MIN_LIST_MARK_FONT (&lv_font_montserrat_14)

static int32_t ui_min_text_width(const char *text, const lv_font_t *font, int32_t letter_space)
{
    lv_point_t size = {0};
    lv_text_get_size(&size, text, font, letter_space, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

static int32_t ui_min_lead_w(void)
{
    static int32_t width;
    if (width == 0) width = ui_min_text_width("000", UI_MIN_FONT_SMALL, 0);
    return width;
}

static int32_t ui_min_list_h(const ui_min_list_t *list)
{
    return (int32_t)list->row_count * UI_MIN_LIST_ROW_H;
}

void ui_min_list_create(ui_min_list_t *list, lv_obj_t *screen)
{
    ui_min_list_create_rows(list, screen, UI_MIN_LIST_ROWS);
}

void ui_min_list_create_rows(ui_min_list_t *list, lv_obj_t *screen, size_t rows)
{
    if (list == NULL || screen == NULL || list->panel != NULL) return;
    list->row_count = rows < UI_MIN_LIST_ROWS ? rows : UI_MIN_LIST_ROWS;
    list->panel = ui_min_fill_box(screen, 0, 0, TFT_WIDTH, TFT_HEIGHT, UI_MIN_ROLE_GROUND);
    ui_min_status_create(&list->status, list->panel);

    for (size_t row = 0; row < list->row_count; ++row) {
        lv_obj_t *box = ui_min_fill_box(list->panel, 0,
                                        UI_MIN_LIST_Y + (int32_t)row * UI_MIN_LIST_ROW_H,
                                        TFT_WIDTH, UI_MIN_LIST_ROW_H, UI_MIN_ROLE_GROUND);
        list->rows[row] = box;
        list->leads[row] = ui_min_label(box, UI_MIN_FONT_SMALL, UI_MIN_ROLE_LEAD);
        lv_obj_align(list->leads[row], LV_ALIGN_LEFT_MID, UI_MIN_PAD_X, 0);
        list->views[row] = ui_min_box(box, UI_MIN_PAD_X, 0, UI_MIN_W, UI_MIN_LIST_ROW_H);
        list->texts[row] = ui_min_label(list->views[row], UI_MIN_FONT_BODY, UI_MIN_ROLE_ROW_TEXT);
        lv_label_set_long_mode(list->texts[row], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(list->texts[row], UI_MIN_W);
        /* One line high: a label of a fixed width and a free height wraps a
         * long file name onto the rows below instead of ending it in dots. */
        lv_obj_set_height(list->texts[row], lv_font_get_line_height(UI_MIN_FONT_BODY));
        lv_obj_align(list->texts[row], LV_ALIGN_LEFT_MID, 0, 0);
        list->notes[row] = ui_min_label(box, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_ACCENT);
        lv_obj_set_style_text_letter_space(list->notes[row], 1, 0);
        lv_obj_align(list->notes[row], LV_ALIGN_RIGHT_MID, -UI_MIN_PAD_X, 0);
        list->dots[row] = ui_min_fill_box(box, 0, 0, UI_MIN_LIST_DOT, UI_MIN_LIST_DOT,
                                          UI_MIN_ROLE_ACCENT);
        lv_obj_set_style_radius(list->dots[row], LV_RADIUS_CIRCLE, 0);
        /* In the left margin, between the stripe and the number: at the right
         * end a long name ran up to it and it went unseen (Ден, 2026-12-16). */
        lv_obj_align(list->dots[row], LV_ALIGN_LEFT_MID,
                     (UI_MIN_PAD_X - UI_MIN_LIST_DOT) / 2 + UI_MIN_LIST_STRIPE_W / 2, 0);
        lv_obj_add_flag(list->dots[row], LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
        list->states[row] = UI_MIN_ROW_HIDDEN;
    }
    list->stripe = ui_min_fill_box(list->panel, 0, 0, UI_MIN_LIST_STRIPE_W,
                                   UI_MIN_LIST_ROW_H - 2 * UI_MIN_LIST_STRIPE_INSET,
                                   UI_MIN_ROLE_ACCENT);
    lv_obj_add_flag(list->stripe, LV_OBJ_FLAG_HIDDEN);

    list->message_box = ui_min_fill_box(list->panel, 0, UI_MIN_LIST_Y, TFT_WIDTH,
                                        TFT_HEIGHT - UI_MIN_LIST_Y, UI_MIN_ROLE_GROUND);
    list->message = ui_min_label(list->message_box, UI_MIN_FONT_BODY, UI_MIN_ROLE_ROW_TEXT);
    lv_label_set_long_mode(list->message, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(list->message, UI_MIN_W);
    lv_obj_set_style_text_align(list->message, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(list->message, LV_ALIGN_CENTER, 0, -UI_MIN_LIST_ROW_H / 2);
    lv_obj_add_flag(list->message_box, LV_OBJ_FLAG_HIDDEN);

    list->track = ui_min_fill_box(list->panel, UI_MIN_LIST_BAR_X, UI_MIN_LIST_Y, UI_MIN_LIST_BAR_W,
                                  ui_min_list_h(list), UI_MIN_ROLE_TRACK);
    list->thumb = ui_min_fill_box(list->track, 0, 0, UI_MIN_LIST_BAR_W, ui_min_list_h(list),
                                  UI_MIN_ROLE_THUMB);
    lv_obj_add_flag(list->track, LV_OBJ_FLAG_HIDDEN);
}

static bool ui_min_row_selected(ui_min_row_state_t state);

/* A row's colours, which follow its state rather than the theme alone: set
 * when the state changes and again when the theme does. */
static void ui_min_list_paint_row(ui_min_list_t *list, size_t row)
{
    const ui_min_row_state_t state = list->states[row];
    const bool selected = ui_min_row_selected(state);
    const bool disabled = state == UI_MIN_ROW_DISABLED || state == UI_MIN_ROW_SELECTED_DISABLED;
    lv_obj_set_style_bg_color(
        list->rows[row], lv_color_hex(selected ? UI_MIN_COLOR_ROW_SELECTED : UI_MIN_COLOR_GROUND),
        0);
    lv_obj_set_style_text_color(list->texts[row],
                                lv_color_hex(disabled   ? UI_MIN_COLOR_BUFFER
                                             : selected ? UI_MIN_COLOR_TEXT
                                                        : UI_MIN_COLOR_ROW_TEXT),
                                0);
}

void ui_min_list_repaint(ui_min_list_t *list)
{
    if (list == NULL || list->panel == NULL) return;
    for (size_t row = 0; row < list->row_count; ++row) {
        if (list->states[row] != UI_MIN_ROW_HIDDEN) ui_min_list_paint_row(list, row);
    }
    lv_obj_invalidate(list->panel);
}

bool ui_min_list_active(const ui_min_list_t *list)
{
    return list != NULL && list->panel != NULL;
}

void ui_min_list_set_shown(ui_min_list_t *list, bool shown)
{
    if (!ui_min_list_active(list)) return;
    ui_min_set_hidden(list->panel, !shown);
}

void ui_min_list_set_message(ui_min_list_t *list, const char *text)
{
    if (!ui_min_list_active(list)) return;
    const bool shown = text != NULL;
    if (shown) ui_min_set_text(list->message, text);
    ui_min_set_hidden(list->message_box, !shown);
    // Over the bar too, which belongs to the rows it stands beside.
    if (shown) ui_min_set_hidden(list->track, true);
    if (shown) list->scroll_total = 0U;
}

void ui_min_list_set_title(ui_min_list_t *list, const char *title)
{
    if (!ui_min_list_active(list)) return;
    ui_min_set_text(list->status.title, title);
}

static bool ui_min_row_selected(ui_min_row_state_t state)
{
    return state == UI_MIN_ROW_SELECTED || state == UI_MIN_ROW_SELECTED_DISABLED;
}

/* The text's place: after the lead when there is one, and short of what ends
 * the row, so the two never run under each other. */
static void ui_min_list_place_text(ui_min_list_t *list, size_t row)
{
    const int32_t lead = list->lead_kinds[row] != 0U ? ui_min_lead_w() + UI_MIN_LIST_GAP : 0;
    int32_t end = 0;
    const char *note = lv_label_get_text(list->notes[row]);
    if (note != NULL && note[0] != '\0') {
        end = ui_min_text_width(note, list->values[row] ? UI_MIN_FONT_BODY : UI_MIN_FONT_CAPTION,
                                list->values[row] ? 0 : 1) +
              UI_MIN_LIST_GAP;
    }
    const int32_t room = UI_MIN_W - lead - end;
    lv_obj_set_x(list->views[row], UI_MIN_PAD_X + lead);
    lv_obj_set_width(list->views[row], room);
    // A text that travels is as wide as it is; one that rests stops at the edge.
    if (!ui_min_row_selected(list->states[row])) lv_obj_set_width(list->texts[row], room);
}

/* The selected row's text: content-sized and clipped by its view, so a long
 * one has somewhere to travel; every other row ends in an ellipsis. */
static void ui_min_list_set_travelling(ui_min_list_t *list, size_t row, bool travelling)
{
    lv_label_set_long_mode(list->texts[row],
                           travelling ? LV_LABEL_LONG_MODE_CLIP : LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(list->texts[row],
                     travelling ? LV_SIZE_CONTENT : lv_obj_get_style_width(list->views[row], 0));
    lv_obj_set_x(list->texts[row], 0);
    if (travelling) {
        list->scroll_started_ms = list->now_ms;
        list->scroll_x = 0;
    }
}

void ui_min_list_set_row(ui_min_list_t *list, size_t row, const ui_min_row_t *content)
{
    if (!ui_min_list_active(list) || row >= list->row_count || content == NULL) return;
    const ui_min_row_state_t state = content->state;
    if (state == UI_MIN_ROW_HIDDEN) {
        if (list->states[row] != UI_MIN_ROW_HIDDEN) {
            list->states[row] = UI_MIN_ROW_HIDDEN;
            ui_min_set_hidden(list->rows[row], true);
            ui_min_set_hidden(list->stripe, true);
        }
        return;
    }

    bool place = false;
    const char *text = content->text != NULL ? content->text : "";
    const char *current = lv_label_get_text(list->texts[row]);
    if (current == NULL || strcmp(current, text) != 0) {
        lv_label_set_text(list->texts[row], text);
        // A new line starts from its beginning, however far the old one had got.
        if (ui_min_row_selected(state)) {
            list->scroll_started_ms = list->now_ms;
            list->scroll_x = 0;
            lv_obj_set_x(list->texts[row], 0);
        }
    }

    const uint8_t lead_kind = content->number != NULL ? 1U : content->mark != NULL ? 2U : 0U;
    if (lead_kind != list->lead_kinds[row]) {
        list->lead_kinds[row] = lead_kind;
        lv_obj_set_style_text_font(list->leads[row],
                                   lead_kind == 2U ? UI_MIN_LIST_MARK_FONT : UI_MIN_FONT_SMALL, 0);
        place = true;
    }
    ui_min_set_text(list->leads[row], lead_kind == 1U   ? content->number
                                      : lead_kind == 2U ? content->mark
                                                        : "");

    const bool value = content->value != NULL;
    if (value != list->values[row]) {
        list->values[row] = value;
        lv_obj_set_style_text_font(list->notes[row], value ? UI_MIN_FONT_BODY : UI_MIN_FONT_CAPTION,
                                   0);
        lv_obj_set_style_text_letter_space(list->notes[row], value ? 0 : 1, 0);
        place = true;
    }
    const char *note = value ? content->value : content->note != NULL ? content->note : "";
    const char *shown_note = lv_label_get_text(list->notes[row]);
    if (shown_note == NULL || strcmp(shown_note, note) != 0) {
        lv_label_set_text(list->notes[row], note);
        place = true;
    }
    ui_min_set_hidden(list->dots[row], !content->dot);

    if (state != list->states[row]) {
        /* Styles only on a change: a style set redraws its object even with
         * the value it already has. */
        const bool was_selected = ui_min_row_selected(list->states[row]);
        list->states[row] = state;
        ui_min_set_hidden(list->rows[row], false);
        const bool selected = ui_min_row_selected(state);
        ui_min_list_paint_row(list, row);
        const lv_font_t *font = selected ? UI_MIN_FONT_EMPH : UI_MIN_FONT_BODY;
        lv_obj_set_style_text_font(list->texts[row], font, 0);
        lv_obj_set_height(list->texts[row], lv_font_get_line_height(font));
        if (selected) {
            lv_obj_set_y(list->stripe, UI_MIN_LIST_Y + (int32_t)row * UI_MIN_LIST_ROW_H +
                                           UI_MIN_LIST_STRIPE_INSET);
            ui_min_set_hidden(list->stripe, false);
        } else if (was_selected) {
            ui_min_set_hidden(list->stripe, true);
        }
        place = true;
        if (selected != was_selected) {
            ui_min_list_place_text(list, row);
            ui_min_list_set_travelling(list, row, selected);
            place = false;
        }
    }
    if (place) ui_min_list_place_text(list, row);
}

void ui_min_list_set_scroll(ui_min_list_t *list, size_t position, size_t total)
{
    if (!ui_min_list_active(list)) return;
    if (position == list->scroll_top && total == list->scroll_total) return;
    list->scroll_top = position;
    list->scroll_total = total;
    const bool fits = total <= list->row_count;
    ui_min_set_hidden(list->track, fits);
    if (fits) return;
    // The thumb is the window's share of the list, standing where the cursor does.
    const int32_t height = ui_min_list_h(list);
    int32_t thumb_h = (int32_t)(height * (int32_t)list->row_count / (int32_t)total);
    if (thumb_h < 8) thumb_h = 8;
    const size_t last = total - 1U;
    const int32_t y =
        (int32_t)((height - thumb_h) * (int32_t)(position > last ? last : position) /
                  (int32_t)last);
    lv_obj_set_height(list->thumb, thumb_h);
    lv_obj_set_y(list->thumb, y);
}

void ui_min_list_update_status(ui_min_list_t *list, const ui_minimal_status_t *status)
{
    if (!ui_min_list_active(list)) return;
    ui_min_status_update(&list->status, status);
}

void ui_min_list_tick(ui_min_list_t *list, ui_text_scroll_mode_t mode, uint32_t now_ms)
{
    if (!ui_min_list_active(list)) return;
    list->now_ms = now_ms;
    for (size_t row = 0; row < list->row_count; ++row) {
        if (!ui_min_row_selected(list->states[row])) continue;
        const char *text = lv_label_get_text(list->texts[row]);
        if (text == NULL || text[0] == '\0') return;
        const int32_t width = ui_min_text_width(
            text, lv_obj_get_style_text_font(list->texts[row], LV_PART_MAIN), 0);
        const int32_t view = lv_obj_get_style_width(list->views[row], 0);
        const int32_t x = ui_text_scroll_offset(mode, width, view, now_ms - list->scroll_started_ms);
        if (x != list->scroll_x) {
            list->scroll_x = x;
            lv_obj_set_x(list->texts[row], x);
        }
        return;
    }
}

lv_obj_t *ui_min_list_row(const ui_min_list_t *list, size_t row)
{
    return ui_min_list_active(list) && row < list->row_count ? list->rows[row] : NULL;
}

size_t ui_min_list_rows(const ui_min_list_t *list)
{
    return ui_min_list_active(list) ? list->row_count : 0U;
}

lv_obj_t *ui_min_list_bar(const ui_min_list_t *list)
{
    return ui_min_list_active(list) ? list->track : NULL;
}
