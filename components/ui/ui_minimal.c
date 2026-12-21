#include "ui_minimal.h"

#include <stdio.h>
#include <string.h>

#include "ui_feed_icon_bitmaps.h"
#include "ui_fonts.h"
#include "device_text.h"
#include "player_control_types.h"
#include "ui_layout.h"
#include "ui_minimal_parts.h"
#include "ui_wired_icon.h"

#define UI_MIN_FM_MARKS_MAX 6
/* How long a new reading of the tuner's marks has to last before it is shown
 * (ui_min_steady): long enough to sit out a station on the edge of stereo,
 * short enough that turning to a strong one shows it within a breath. */
#define UI_MIN_FM_STEREO_HOLD_MS 1000U
#define UI_MIN_FM_RDS_HOLD_MS 1000U
#define UI_MIN_FM_SIGNAL_HOLD_MS 1000U
#define UI_MIN_NEEDLE_H 10
/* How far the tuner's marks rise from the parameters' place: the needle
 * stands half its height above the band, and where the gap over the band is
 * no more than that - 4 px on 320x240 - the antenna's mast stood on the
 * needle's tip (Ден, 2026-12-17). 3 px clear of it, and nothing where the
 * gap already is. */
#define UI_MIN_FM_ROW_CLEAR 3
#define UI_MIN_FM_ROW_LIFT_RAW \
    ((UI_MIN_NEEDLE_H - UI_MIN_BAR_H) / 2 + UI_MIN_FM_ROW_CLEAR - UI_MIN_BAR_GAP)
#define UI_MIN_FM_ROW_LIFT (UI_MIN_FM_ROW_LIFT_RAW > 0 ? UI_MIN_FM_ROW_LIFT_RAW : 0)

typedef struct {
    lv_obj_t *box;
    lv_obj_t *text;
    uint32_t started_ms;
    int32_t applied_x;
} ui_min_marquee_t;

typedef struct {
    lv_obj_t *panel;
    ui_min_status_t status;
    lv_obj_t *index;
    /* The song first and largest, its performer under it, and the station -
     * or album - last and smallest (Ден, 2026-12-15): what is playing is what
     * the screen is looked at for, and the station is already known. The
     * layout's names for the rows are older than that order - "title" is
     * the large row, "track" the middle one, "artist" the small one. */
    ui_min_marquee_t title;
    // A portrait panel wraps the large row onto two lines instead of moving it.
    lv_obj_t *title_wrapped;
    ui_min_marquee_t performer;
    ui_min_marquee_t station;
    lv_obj_t *like;
    int8_t like_shown;
    lv_obj_t *pause;
    bool seeking;
    bool tuning;
    lv_obj_t *freq;
    lv_obj_t *marks[UI_MIN_FM_MARKS_MAX];
    bool tuner_shown;
    /* The tuner's row in place of the parameters: the stereo rings, "RDS",
     * and the signal as an antenna. */
    lv_obj_t *fm_row;
    lv_obj_t *fm_stereo;
    lv_obj_t *fm_rds;
    lv_obj_t *fm_signal;
    bool stereo;
    bool rds;
    uint8_t signal;
    ui_min_steady_t stereo_steady;
    ui_min_steady_t rds_steady;
    ui_min_steady_t signal_steady;
    lv_obj_t *spectrum;
    lv_obj_t *params;
    lv_obj_t *volume_icon;
    lv_obj_t *volume;
    lv_obj_t *rule;
    lv_obj_t *fill;
    lv_obj_t *needle;
    lv_obj_t *caption_left;
    lv_obj_t *caption_right;

    ui_min_sound_out_t sound_out;
    ui_min_line_kind_t line_kind;
    uint16_t line_permille;
    uint8_t cells[UI_MIN_SPECTRUM_COLS];
    uint32_t now_ms;
} ui_min_t;

static ui_min_t s_min;

static ui_min_palette_t s_min_palette;
static bool s_min_palette_set;
static lv_style_t s_min_styles[UI_MIN_PAINT_COUNT][UI_MIN_ROLE_COUNT];
static bool s_min_style_made[UI_MIN_PAINT_COUNT][UI_MIN_ROLE_COUNT];

uint32_t ui_min_rgb(ui_min_role_t role)
{
    if (!s_min_palette_set) {
        ui_min_theme_standard(&s_min_palette);
        s_min_palette_set = true;
    }
    return role < UI_MIN_ROLE_COUNT ? s_min_palette.rgb[role] : 0U;
}

static void ui_min_style_fill(ui_min_paint_t paint, ui_min_role_t role)
{
    lv_style_t *style = &s_min_styles[paint][role];
    const lv_color_t colour = lv_color_hex(ui_min_rgb(role));
    switch (paint) {
    case UI_MIN_PAINT_TEXT: lv_style_set_text_color(style, colour); break;
    case UI_MIN_PAINT_BG: lv_style_set_bg_color(style, colour); break;
    case UI_MIN_PAINT_BORDER: lv_style_set_border_color(style, colour); break;
    case UI_MIN_PAINT_RECOLOR: lv_style_set_image_recolor(style, colour); break;
    default: break;
    }
}

void ui_min_paint(lv_obj_t *object, ui_min_paint_t paint, ui_min_role_t role)
{
    if (object == NULL || paint >= UI_MIN_PAINT_COUNT || role >= UI_MIN_ROLE_COUNT) return;
    if (!s_min_style_made[paint][role]) {
        lv_style_init(&s_min_styles[paint][role]);
        ui_min_style_fill(paint, role);
        s_min_style_made[paint][role] = true;
    }
    lv_obj_add_style(object, &s_min_styles[paint][role], 0);
}

bool ui_min_set_palette(const ui_min_palette_t *palette)
{
    if (palette == NULL) return false;
    if (s_min_palette_set && memcmp(palette, &s_min_palette, sizeof(*palette)) == 0) return false;
    s_min_palette = *palette;
    s_min_palette_set = true;
    for (int paint = 0; paint < UI_MIN_PAINT_COUNT; ++paint) {
        for (int role = 0; role < UI_MIN_ROLE_COUNT; ++role) {
            if (s_min_style_made[paint][role]) {
                ui_min_style_fill((ui_min_paint_t)paint, (ui_min_role_t)role);
            }
        }
    }
    /* Only colours change, and a colour is read from the style as it is
     * drawn: a redraw is enough. lv_obj_report_style_change() re-lays every
     * object on every screen - 0.63 s here, a pause between the picker
     * closing and the panel following it (measured 2026-12-17). A screen
     * not on the panel draws in the new colours when it is loaded. */
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    return true;
}

void ui_min_set_text(lv_obj_t *label, const char *text)
{
    if (label == NULL || text == NULL) return;
    const char *current = lv_label_get_text(label);
    if (current == NULL || strcmp(current, text) != 0) lv_label_set_text(label, text);
}

void ui_min_set_hidden(lv_obj_t *object, bool hidden)
{
    if (object == NULL || lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if (hidden) {
        lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
}

/* Bare objects: lv_obj_create brings a border, padding and scrollbars, none
 * of which anything on this screen has. Not clickable either - the touch is
 * ui.c's, worked out from where the classic objects stand, and a panel that
 * took the press would end it here. */
lv_obj_t *ui_min_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    return box;
}

lv_obj_t *ui_min_label(lv_obj_t *parent, const lv_font_t *font, ui_min_role_t role)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(label, font, 0);
    ui_min_paint(label, UI_MIN_PAINT_TEXT, role);
    lv_label_set_text(label, "");
    return label;
}

static ui_min_marquee_t ui_min_marquee(lv_obj_t *parent, int32_t y, int32_t h,
                                       const lv_font_t *font, ui_min_role_t role)
{
    ui_min_marquee_t marquee = {0};
    marquee.box = ui_min_box(parent, UI_MIN_PAD_X, y, UI_MIN_W, h);
    marquee.text = ui_min_label(marquee.box, font, role);
    // Content-sized and clipped by the box, so a long line has somewhere to travel.
    lv_label_set_long_mode(marquee.text, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(marquee.text, LV_SIZE_CONTENT);
    return marquee;
}

static void ui_min_marquee_set(ui_min_marquee_t *marquee, const char *text)
{
    if (marquee->text == NULL || text == NULL) return;
    const char *current = lv_label_get_text(marquee->text);
    if (current != NULL && strcmp(current, text) == 0) return;
    lv_label_set_text(marquee->text, text);
    // A new line starts from its beginning, however far the old one had got.
    marquee->started_ms = s_min.now_ms;
    marquee->applied_x = 0;
    lv_obj_set_x(marquee->text, 0);
}

static void ui_min_marquee_tick(ui_min_marquee_t *marquee, ui_text_scroll_mode_t mode,
                                uint32_t now_ms)
{
    if (marquee->text == NULL || lv_obj_has_flag(marquee->box, LV_OBJ_FLAG_HIDDEN)) return;
    lv_point_t size = {0};
    const char *text = lv_label_get_text(marquee->text);
    if (text == NULL || text[0] == '\0') return;
    lv_text_get_size(&size, text, lv_obj_get_style_text_font(marquee->text, LV_PART_MAIN),
                     lv_obj_get_style_text_letter_space(marquee->text, LV_PART_MAIN), 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int32_t x = ui_text_scroll_offset(mode, size.x, UI_MIN_W, now_ms - marquee->started_ms);
    if (x == marquee->applied_x) return;
    marquee->applied_x = x;
    lv_obj_set_x(marquee->text, x);
}

/* The signal as four bars rising to the right, drawn rather than made of four
 * objects - the pool is what runs out first on this firmware. */
static void ui_min_wifi_draw(lv_event_t *event)
{
    const ui_min_status_t *status = lv_event_get_user_data(event);
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const int32_t height = lv_area_get_height(&box);
    lv_draw_rect_dsc_t bar;
    lv_draw_rect_dsc_init(&bar);
    bar.bg_opa = LV_OPA_COVER;
    if (status->wired) {
        ui_wired_icon_draw(layer, &box, lv_color_hex(UI_MIN_COLOR_CAPTION));
        return;
    }
    for (int index = 0; index < UI_MIN_WIFI_BARS; ++index) {
        bar.bg_color = lv_color_hex(index < (int)status->wifi_bars ? UI_MIN_COLOR_CAPTION
                                                                     : UI_MIN_COLOR_BAR_OFF);
        const int32_t bar_h = height * (index + 1) / UI_MIN_WIFI_BARS;
        const lv_area_t area = {
            .x1 = box.x1 + index * 5,
            .x2 = box.x1 + index * 5 + 2,
            .y1 = box.y2 - bar_h + 1,
            .y2 = box.y2,
        };
        lv_draw_rect(layer, &bar, &area);
    }
}

/* The spectrum: columns of cells, lit from the bottom. One object drawing all
 * of them, for the same reason as the bars - 40 by 8 would be 320 objects. */
static void ui_min_spectrum_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    lv_draw_rect_dsc_t cell;
    lv_draw_rect_dsc_init(&cell);
    cell.bg_opa = LV_OPA_COVER;
    /* The width the columns do not divide evenly goes one pixel at a time to
     * the leftmost, so the strip ends exactly at the margin. */
    const int32_t spare = UI_MIN_W - UI_MIN_SPECTRUM_COLS * UI_MIN_SPECTRUM_COL_W -
                          (UI_MIN_SPECTRUM_COLS - 1) * UI_MIN_SPECTRUM_COL_GAP;
    int32_t left = box.x1;
    for (int column = 0; column < UI_MIN_SPECTRUM_COLS; ++column) {
        const int32_t width = UI_MIN_SPECTRUM_COL_W + (column < spare ? 1 : 0);
        for (int row = 0; row < UI_MIN_SPECTRUM_ROWS; ++row) {
            cell.bg_color = lv_color_hex(row < (int)s_min.cells[column] ? UI_MIN_COLOR_CELL_ON
                                                                         : UI_MIN_COLOR_CELL_OFF);
            const int32_t bottom =
                box.y2 - row * (UI_MIN_SPECTRUM_CELL_H + UI_MIN_SPECTRUM_CELL_GAP);
            const lv_area_t area = {
                .x1 = left,
                .x2 = left + width - 1,
                .y1 = bottom - UI_MIN_SPECTRUM_CELL_H + 1,
                .y2 = bottom,
            };
            lv_draw_rect(layer, &cell, &area);
        }
        left += width + UI_MIN_SPECTRUM_COL_GAP;
    }
}

/* Two overlapping rings, the mark a receiver lights for stereo. */
static void ui_min_stereo_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const int32_t height = lv_area_get_height(&box);
    lv_draw_arc_dsc_t ring;
    lv_draw_arc_dsc_init(&ring);
    ring.color = lv_color_hex(s_min.stereo ? UI_MIN_COLOR_PARAMS : UI_MIN_COLOR_MARK_OFF);
    ring.width = 1;
    ring.start_angle = 0;
    ring.end_angle = 360;
    ring.radius = (uint16_t)(height / 2);
    ring.center.y = box.y1 + height / 2;
    ring.center.x = box.x1 + height / 2;
    lv_draw_arc(layer, &ring);
    ring.center.x = box.x2 - height / 2;
    lv_draw_arc(layer, &ring);
}

/* The tuner's signal as an antenna: a mast that lights with any signal and
 * four waves either side, one more pair per step. Bars rising to the right
 * were the Wi-Fi mark's shape a line above, and the two read as one (Ден,
 * 2026-12-17). The waves span 80 degrees, which keeps the outer one inside
 * the box at three quarters of its height. */
static void ui_min_signal_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const int32_t height = lv_area_get_height(&box);
    const int32_t line_w = height >= 15 ? 2 : 1;
    const lv_point_t centre = {.x = box.x1 + lv_area_get_width(&box) / 2,
                               .y = box.y1 + height / 2};
    const uint32_t lit = UI_MIN_COLOR_PARAMS;
    const uint32_t off = UI_MIN_COLOR_BAR_OFF;

    lv_draw_rect_dsc_t mast;
    lv_draw_rect_dsc_init(&mast);
    mast.bg_opa = LV_OPA_COVER;
    mast.bg_color = lv_color_hex(s_min.signal > 0U ? lit : off);
    const lv_area_t pole = {
        .x1 = centre.x - line_w / 2,
        .x2 = centre.x - line_w / 2 + line_w - 1,
        .y1 = centre.y,
        .y2 = box.y2,
    };
    lv_draw_rect(layer, &mast, &pole);
    mast.radius = LV_RADIUS_CIRCLE;
    const lv_area_t tip = {
        .x1 = centre.x - line_w,
        .x2 = centre.x + line_w - (line_w == 1 ? 0 : 1),
        .y1 = centre.y - line_w,
        .y2 = centre.y + line_w - (line_w == 1 ? 0 : 1),
    };
    lv_draw_rect(layer, &mast, &tip);

    lv_draw_arc_dsc_t wave;
    lv_draw_arc_dsc_init(&wave);
    wave.width = line_w;
    wave.center = centre;
    const int32_t outer = height * 3 / 4;
    for (int index = 0; index < PLAYER_FM_SIGNAL_BARS - 1; ++index) {
        wave.color = lv_color_hex(index + 1 < (int)s_min.signal ? lit : off);
        wave.radius = (uint16_t)(outer * (index + 1) / (PLAYER_FM_SIGNAL_BARS - 1));
        wave.start_angle = 320;
        wave.end_angle = 40;
        lv_draw_arc(layer, &wave);
        wave.start_angle = 140;
        wave.end_angle = 220;
        lv_draw_arc(layer, &wave);
    }
}

lv_obj_t *ui_min_fill_box(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h,
                          ui_min_role_t role)
{
    lv_obj_t *box = ui_min_box(parent, x, y, w, h);
    ui_min_paint(box, UI_MIN_PAINT_BG, role);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    return box;
}

void ui_min_status_create(ui_min_status_t *status, lv_obj_t *panel)
{
    /* The source or the screen's name on the left, the temperature, the
     * signal and the clock on the right. Both ends are rows that lay
     * themselves out, so a label's width moves what is beside it, and the
     * left one takes more marks after the name where a screen has them. The
     * player takes the clock down to its row of marks; the signal is then
     * the last, and ends where the volume under it does. */
    status->left = ui_min_box(panel, UI_MIN_PAD_X, UI_MIN_STATUS_Y, UI_MIN_W * 2 / 3,
                              UI_MIN_STATUS_H);
    lv_obj_set_flex_flow(status->left, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status->left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(status->left, 10, 0);
    status->title = ui_min_label(status->left, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_CAPTION);
    lv_obj_set_style_text_letter_space(status->title, 2, 0);

    lv_obj_t *right = ui_min_box(panel, UI_MIN_PAD_X + UI_MIN_W / 3, UI_MIN_STATUS_Y,
                                 UI_MIN_W - UI_MIN_W / 3, UI_MIN_STATUS_H);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(right, 12, 0);
    /* Built hidden: a timer or an alarm is the exception. The minutes sit
     * against the mark, closer than the row's gap. */
    status->mark = lv_image_create(right);
    lv_obj_remove_flag(status->mark, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(status->mark, &ui_feed_icon_bedtime_16);
    ui_min_paint(status->mark, UI_MIN_PAINT_RECOLOR, UI_MIN_ROLE_CAPTION);
    lv_obj_set_style_image_recolor_opa(status->mark, LV_OPA_COVER, 0);
    lv_obj_add_flag(status->mark, LV_OBJ_FLAG_HIDDEN);
    status->mark_text = ui_min_label(right, UI_MIN_FONT_SMALL, UI_MIN_ROLE_CAPTION);
    lv_obj_set_style_margin_left(status->mark_text, -8, 0);
    lv_obj_add_flag(status->mark_text, LV_OBJ_FLAG_HIDDEN);
    status->mark_shown = UI_MIN_MARK_NONE;
    status->temperature = ui_min_label(right, UI_MIN_FONT_SMALL, UI_MIN_ROLE_CAPTION);
    status->wifi = ui_min_box(right, 0, 0, UI_MIN_WIFI_BARS * 5 - 2, UI_MIN_STATUS_H * 3 / 5);
    lv_obj_add_event_cb(status->wifi, ui_min_wifi_draw, LV_EVENT_DRAW_MAIN, status);
    status->clock = ui_min_label(right, UI_MIN_FONT_CLOCK, UI_MIN_ROLE_TEXT);
}

void ui_min_status_update(ui_min_status_t *status, const ui_minimal_status_t *input)
{
    if (status->left == NULL || input == NULL) return;
    if (input->wifi_bars != status->wifi_bars || input->wired != status->wired) {
        status->wifi_bars = input->wifi_bars;
        status->wired = input->wired;
        // The mark at its own size: the bars' box is shorter than it on some panels.
        lv_obj_set_size(status->wifi, status->wired ? UI_WIRED_ICON_W : UI_MIN_WIFI_BARS * 5 - 2,
                        status->wired ? UI_WIRED_ICON_H : UI_MIN_STATUS_H * 3 / 5);
        lv_obj_invalidate(status->wifi);
    }
    if (input->mark != status->mark_shown) {
        status->mark_shown = input->mark;
        if (input->mark != UI_MIN_MARK_NONE) {
            lv_image_set_src(status->mark, input->mark == UI_MIN_MARK_ALARM
                                               ? &ui_feed_icon_alarm_16
                                               : &ui_feed_icon_bedtime_16);
        }
        ui_min_set_hidden(status->mark, input->mark == UI_MIN_MARK_NONE);
    }
    const char *mark_text = input->mark == UI_MIN_MARK_SLEEP && input->mark_text != NULL
                                ? input->mark_text
                                : "";
    ui_min_set_text(status->mark_text, mark_text);
    ui_min_set_hidden(status->mark_text, mark_text[0] == '\0');
    const char *temperature = input->temperature != NULL ? input->temperature : "";
    ui_min_set_text(status->temperature, temperature);
    ui_min_set_hidden(status->temperature, temperature[0] == '\0');
    ui_min_set_text(status->clock, input->clock != NULL ? input->clock : "");
}

void ui_minimal_create(lv_obj_t *screen)
{
    if (screen == NULL || s_min.panel != NULL) return;
    s_min.panel = ui_min_fill_box(screen, 0, 0, TFT_WIDTH, TFT_HEIGHT, UI_MIN_ROLE_GROUND);
    lv_obj_t *panel = s_min.panel;

    ui_min_status_create(&s_min.status, panel);
    /* The number, or the heart in its place, and the pause mark after
     * either: one row of marks, in the status row on a low panel and on a
     * line of its own above the name everywhere else. */
#if UI_MIN_INDEX_IN_STATUS
    lv_obj_t *mark_row = s_min.status.left;
#else
    lv_obj_t *mark_row = ui_min_box(panel, UI_MIN_PAD_X, UI_MIN_INDEX_Y, UI_MIN_W,
                                    UI_MIN_SMALL_LINE_H);
    lv_obj_set_flex_flow(mark_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(mark_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(mark_row, 10, 0);
#endif
    s_min.index = ui_min_label(mark_row, UI_MIN_FONT_SMALL, UI_MIN_ROLE_ACCENT);
    lv_obj_set_style_text_letter_space(s_min.index, 1, 0);
    s_min.like = lv_image_create(mark_row);
    lv_obj_remove_flag(s_min.like, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(s_min.like, &ui_feed_icon_heart_16);
    lv_obj_set_style_image_recolor_opa(s_min.like, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_min.like, LV_OBJ_FLAG_HIDDEN);
    // Two bars as tall as the number's digits: the sign every player uses.
    const int32_t pause_h = UI_MIN_SMALL_LINE_H * 3 / 5;
    s_min.pause = ui_min_box(mark_row, 0, 0, pause_h * 2 / 3, pause_h);
    const int32_t pause_bar_w = (pause_h * 2 / 3 + 1) / 3;
    (void)ui_min_fill_box(s_min.pause, 0, 0, pause_bar_w, pause_h, UI_MIN_ROLE_ACCENT);
    lv_obj_t *second = ui_min_fill_box(s_min.pause, 0, 0, pause_bar_w, pause_h,
                                       UI_MIN_ROLE_ACCENT);
    lv_obj_align(second, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_add_flag(s_min.pause, LV_OBJ_FLAG_HIDDEN);
    s_min.like_shown = -1;
#if !UI_MIN_INDEX_IN_STATUS
    /* The clock at the right end of the marks' row, level with the number or
     * the heart, which leaves the status row to the temperature and the
     * signal. Aligned rather than laid out: the row's flex packs from the
     * left. */
    lv_obj_set_parent(s_min.status.clock, panel);
    lv_obj_align(s_min.status.clock, LV_ALIGN_TOP_RIGHT, -UI_MIN_PAD_X,
                 UI_MIN_INDEX_Y +
                     (UI_MIN_SMALL_LINE_H - lv_font_get_line_height(UI_MIN_FONT_CLOCK)) / 2);
#endif


#if UI_MIN_TITLE_LINES > 1
    s_min.title_wrapped = ui_min_label(panel, UI_MIN_FONT_TITLE, UI_MIN_ROLE_TEXT);
    lv_obj_set_pos(s_min.title_wrapped, UI_MIN_PAD_X, UI_MIN_TITLE_Y);
    lv_obj_set_size(s_min.title_wrapped, UI_MIN_W, UI_MIN_TITLE_H);
    lv_label_set_long_mode(s_min.title_wrapped, LV_LABEL_LONG_MODE_DOTS);
#else
    s_min.title = ui_min_marquee(panel, UI_MIN_TITLE_Y, UI_MIN_TITLE_LINE_H, UI_MIN_FONT_TITLE,
                                 UI_MIN_ROLE_TEXT);
#endif
    s_min.performer = ui_min_marquee(panel, UI_MIN_TRACK_Y, UI_MIN_BODY_LINE_H, UI_MIN_FONT_BODY,
                                     UI_MIN_ROLE_ARTIST);
#if !UI_MIN_TRACK_ONE_LINE
    s_min.station = ui_min_marquee(panel, UI_MIN_ARTIST_Y, UI_MIN_SMALL_LINE_H, UI_MIN_FONT_SMALL,
                                   UI_MIN_ROLE_STATION);
#endif

    s_min.spectrum = ui_min_box(panel, UI_MIN_PAD_X, UI_MIN_SPECTRUM_Y, UI_MIN_W,
                                UI_MIN_SPECTRUM_H);
    lv_obj_add_event_cb(s_min.spectrum, ui_min_spectrum_draw, LV_EVENT_DRAW_MAIN, NULL);

    /* The parameters on the left, the volume on the right of the same row:
     * the speaker - or the rune of where the sound has gone instead - and
     * the number. */
    s_min.params = ui_min_label(panel, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_PARAMS);
    lv_obj_set_pos(s_min.params, UI_MIN_PAD_X, UI_MIN_PARAMS_Y);
    lv_obj_set_size(s_min.params, UI_MIN_W * 3 / 4, UI_MIN_PARAMS_H);
    lv_label_set_long_mode(s_min.params, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_t *volume_row = ui_min_box(panel, UI_MIN_PAD_X + UI_MIN_W * 3 / 4, UI_MIN_PARAMS_Y,
                                      UI_MIN_W / 4, UI_MIN_CAPTION_LINE_H);
    lv_obj_set_flex_flow(volume_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(volume_row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(volume_row, 5, 0);
    s_min.volume_icon = lv_image_create(volume_row);
    lv_obj_remove_flag(s_min.volume_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(s_min.volume_icon, &ui_feed_icon_volume_16);
    lv_obj_set_style_image_recolor(s_min.volume_icon, lv_color_hex(UI_MIN_COLOR_CAPTION), 0);
    lv_obj_set_style_image_recolor_opa(s_min.volume_icon, LV_OPA_COVER, 0);
    s_min.volume = ui_min_label(volume_row, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_CAPTION);

    s_min.rule = ui_min_fill_box(panel, UI_MIN_PAD_X, UI_MIN_BAR_Y, UI_MIN_W, UI_MIN_BAR_H,
                                 UI_MIN_ROLE_RULE);
    s_min.fill = ui_min_fill_box(s_min.rule, 0, 0, 0, UI_MIN_BAR_H, UI_MIN_ROLE_BUFFER);
    s_min.needle = ui_min_fill_box(panel, UI_MIN_PAD_X, UI_MIN_BAR_Y + UI_MIN_BAR_H / 2 -
                                                           UI_MIN_NEEDLE_H / 2,
                                   2, UI_MIN_NEEDLE_H, UI_MIN_ROLE_ACCENT);
    lv_obj_add_flag(s_min.needle, LV_OBJ_FLAG_HIDDEN);

    s_min.caption_left = ui_min_label(panel, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_DIM);
    lv_obj_set_pos(s_min.caption_left, UI_MIN_PAD_X, UI_MIN_CAPTIONS_Y);
    s_min.caption_right = ui_min_label(panel, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_DIM);
    lv_obj_align(s_min.caption_right, LV_ALIGN_TOP_RIGHT, -UI_MIN_PAD_X, UI_MIN_CAPTIONS_Y);

    s_min.fm_row = ui_min_box(panel, UI_MIN_PAD_X, UI_MIN_PARAMS_Y - UI_MIN_FM_ROW_LIFT,
                              UI_MIN_W * 3 / 4, UI_MIN_CAPTION_LINE_H);
    lv_obj_set_flex_flow(s_min.fm_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_min.fm_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_min.fm_row, 10, 0);
    // Sized off the caption face, so the marks stand as tall as the letters beside them.
    const int32_t mark_h = UI_MIN_CAPTION_LINE_H * 2 / 3;
    s_min.fm_stereo = ui_min_box(s_min.fm_row, 0, 0, mark_h * 3 / 2 + 2, mark_h);
    lv_obj_add_event_cb(s_min.fm_stereo, ui_min_stereo_draw, LV_EVENT_DRAW_MAIN, NULL);
    s_min.fm_rds = ui_min_label(s_min.fm_row, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_MARK_OFF);
    lv_label_set_text(s_min.fm_rds, "RDS");
    lv_obj_set_style_text_letter_space(s_min.fm_rds, 1, 0);
    s_min.fm_signal = ui_min_box(s_min.fm_row, 0, 0, UI_MIN_CAPTION_LINE_H * 3 / 2 + 4,
                                 UI_MIN_CAPTION_LINE_H);
    lv_obj_add_event_cb(s_min.fm_signal, ui_min_signal_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_flag(s_min.fm_row, LV_OBJ_FLAG_HIDDEN);

    s_min.freq = ui_min_label(panel, UI_MIN_FONT_FREQ, UI_MIN_ROLE_TEXT);
    lv_obj_set_pos(s_min.freq, UI_MIN_PAD_X, UI_MIN_FREQ_Y);
    lv_obj_add_flag(s_min.freq, LV_OBJ_FLAG_HIDDEN);

    /* The band's figures under the line, each centred on its place along it
     * and held inside the margins - 88 and 108 sit at the very ends. */
    uint32_t marks[UI_MIN_FM_MARKS_MAX];
    const size_t mark_count = ui_min_fm_marks(marks, UI_MIN_FM_MARKS_MAX, UI_MIN_NARROW);
    for (size_t index = 0; index < mark_count; ++index) {
        char mark_text[8];
        snprintf(mark_text, sizeof(mark_text), "%u", (unsigned int)(marks[index] / 1000U));
        lv_obj_t *mark = ui_min_label(panel, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_DIM);
        lv_label_set_text(mark, mark_text);
        lv_point_t size = {0};
        lv_text_get_size(&size, mark_text, UI_MIN_FONT_CAPTION, 0, 0, LV_COORD_MAX,
                         LV_TEXT_FLAG_NONE);
        int32_t x = (int32_t)((int64_t)UI_MIN_W * ui_min_fm_permille(marks[index]) / 1000) -
                    size.x / 2;
        if (x < 0) x = 0;
        if (x > UI_MIN_W - size.x) x = UI_MIN_W - size.x;
        lv_obj_set_pos(mark, UI_MIN_PAD_X + x, UI_MIN_CAPTIONS_Y);
        lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
        s_min.marks[index] = mark;
    }

    s_min.sound_out = UI_MIN_SOUND_LOCAL;
    s_min.line_kind = UI_MIN_LINE_NONE;
}

bool ui_minimal_active(void)
{
    return s_min.panel != NULL;
}

/* The colours that follow the state, each set where the state changes and
 * again by ui_minimal_repaint when the theme does. */
static void ui_min_paint_sound_out(void)
{
    const uint32_t colour = s_min.sound_out == UI_MIN_SOUND_BLUETOOTH ? UI_MIN_COLOR_BLUETOOTH
                            : s_min.sound_out == UI_MIN_SOUND_SPDIF   ? UI_MIN_COLOR_SPDIF
                                                                      : UI_MIN_COLOR_CAPTION;
    lv_obj_set_style_image_recolor(s_min.volume_icon, lv_color_hex(colour), 0);
}

/* The buffer is grey, how far into a track is white: one is a gauge, the
 * other the point. A place being aimed at is the accent, so the mode shows
 * on the line itself. */
static void ui_min_paint_line(void)
{
    lv_obj_set_style_bg_color(s_min.fill,
                              lv_color_hex(s_min.seeking ? UI_MIN_COLOR_ACCENT
                                           : s_min.line_kind == UI_MIN_LINE_PROGRESS
                                               ? UI_MIN_COLOR_TEXT
                                               : UI_MIN_COLOR_BUFFER),
                              0);
}

static void ui_min_paint_tuning(void)
{
    lv_obj_set_style_text_color(
        s_min.freq, lv_color_hex(s_min.tuning ? UI_MIN_COLOR_ACCENT : UI_MIN_COLOR_TEXT), 0);
}

static void ui_min_paint_rds(void)
{
    lv_obj_set_style_text_color(
        s_min.fm_rds, lv_color_hex(s_min.rds ? UI_MIN_COLOR_PARAMS : UI_MIN_COLOR_MARK_OFF), 0);
}

static void ui_min_paint_like(void)
{
    lv_obj_set_style_image_recolor(
        s_min.like, lv_color_hex(s_min.like_shown == 1 ? UI_MIN_COLOR_ACCENT : UI_MIN_COLOR_CAPTION),
        0);
}

void ui_minimal_repaint(void)
{
    if (s_min.panel == NULL) return;
    ui_min_paint_sound_out();
    ui_min_paint_line();
    ui_min_paint_tuning();
    ui_min_paint_rds();
    ui_min_paint_like();
    // The drawn parts - the bars, the cells, the rings - read the theme as they draw.
    lv_obj_invalidate(s_min.panel);
}

static void ui_min_update_sound_out(ui_min_sound_out_t sound_out)
{
    if (sound_out == s_min.sound_out) return;
    s_min.sound_out = sound_out;
    lv_image_set_src(s_min.volume_icon, sound_out == UI_MIN_SOUND_SPDIF ? &ui_feed_icon_spdif_16
                                        : sound_out == UI_MIN_SOUND_BLUETOOTH
                                            ? &ui_feed_icon_bluetooth_16
                                            : &ui_feed_icon_volume_16);
    ui_min_paint_sound_out();
}

static void ui_min_update_line(const ui_min_line_t *line, bool seeking)
{
    if (line->kind != s_min.line_kind || seeking != s_min.seeking) {
        s_min.seeking = seeking;
        s_min.line_kind = line->kind;
        s_min.line_permille = UINT16_MAX;
        ui_min_set_hidden(s_min.rule, line->kind == UI_MIN_LINE_NONE);
        ui_min_set_hidden(s_min.fill, line->kind == UI_MIN_LINE_BAND);
        ui_min_set_hidden(s_min.needle, line->kind != UI_MIN_LINE_BAND);
        for (size_t index = 0; index < UI_MIN_FM_MARKS_MAX; ++index) {
            ui_min_set_hidden(s_min.marks[index], line->kind != UI_MIN_LINE_BAND);
        }
        ui_min_paint_line();
    }
    if (line->permille != s_min.line_permille) {
        s_min.line_permille = line->permille;
        const int32_t x = (int32_t)((int64_t)UI_MIN_W * line->permille / 1000);
        if (line->kind == UI_MIN_LINE_BAND) {
            lv_obj_set_x(s_min.needle, UI_MIN_PAD_X + (x > UI_MIN_W - 2 ? UI_MIN_W - 2 : x));
        } else {
            lv_obj_set_width(s_min.fill, x);
        }
    }
    ui_min_set_text(s_min.caption_left, line->left);
    ui_min_set_text(s_min.caption_right, line->right);
}

void ui_minimal_update(const ui_minimal_input_t *input)
{
    if (s_min.panel == NULL || input == NULL) return;
    char text[96];
#if UI_MIN_TRACK_ONE_LINE
    /* Two lines joined into the one row this shape has, each as long as its
     * field can be: the compiler can see it never truncates, which -Werror
     * holds it to on these shapes. */
    char joined[AUDIO_TAGS_TEXT_MAX_LEN + PLAYER_TITLE_MAX_LEN + sizeof(" — ")];
#endif

    ui_min_source_label(text, sizeof(text), input->source, input->dlna_server, UI_MIN_SOURCE_SHORT,
                        input->language);
    ui_min_set_text(s_min.status.title, text);
    ui_min_index_text(text, sizeof(text), input->index, input->count);
    ui_min_set_text(s_min.index, text);
    ui_min_set_hidden(s_min.index, text[0] == '\0');

    ui_min_status_update(&s_min.status, &input->status);

    /* The tuner swaps the large row for its digits and moves the two rows
     * under them; everything else in the frame stays where it is. */
    const bool tuner = input->source == AUDIO_SOURCE_FM;
    if (tuner != s_min.tuner_shown) {
        s_min.tuner_shown = tuner;
        ui_min_set_hidden(s_min.freq, !tuner);
        ui_min_set_hidden(s_min.fm_row, !tuner);
        ui_min_set_hidden(s_min.params, tuner);
#if UI_MIN_TITLE_LINES > 1
        ui_min_set_hidden(s_min.title_wrapped, tuner);
#else
        ui_min_set_hidden(s_min.title.box, tuner);
#endif
        lv_obj_set_y(s_min.performer.box, tuner ? UI_MIN_FM_NAME_Y : UI_MIN_TRACK_Y);
#if !UI_MIN_TRACK_ONE_LINE
        lv_obj_set_y(s_min.station.box, tuner ? UI_MIN_FM_TEXT_Y : UI_MIN_ARTIST_Y);
#endif
    }
    if (tuner) {
        ui_min_set_text(s_min.freq, input->fm_digits != NULL ? input->fm_digits : "");
        if (input->tuning != s_min.tuning) {
            s_min.tuning = input->tuning;
            ui_min_paint_tuning();
        }
        const uint32_t now = s_min.now_ms;
        const bool stereo = ui_min_steady(&s_min.stereo_steady, input->fm_stereo ? 1U : 0U,
                                          UI_MIN_FM_STEREO_HOLD_MS, now) != 0U;
        const bool rds = ui_min_steady(&s_min.rds_steady, input->fm_rds ? 1U : 0U,
                                       UI_MIN_FM_RDS_HOLD_MS, now) != 0U;
        const uint8_t signal =
            ui_min_steady(&s_min.signal_steady, input->fm_signal, UI_MIN_FM_SIGNAL_HOLD_MS, now);
        if (stereo != s_min.stereo) {
            s_min.stereo = stereo;
            lv_obj_invalidate(s_min.fm_stereo);
        }
        if (rds != s_min.rds) {
            s_min.rds = rds;
            ui_min_paint_rds();
        }
        if (signal != s_min.signal) {
            s_min.signal = signal;
            lv_obj_invalidate(s_min.fm_signal);
        }
    }

    if (input->now != NULL && tuner) {
        /* The tuner's lines name the frequency where a name is missing -
         * the heading is the frequency then, and the digits already say it. */
        const ui_now_playing_t *now = input->now;
        const char *name = now->artist[0] != '\0' ? now->heading : "";
        const char *state = input->state != NULL ? input->state : "";
        const char *upper = state[0] != '\0' ? state : name;
#if UI_MIN_TRACK_ONE_LINE
        if (upper[0] != '\0' && now->title[0] != '\0') {
            snprintf(joined, sizeof(joined), "%s — %s", upper, now->title);
            ui_min_marquee_set(&s_min.performer, joined);
        } else {
            ui_min_marquee_set(&s_min.performer, upper[0] != '\0' ? upper : now->title);
        }
#else
        ui_min_marquee_set(&s_min.performer, upper);
        ui_min_marquee_set(&s_min.station, now->title);
#endif
    } else if (input->now != NULL) {
        const ui_now_playing_t *now = input->now;
        const char *performer =
            input->state != NULL && input->state[0] != '\0' ? input->state : now->artist;
        /* A station that sends no title has nothing for the large row; its
         * own name takes it then, rather than leaving the screen's largest
         * line blank above a small one saying what it should have. */
        const bool titled = now->title[0] != '\0';
        const char *large = titled ? now->title : now->heading;
        const char *small = titled ? now->heading : "";
#if UI_MIN_TITLE_LINES > 1
        ui_min_set_text(s_min.title_wrapped, large);
#else
        ui_min_marquee_set(&s_min.title, large);
#endif
#if UI_MIN_TRACK_ONE_LINE
        if (performer[0] != '\0' && small[0] != '\0') {
            snprintf(joined, sizeof(joined), "%s — %s", performer, small);
            ui_min_marquee_set(&s_min.performer, joined);
        } else {
            ui_min_marquee_set(&s_min.performer, performer[0] != '\0' ? performer : small);
        }
#else
        ui_min_marquee_set(&s_min.performer, performer);
        ui_min_marquee_set(&s_min.station, small);
#endif
    }

    if (input->like != s_min.like_shown) {
        s_min.like_shown = input->like;
        if (input->like >= 0) {
            lv_image_set_src(s_min.like, input->like == 2   ? &ui_feed_icon_heart_slash_16
                                         : input->like == 1 ? &ui_feed_icon_heart_filled_16
                                                            : &ui_feed_icon_heart_16);
            ui_min_paint_like();
        }
        ui_min_set_hidden(s_min.like, input->like < 0);
    }

    ui_min_params_text(text, sizeof(text), input->codec, input->bitrate_kbps,
                       input->sample_rate_hz, UI_MIN_PARAMS_LINES > 1);
    ui_min_set_text(s_min.params, text);
    snprintf(text, sizeof(text), "%u", (unsigned int)input->volume);
    ui_min_set_text(s_min.volume, text);
    ui_min_update_sound_out(input->sound_out);

    ui_min_line_t line;
    ui_min_line(&line, input->source, input->have_fill, input->fill, input->have_progress,
                input->elapsed_s, input->total_s, input->fm_khz, input->language);
    ui_min_update_line(&line, input->seeking);
    ui_min_set_hidden(s_min.pause, !input->paused);
}

lv_obj_t *ui_minimal_like(void)
{
    return s_min.like;
}

lv_obj_t *ui_minimal_volume_icon(void)
{
    return s_min.volume_icon;
}

lv_obj_t *ui_minimal_source_title(void)
{
    return s_min.status.title;
}

lv_obj_t *ui_minimal_temperature(void)
{
    return s_min.status.temperature;
}

void ui_minimal_spectrum(const uint8_t *levels, size_t bands)
{
    if (!ui_minimal_active() || levels == NULL) return;
    uint8_t cells[UI_MIN_SPECTRUM_COLS];
    ui_min_spectrum_cells(levels, bands, cells, UI_MIN_SPECTRUM_COLS, UI_MIN_SPECTRUM_ROWS);
    if (memcmp(cells, s_min.cells, sizeof(cells)) == 0) return;
    memcpy(s_min.cells, cells, sizeof(cells));
    lv_obj_invalidate(s_min.spectrum);
}

void ui_minimal_tick(ui_text_scroll_mode_t mode, uint32_t now_ms)
{
    if (s_min.panel == NULL) return;
    s_min.now_ms = now_ms;
#if UI_MIN_TITLE_LINES == 1
    ui_min_marquee_tick(&s_min.title, mode, now_ms);
#endif
    ui_min_marquee_tick(&s_min.performer, mode, now_ms);
#if !UI_MIN_TRACK_ONE_LINE
    ui_min_marquee_tick(&s_min.station, mode, now_ms);
#endif
}
