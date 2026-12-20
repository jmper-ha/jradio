#pragma once

#include "lvgl.h"

/* The wired network's mark, the one Ubuntu shows for a cable: a box on top,
 * a stem down to a bar, and a box under each end of it. UI_WIRED_ICON_W x
 * UI_WIRED_ICON_H at scale 1; both styles draw it where the Wi-Fi bars stand
 * while the network is the cable. */
#define UI_WIRED_ICON_W 15
#define UI_WIRED_ICON_H 13

/* Drawn centred in `box`, at the largest whole scale that fits it. */
void ui_wired_icon_draw(lv_layer_t *layer, const lv_area_t *box, lv_color_t colour);
