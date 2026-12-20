#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "lvgl.h"

#include "ui_feed_model.h"
#include "ui_minimal_parts.h"

/* The feed home screen in the minimal style: an opaque panel over the classic
 * feed, like the player and the lists.
 *
 * Three tiles on every panel - the one in the middle large and white with its
 * name under it, its neighbours small and grey - then the page dots, and at
 * the bottom what is playing. The icons are thin line drawings drawn as
 * vectors from a 24-unit grid rather than bitmaps: one set serves every size,
 * and the neighbours are the same drawing in a dimmer colour. */

#define UI_MIN_FEED_SLOTS 3

typedef struct {
    // Left to right, the selected one in the middle.
    ui_feed_item_t items[UI_MIN_FEED_SLOTS];
    // False for an item that cannot be used now - a source with no network.
    bool enabled[UI_MIN_FEED_SLOTS];
    const char *names[UI_MIN_FEED_SLOTS];
    // The status row's name for the screen.
    const char *title;
    // "ИГРАЕТ" under the middle item when it is the source that plays, or NULL.
    const char *playing;
    // How many dots, and which is lit.
    size_t dots;
    size_t lit;
    // "Исполнитель — трек", or empty when nothing plays.
    const char *now;
} ui_min_feed_input_t;

void ui_min_feed_create(lv_obj_t *screen);

// Whether the panel was built - the minimal style was chosen at this boot.
void ui_min_feed_repaint(void);
bool ui_min_feed_active(void);

void ui_min_feed_update(const ui_min_feed_input_t *input);

void ui_min_feed_update_status(const ui_minimal_status_t *status);

// A slot's icon, for ui.c's touch to find where the tiles stand.
lv_obj_t *ui_min_feed_slot(size_t slot);
// And its temperature, for the weather.
lv_obj_t *ui_min_feed_temperature(void);
