#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "audio_source.h"
#include "device_text.h"
#include "board_input.h"

typedef enum {
    UI_MENU_ITEM_INTERNET_RADIO = 0,
    UI_MENU_ITEM_USB_FILES,
    UI_MENU_ITEM_SD_CARD,
    UI_MENU_ITEM_BLUETOOTH,
    UI_MENU_ITEM_FM_RADIO,
    UI_MENU_ITEM_DLNA,
    UI_MENU_ITEM_YANDEX_MUSIC,
    /* Not a source. Kept last so the sources stay a contiguous run at the top
     * of the main screen. */
    UI_MENU_ITEM_SETTINGS,
    UI_MENU_ITEM_COUNT,
} ui_menu_item_t;

/* Which switchable sources are showing, one bit per item.
 *
 * A mask rather than a flag per source: it was a single `bool yandex_visible`
 * threaded through every function below, and the second switch would have made
 * that two booleans in a row at eighty call sites - an argument order nobody
 * can check by reading. The build still decides first; these bits only say
 * what Settings has been told. */
typedef uint32_t ui_menu_visible_mask_t;
#define UI_MENU_VISIBLE(item) ((ui_menu_visible_mask_t)1U << (unsigned)(item))
#define UI_MENU_VISIBLE_ALL ((ui_menu_visible_mask_t)~(ui_menu_visible_mask_t)0U)

typedef struct {
    uint8_t selected_index;
    ui_menu_visible_mask_t visible;
} ui_menu_state_t;

void ui_menu_init(ui_menu_state_t *state);

/* Every item except internet radio and Settings can be missing. Which ones is
 * settled by the build, from board_options.h: a source whose part is not
 * wired, or whose feature is FEATURE_OFF, has no row at all - the device must
 * not offer what it cannot do.
 *
 * Yandex Music and the media server can also come and go while the firmware
 * runs, through their switches in Settings, which is why they are carried in
 * the mask. A firmware built without one ignores its bit, which is why the
 * setter takes the state instead of the caller storing the answer itself.
 * Setting it moves the cursor off a row that just disappeared. */
void ui_menu_set_source_visible(ui_menu_state_t *state, ui_menu_item_t item, bool visible);
ui_menu_visible_mask_t ui_menu_visible_mask(const ui_menu_state_t *state);

/* Whether the row can be started right now, as opposed to whether it is on the
 * screen at all. Two sources need a network and are useless without one; the
 * row stays, drawn dim, because a row that disappeared when the Wi-Fi dropped
 * would move everything under it and leave the visitor wondering what they had
 * lost. The build's own answer is checked first: a row that is not there
 * cannot be enabled. */
bool ui_menu_item_is_enabled(ui_menu_item_t item, ui_menu_visible_mask_t visible,
                             bool wifi_connected);

/* The two home screens draw a run of rows; the model stores items. These
 * convert between them with the hidden items taken out, so neither screen has
 * to know which item that is. A hidden item has no position and reports 0. */
bool ui_menu_item_is_visible(ui_menu_item_t item, ui_menu_visible_mask_t visible);
uint8_t ui_menu_visible_count(ui_menu_visible_mask_t visible);
uint8_t ui_menu_visible_position(ui_menu_item_t item, ui_menu_visible_mask_t visible);
ui_menu_item_t ui_menu_visible_item_at(uint8_t position, ui_menu_visible_mask_t visible);
/* First row to draw when only `fit` rows go on the panel: the window follows
 * the cursor off either edge and otherwise stays where `top` had it, so the
 * rows do not move under a cursor that is already in view. Eight items at
 * the title face's line need 192 px under the strip, which a 170 or 142 px
 * panel has not got. */
uint8_t ui_menu_window_top(uint8_t top, uint8_t cursor_row, uint8_t count, uint8_t fit);
/* The next visible item in `direction`, wrapping. Shared with the feed screen,
 * which moves over the same items in a carousel. */
ui_menu_item_t ui_menu_item_step(ui_menu_item_t item, int direction,
                                 ui_menu_visible_mask_t visible);

/* Whether a home screen is worth showing at all, given how many rows it would
 * have. Internet radio and Settings are always among them, so two rows means
 * the screen offers no choice: it costs a press to reach either of the only
 * two places there are. A build like that has no home screen, and the long
 * press swaps between the two directly.
 *
 * Takes the count rather than reading the build's own answer so that both
 * configurations can be tested from a host build, which necessarily has only
 * one of them. */
bool ui_menu_home_screen_needed(uint8_t visible_count);
bool ui_menu_handle_input(ui_menu_state_t *state, board_input_action_t action);
bool ui_menu_select_source(ui_menu_state_t *state, audio_source_t source);
/* The cursor onto a row picked out by touch. False for a row that is hidden. */
bool ui_menu_select_item(ui_menu_state_t *state, ui_menu_item_t item);
uint8_t ui_menu_selected_index(const ui_menu_state_t *state);
const char *ui_menu_item_label(ui_menu_item_t item, device_language_t language);
/* The item shown rank-th from the top, visible or not - the screens' order,
 * which is not the enum's. */
ui_menu_item_t ui_menu_item_in_order(uint8_t rank);
audio_source_t ui_menu_activate(const ui_menu_state_t *state);
/* The source an item opens; AUDIO_SOURCE_NONE for Settings and for no item.
 * What the minimal menu asks to find the playing source's row. */
audio_source_t ui_menu_item_source(ui_menu_item_t item);

/* True when the highlighted row opens the settings screen instead of starting
 * a source. Needed because ui_menu_activate() reports AUDIO_SOURCE_NONE both
 * for settings and for the sources that have no implementation yet. */
bool ui_menu_selection_is_settings(const ui_menu_state_t *state);
