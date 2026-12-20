#include "ui_wired_icon.h"

void ui_wired_icon_draw(lv_layer_t *layer, const lv_area_t *box, lv_color_t colour)
{
    // The mark's parts at scale 1, from the screenshot (Ден, 2026-12-20).
    static const lv_area_t k_parts[] = {
        {5, 0, 9, 3},     // the box on top
        {7, 4, 7, 5},     // its stem
        {2, 6, 12, 6},    // the bar
        {2, 7, 2, 8},     // the left leg
        {12, 7, 12, 8},   // the right leg
        {0, 9, 4, 12},    // the box at the left
        {10, 9, 14, 12},  // the box at the right
    };
    if (layer == NULL || box == NULL) return;
    const int32_t width = lv_area_get_width(box);
    const int32_t height = lv_area_get_height(box);
    int32_t scale = LV_MIN(width / UI_WIRED_ICON_W, height / UI_WIRED_ICON_H);
    if (scale < 1) scale = 1;
    const int32_t left = box->x1 + (width - UI_WIRED_ICON_W * scale) / 2;
    const int32_t top = box->y1 + (height - UI_WIRED_ICON_H * scale) / 2;

    lv_draw_rect_dsc_t part;
    lv_draw_rect_dsc_init(&part);
    part.bg_color = colour;
    part.bg_opa = LV_OPA_COVER;
    for (size_t i = 0U; i < sizeof(k_parts) / sizeof(k_parts[0]); ++i) {
        const lv_area_t area = {
            .x1 = left + k_parts[i].x1 * scale,
            .y1 = top + k_parts[i].y1 * scale,
            .x2 = left + (k_parts[i].x2 + 1) * scale - 1,
            .y2 = top + (k_parts[i].y2 + 1) * scale - 1,
        };
        lv_draw_rect(layer, &part, &area);
    }
}
