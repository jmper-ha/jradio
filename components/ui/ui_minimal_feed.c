#include "ui_minimal_feed.h"

#include <stdint.h>

#include "ui_fonts.h"
#include "ui_layout.h"

#define UI_MIN_FEED_COLOR_NEAR ui_min_rgb(UI_MIN_ROLE_FEED_NEAR)
#define UI_MIN_FEED_COLOR_DISABLED ui_min_rgb(UI_MIN_ROLE_BUFFER)
#define UI_MIN_FEED_COLOR_NEAR_DISABLED ui_min_rgb(UI_MIN_ROLE_FEED_NEAR_DISABLED)
#define UI_MIN_FEED_COLOR_DOT ui_min_rgb(UI_MIN_ROLE_MARK_OFF)

/* The middle icon's size; the neighbours' is a little under half of it. */
#define UI_MIN_FEED_ICON (TFT_HEIGHT >= 300 ? 84 : TFT_HEIGHT >= 200 ? 60 : 40)
#define UI_MIN_FEED_SIDE_ICON (UI_MIN_FEED_ICON * 10 / 21)
#define UI_MIN_FEED_SIDE_W (TFT_WIDTH / 5)
// Room for the neighbours' names and for the line at the bottom.
#define UI_MIN_FEED_ROOMY (TFT_HEIGHT >= 200)
#define UI_MIN_FEED_DOT 6
#define UI_MIN_FEED_DOT_LIT 16
#define UI_MIN_FEED_DOT_GAP 8

#define UI_MIN_FEED_NOW_Y (TFT_HEIGHT - UI_MIN_PAD_BOTTOM - UI_MIN_CAPTION_LINE_H)
#define UI_MIN_FEED_DOTS_Y                                                                    \
    ((UI_MIN_FEED_ROOMY ? UI_MIN_FEED_NOW_Y - 2 * UI_MIN_GAP : TFT_HEIGHT - UI_MIN_PAD_BOTTOM) - \
     UI_MIN_FEED_DOT)
#define UI_MIN_FEED_GROUP_H \
    (UI_MIN_FEED_ICON + UI_MIN_GAP + UI_MIN_EMPH_LINE_H + UI_MIN_CAPTION_LINE_H)
#define UI_MIN_FEED_ICON_Y                                                                      \
    (UI_MIN_BELOW_STATUS_Y +                                                                    \
     (UI_MIN_FEED_DOTS_Y - UI_MIN_GAP - UI_MIN_BELOW_STATUS_Y - UI_MIN_FEED_GROUP_H) / 2)
_Static_assert(UI_MIN_FEED_DOTS_Y - UI_MIN_GAP - UI_MIN_BELOW_STATUS_Y >= UI_MIN_FEED_GROUP_H,
               "the feed's middle tile does not fit between the status row and the dots");

/* The icons, as strokes on a 24-unit grid in tenths of a unit - the grid the
 * mockups were drawn on, so the shapes carry over as they are. */
typedef enum {
    UI_MIN_STROKE_END = 0,
    UI_MIN_STROKE_LINE,   // x1, y1, x2, y2
    UI_MIN_STROKE_RECT,   // x, y, w, h, radius
    UI_MIN_STROKE_CIRCLE, // cx, cy, r
    // A circle filled with the ground, so it cuts the line it sits on.
    UI_MIN_STROKE_KNOB, // cx, cy, r
    UI_MIN_STROKE_ARC,  // cx, cy, r, start, end in degrees, clockwise from 3 o'clock
} ui_min_stroke_kind_t;

typedef struct {
    uint8_t kind;
    int16_t v[5];
} ui_min_stroke_t;

#define LINE(a, b, c, d) {UI_MIN_STROKE_LINE, {a, b, c, d, 0}}
#define RECT(a, b, c, d, r) {UI_MIN_STROKE_RECT, {a, b, c, d, r}}
#define CIRCLE(a, b, r) {UI_MIN_STROKE_CIRCLE, {a, b, r, 0, 0}}
#define KNOB(a, b, r) {UI_MIN_STROKE_KNOB, {a, b, r, 0, 0}}
#define ARC(a, b, r, s, e) {UI_MIN_STROKE_ARC, {a, b, r, s, e}}
#define END {UI_MIN_STROKE_END, {0}}

// A set with a dial and a speaker grille, the aerial leaning off it.
static const ui_min_stroke_t s_icon_radio[] = {
    RECT(30, 80, 180, 120, 10), LINE(70, 80, 160, 30), CIRCLE(155, 140, 25),
    LINE(60, 120, 100, 120),    LINE(60, 150, 100, 150), END,
};
static const ui_min_stroke_t s_icon_usb[] = {
    RECT(70, 100, 100, 110, 15), RECT(90, 40, 60, 60, 0), LINE(110, 65, 110, 75),
    LINE(130, 65, 130, 75), END,
};
// A card with its corner cut and three contacts.
static const ui_min_stroke_t s_icon_sd[] = {
    LINE(60, 30, 150, 30),  LINE(150, 30, 180, 60), LINE(180, 60, 180, 210),
    LINE(180, 210, 60, 210), LINE(60, 210, 60, 30),  LINE(95, 60, 95, 90),
    LINE(120, 60, 120, 90), LINE(145, 60, 145, 90), END,
};
static const ui_min_stroke_t s_icon_bluetooth[] = {
    LINE(70, 75, 170, 165), LINE(170, 165, 120, 210), LINE(120, 210, 120, 30),
    LINE(120, 30, 170, 75), LINE(170, 75, 70, 165),   END,
};
// An aerial mast with waves going out both ways.
static const ui_min_stroke_t s_icon_fm[] = {
    CIRCLE(120, 100, 15),        LINE(120, 115, 120, 210),   ARC(120, 100, 50, 135, 225),
    ARC(120, 100, 50, 315, 45),  ARC(120, 100, 90, 140, 220), ARC(120, 100, 90, 320, 40),
    END,
};
// A screen on a stand: a server on the network.
static const ui_min_stroke_t s_icon_dlna[] = {
    RECT(40, 40, 160, 110, 10), LINE(80, 200, 160, 200), LINE(120, 150, 120, 200), END,
};
/* The service's spark, as an outline: the twelve rays measured for the
 * classic icon (tools/gen_feed_icons.py), centred on the grid. A record with
 * ticks round it came first and read as a gun sight (Ден, 2026-12-16). */
static const ui_min_stroke_t s_icon_yandex[] = {
    LINE(210, 130, 172, 122),
    LINE(172, 122, 201, 164),
    LINE(201, 164, 161, 132),
    LINE(161, 132, 174, 193),
    LINE(174, 193, 144, 137),
    LINE(144, 137, 117, 210),
    LINE(117, 210, 122, 131),
    LINE(122, 131, 44, 172),
    LINE(44, 172, 108, 112),
    LINE(108, 112, 30, 101),
    LINE(30, 101, 107, 92),
    LINE(107, 92, 55, 55),
    LINE(55, 55, 115, 77),
    LINE(115, 77, 93, 34),
    LINE(93, 34, 129, 67),
    LINE(129, 67, 134, 30),
    LINE(134, 30, 148, 65),
    LINE(148, 65, 170, 44),
    LINE(170, 44, 166, 74),
    LINE(166, 74, 195, 65),
    LINE(195, 65, 177, 89),
    LINE(177, 89, 209, 95),
    LINE(209, 95, 178, 107),
    LINE(178, 107, 210, 130),
    END,
};
// Three sliders - a gear's teeth are too fine for a line this thin.
static const ui_min_stroke_t s_icon_settings[] = {
    LINE(40, 70, 200, 70), LINE(40, 120, 200, 120), LINE(40, 170, 200, 170),
    KNOB(90, 70, 22),      KNOB(150, 120, 22),      KNOB(80, 170, 22), END,
};

#undef LINE
#undef RECT
#undef CIRCLE
#undef KNOB
#undef ARC
#undef END

static const ui_min_stroke_t *ui_min_feed_icon(ui_feed_item_t item)
{
    switch (item) {
    case UI_FEED_INTERNET_RADIO: return s_icon_radio;
    case UI_FEED_USB: return s_icon_usb;
    case UI_FEED_SD_CARD: return s_icon_sd;
    case UI_FEED_BLUETOOTH: return s_icon_bluetooth;
    case UI_FEED_FM: return s_icon_fm;
    case UI_FEED_DLNA: return s_icon_dlna;
    case UI_FEED_YANDEX: return s_icon_yandex;
    case UI_FEED_SETTINGS: return s_icon_settings;
    default: return NULL;
    }
}

static struct {
    lv_obj_t *panel;
    ui_min_status_t status;
    lv_obj_t *icons[UI_MIN_FEED_SLOTS];
    lv_obj_t *names[UI_MIN_FEED_SLOTS];
    lv_obj_t *playing;
    lv_obj_t *dots;
    lv_obj_t *now;
    ui_feed_item_t items[UI_MIN_FEED_SLOTS];
    uint32_t colours[UI_MIN_FEED_SLOTS];
    size_t dot_count;
    size_t dot_lit;
} s_feed;

// A grid value in tenths, in pixels across a box `size` wide.
static int32_t ui_min_feed_px(int32_t origin, int32_t value, int32_t size)
{
    return origin + (value * size + 120) / 240;
}

static void ui_min_feed_icon_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    const size_t slot = (size_t)(uintptr_t)lv_event_get_user_data(event);
    const ui_min_stroke_t *stroke = ui_min_feed_icon(s_feed.items[slot]);
    if (stroke == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const int32_t size = lv_area_get_width(&box);
    // The mockup's 0.9 unit on the large icon and 1.2 on the small one.
    const int32_t width = size >= 64 ? 3 : 2;
    const lv_color_t colour = lv_color_hex(s_feed.colours[slot]);
    for (; stroke->kind != UI_MIN_STROKE_END; ++stroke) {
        const int16_t *v = stroke->v;
        switch (stroke->kind) {
        case UI_MIN_STROKE_LINE: {
            lv_draw_line_dsc_t line;
            lv_draw_line_dsc_init(&line);
            line.color = colour;
            line.width = width;
            line.round_start = 1;
            line.round_end = 1;
            line.p1.x = ui_min_feed_px(box.x1, v[0], size);
            line.p1.y = ui_min_feed_px(box.y1, v[1], size);
            line.p2.x = ui_min_feed_px(box.x1, v[2], size);
            line.p2.y = ui_min_feed_px(box.y1, v[3], size);
            lv_draw_line(layer, &line);
            break;
        }
        case UI_MIN_STROKE_RECT: {
            lv_draw_rect_dsc_t rect;
            lv_draw_rect_dsc_init(&rect);
            rect.bg_opa = LV_OPA_TRANSP;
            rect.border_color = colour;
            rect.border_width = width;
            rect.radius = (v[4] * size + 120) / 240;
            const lv_area_t area = {
                .x1 = ui_min_feed_px(box.x1, v[0], size),
                .y1 = ui_min_feed_px(box.y1, v[1], size),
                .x2 = ui_min_feed_px(box.x1, v[0] + v[2], size),
                .y2 = ui_min_feed_px(box.y1, v[1] + v[3], size),
            };
            lv_draw_rect(layer, &rect, &area);
            break;
        }
        case UI_MIN_STROKE_CIRCLE:
        case UI_MIN_STROKE_KNOB: {
            lv_draw_rect_dsc_t ring;
            lv_draw_rect_dsc_init(&ring);
            ring.bg_opa = stroke->kind == UI_MIN_STROKE_KNOB ? LV_OPA_COVER : LV_OPA_TRANSP;
            ring.bg_color = lv_color_hex(UI_MIN_COLOR_GROUND);
            ring.border_color = colour;
            ring.border_width = width;
            ring.radius = LV_RADIUS_CIRCLE;
            const int32_t cx = ui_min_feed_px(box.x1, v[0], size);
            const int32_t cy = ui_min_feed_px(box.y1, v[1], size);
            const int32_t r = (v[2] * size + 120) / 240;
            const lv_area_t area = {.x1 = cx - r, .y1 = cy - r, .x2 = cx + r, .y2 = cy + r};
            lv_draw_rect(layer, &ring, &area);
            break;
        }
        case UI_MIN_STROKE_ARC: {
            lv_draw_arc_dsc_t arc;
            lv_draw_arc_dsc_init(&arc);
            arc.color = colour;
            arc.width = width;
            arc.rounded = 1;
            arc.center.x = ui_min_feed_px(box.x1, v[0], size);
            arc.center.y = ui_min_feed_px(box.y1, v[1], size);
            arc.radius = (uint16_t)((v[2] * size + 120) / 240);
            arc.start_angle = v[3];
            arc.end_angle = v[4];
            lv_draw_arc(layer, &arc);
            break;
        }
        default:
            break;
        }
    }
}

// The page dots, drawn rather than made of objects: there may be eight.
static void ui_min_feed_dots_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL || s_feed.dot_count == 0U) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const int32_t count = (int32_t)s_feed.dot_count;
    const int32_t span = (count - 1) * (UI_MIN_FEED_DOT + UI_MIN_FEED_DOT_GAP) +
                         UI_MIN_FEED_DOT_LIT;
    int32_t x = box.x1 + (lv_area_get_width(&box) - span) / 2;
    lv_draw_rect_dsc_t dot;
    lv_draw_rect_dsc_init(&dot);
    dot.radius = LV_RADIUS_CIRCLE;
    for (int32_t index = 0; index < count; ++index) {
        const bool lit = (size_t)index == s_feed.dot_lit;
        const int32_t width = lit ? UI_MIN_FEED_DOT_LIT : UI_MIN_FEED_DOT;
        dot.bg_color = lv_color_hex(lit ? UI_MIN_COLOR_TEXT : UI_MIN_FEED_COLOR_DOT);
        const lv_area_t area = {
            .x1 = x, .y1 = box.y1, .x2 = x + width - 1, .y2 = box.y1 + UI_MIN_FEED_DOT - 1,
        };
        lv_draw_rect(layer, &dot, &area);
        x += width + UI_MIN_FEED_DOT_GAP;
    }
}

void ui_min_feed_create(lv_obj_t *screen)
{
    if (screen == NULL || s_feed.panel != NULL) return;
    s_feed.panel = ui_min_fill_box(screen, 0, 0, TFT_WIDTH, TFT_HEIGHT, UI_MIN_ROLE_GROUND);
    ui_min_status_create(&s_feed.status, s_feed.panel);

    const int32_t axis = UI_MIN_FEED_ICON_Y + UI_MIN_FEED_ICON / 2;
    const int32_t centres[UI_MIN_FEED_SLOTS] = {
        UI_MIN_FEED_SIDE_W / 2 + UI_MIN_PAD_X / 2,
        TFT_WIDTH / 2,
        TFT_WIDTH - UI_MIN_FEED_SIDE_W / 2 - UI_MIN_PAD_X / 2,
    };
    for (size_t slot = 0; slot < UI_MIN_FEED_SLOTS; ++slot) {
        const bool middle = slot == UI_MIN_FEED_SLOTS / 2U;
        const int32_t size = middle ? UI_MIN_FEED_ICON : UI_MIN_FEED_SIDE_ICON;
        s_feed.icons[slot] = ui_min_box(s_feed.panel, centres[slot] - size / 2, axis - size / 2,
                                        size, size);
        lv_obj_add_event_cb(s_feed.icons[slot], ui_min_feed_icon_draw, LV_EVENT_DRAW_MAIN,
                            (void *)(uintptr_t)slot);
        s_feed.items[slot] = UI_FEED_ITEM_COUNT;
        const int32_t name_w = middle ? TFT_WIDTH - 2 * UI_MIN_FEED_SIDE_W : UI_MIN_FEED_SIDE_W;
        s_feed.names[slot] =
            ui_min_label(s_feed.panel, middle ? UI_MIN_FONT_EMPH : UI_MIN_FONT_CAPTION,
                         middle ? UI_MIN_ROLE_TEXT : UI_MIN_ROLE_FEED_NEAR);
        lv_label_set_long_mode(s_feed.names[slot], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(s_feed.names[slot], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_size(s_feed.names[slot], name_w,
                        middle ? UI_MIN_EMPH_LINE_H : UI_MIN_CAPTION_LINE_H);
        lv_obj_set_pos(s_feed.names[slot], centres[slot] - name_w / 2,
                       axis + size / 2 + UI_MIN_GAP);
        if (!middle && !UI_MIN_FEED_ROOMY) ui_min_set_hidden(s_feed.names[slot], true);
    }
    s_feed.playing = ui_min_label(s_feed.panel, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_ACCENT);
    lv_obj_set_style_text_letter_space(s_feed.playing, 2, 0);
    lv_obj_set_style_text_align(s_feed.playing, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(s_feed.playing, TFT_WIDTH, UI_MIN_CAPTION_LINE_H);
    lv_obj_set_pos(s_feed.playing, 0,
                   UI_MIN_FEED_ICON_Y + UI_MIN_FEED_ICON + UI_MIN_GAP + UI_MIN_EMPH_LINE_H);

    s_feed.dots = ui_min_box(s_feed.panel, 0, UI_MIN_FEED_DOTS_Y, TFT_WIDTH, UI_MIN_FEED_DOT);
    lv_obj_add_event_cb(s_feed.dots, ui_min_feed_dots_draw, LV_EVENT_DRAW_MAIN, NULL);

    s_feed.now = ui_min_label(s_feed.panel, UI_MIN_FONT_CAPTION, UI_MIN_ROLE_BUFFER);
    lv_label_set_long_mode(s_feed.now, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(s_feed.now, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(s_feed.now, UI_MIN_W, UI_MIN_CAPTION_LINE_H);
    lv_obj_set_pos(s_feed.now, UI_MIN_PAD_X, UI_MIN_FEED_NOW_Y);
    if (!UI_MIN_FEED_ROOMY) ui_min_set_hidden(s_feed.now, true);
}

bool ui_min_feed_active(void)
{
    return s_feed.panel != NULL;
}

void ui_min_feed_update(const ui_min_feed_input_t *input)
{
    if (!ui_min_feed_active() || input == NULL) return;
    for (size_t slot = 0; slot < UI_MIN_FEED_SLOTS; ++slot) {
        const bool middle = slot == UI_MIN_FEED_SLOTS / 2U;
        const uint32_t colour = middle ? (input->enabled[slot] ? UI_MIN_COLOR_TEXT
                                                               : UI_MIN_FEED_COLOR_DISABLED)
                                       : (input->enabled[slot] ? UI_MIN_FEED_COLOR_NEAR
                                                               : UI_MIN_FEED_COLOR_NEAR_DISABLED);
        // Redrawn only on a change: the strokes cost more than a label.
        if (input->items[slot] != s_feed.items[slot] || colour != s_feed.colours[slot]) {
            s_feed.items[slot] = input->items[slot];
            if (colour != s_feed.colours[slot]) {
                s_feed.colours[slot] = colour;
                lv_obj_set_style_text_color(s_feed.names[slot], lv_color_hex(colour), 0);
            }
            lv_obj_invalidate(s_feed.icons[slot]);
        }
        ui_min_set_text(s_feed.names[slot], input->names[slot]);
    }
    ui_min_set_text(s_feed.status.title, input->title != NULL ? input->title : "");
    ui_min_set_text(s_feed.playing, input->playing != NULL ? input->playing : "");
    if (input->dots != s_feed.dot_count || input->lit != s_feed.dot_lit) {
        s_feed.dot_count = input->dots;
        s_feed.dot_lit = input->lit;
        lv_obj_invalidate(s_feed.dots);
    }
    ui_min_set_text(s_feed.now, input->now != NULL ? input->now : "");
}

/* The names follow the theme on the next update, which compares colours, not
 * states; the strokes and the dots read it as they draw. */
void ui_min_feed_repaint(void)
{
    if (ui_min_feed_active()) lv_obj_invalidate(s_feed.panel);
}

void ui_min_feed_update_status(const ui_minimal_status_t *status)
{
    if (!ui_min_feed_active()) return;
    ui_min_status_update(&s_feed.status, status);
}

lv_obj_t *ui_min_feed_temperature(void)
{
    return s_feed.status.temperature;
}

lv_obj_t *ui_min_feed_slot(size_t slot)
{
    return ui_min_feed_active() && slot < UI_MIN_FEED_SLOTS ? s_feed.icons[slot] : NULL;
}
