#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "board_features.h"

typedef enum {
    UI_SETTINGS_GROUP_LANGUAGE = 0,
    UI_SETTINGS_GROUP_GENERAL,
    UI_SETTINGS_GROUP_SOUND,
    UI_SETTINGS_GROUP_DISPLAY,
    UI_SETTINGS_GROUP_COUNT,
} ui_settings_group_t;

typedef enum {
    UI_SETTINGS_ROW_LANGUAGE_GROUP = 0,
    UI_SETTINGS_ROW_LANGUAGE_FIELD,
    UI_SETTINGS_ROW_GENERAL_GROUP,
    UI_SETTINGS_ROW_HOME_SCREEN_FIELD,
    UI_SETTINGS_ROW_SCROLL_FIELD,
    UI_SETTINGS_ROW_BUFFER_FIELD,
    UI_SETTINGS_ROW_AUTOPLAY_FIELD,
    UI_SETTINGS_ROW_FILES_END_FIELD,
    /* One switch, not the service and the pin: those are the page's. Off is
     * off, and on is whichever service the page last chose. */
    UI_SETTINGS_ROW_WEATHER_FIELD,
    /* Present in the enum whether or not the feature is built, so the row ids
     * do not shift with a build option; the model simply never hands it out.
     * A build without Yandex Music has no switch for it in General. */
    UI_SETTINGS_ROW_YANDEX_FIELD,
    UI_SETTINGS_ROW_DLNA_FIELD,
    /* The module as an output - the sound goes to a speaker over Bluetooth
     * instead of the DAC. Only the switch here; which speaker is the page's,
     * where a list can be shown. */
    UI_SETTINGS_ROW_BT_OUTPUT_FIELD,
    /* How far one encoder detent moves the volume. Last in General: set once
     * for the amplifier, then left. */
    UI_SETTINGS_ROW_VOLUME_STEP_FIELD,
    /* The tone controls - two numbers the knob edits a decibel a detent -
     * and loudness, a strength the click steps through and a switch for
     * whether it lifts the treble as well. Their own group rather than more
     * of General: they are what gets touched again, with a new speaker or a
     * new room, long after the rest was set once. */
    UI_SETTINGS_ROW_SOUND_GROUP,
    UI_SETTINGS_ROW_TONE_BASS_FIELD,
    UI_SETTINGS_ROW_TONE_TREBLE_FIELD,
    // Left and right, a step a detent; beside the tone, a speaker's setting.
    UI_SETTINGS_ROW_BALANCE_FIELD,
    UI_SETTINGS_ROW_LOUDNESS_FIELD,
    UI_SETTINGS_ROW_LOUDNESS_TREBLE_FIELD,
    // One station as loud as the next: a switch.
    UI_SETTINGS_ROW_LEVEL_NORMALIZE_FIELD,
    // A new station rising from silence: a switch, beside the levelling.
    UI_SETTINGS_ROW_SOFT_START_FIELD,
    /* FM against the other sources, a decibel a detent. Only on a board with
     * a tuner; last in Sound, since it is set once for the tuner. */
    UI_SETTINGS_ROW_FM_GAIN_FIELD,
    /* The sound on S/PDIF instead of the DAC: a switch, only on a board that
     * wires the output. After the FM level - set once, for the receiver. */
    UI_SETTINGS_ROW_SPDIF_OUTPUT_FIELD,
    UI_SETTINGS_ROW_DISPLAY_GROUP,
    /* Standard or Minimal - the whole look, so first in Display. A click
     * flips it; it takes effect after a restart. */
    UI_SETTINGS_ROW_STYLE_FIELD,
    UI_SETTINGS_ROW_BRIGHTNESS_FIELD,
    /* The mode only. Its wait and its idle level are numbers nobody sets
     * twice, and they stayed on the page when the panel's two rows for them
     * went on 2026-09-12: a screen three rows tall has no room for a knob
     * that turns a value nothing on the panel follows. */
    UI_SETTINGS_ROW_SCREENSAVER_FIELD,
    UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD,
    UI_SETTINGS_ROW_FLIP_HORIZONTAL_FIELD,
    /* Next to the flips because it answers the same complaint - a module
     * that is not the author's: IPS and TN glass invert the other way round. */
    UI_SETTINGS_ROW_INVERT_COLORS_FIELD,
    /* The panel's colours, a click stepping through the presets. Last in
     * Display: chosen once for the glass, like the three above it. */
    UI_SETTINGS_ROW_THEME_FIELD,
    /* The last row of the list, and in no group: what it opens is not a
     * setting and has nothing to change. It sits after the groups rather than
     * inside one because it is about the device as a whole - the versions it
     * is running and who wrote it. */
    UI_SETTINGS_ROW_ABOUT,
    /* The band along the bottom of the screen, which shows the address of the
     * web UI. It is not a setting and it is not in the list - it is drawn
     * where it always is - but it is the last thing the cursor reaches, so it
     * is a row here. Reachable only with every group collapsed, like the
     * headings it follows. */
    UI_SETTINGS_ROW_ADDRESS_BAND,
} ui_settings_row_id_t;

typedef enum {
    UI_SETTINGS_ROW_GROUP = 0,
    UI_SETTINGS_ROW_FIELD,
    /* Drawn in the list like a field, but it belongs to no group and holds no
     * value - a press opens something instead of changing something. Its own
     * kind so the screen does not have to test the id to know that. */
    UI_SETTINGS_ROW_ACTION,
    UI_SETTINGS_ROW_BAND,
} ui_settings_row_kind_t;

typedef struct {
    ui_settings_row_id_t id;
    ui_settings_group_t group;
    ui_settings_row_kind_t kind;
} ui_settings_row_t;

typedef enum {
    UI_SETTINGS_MODEL_NO_CHANGE = 0,
    UI_SETTINGS_MODEL_CHANGED,
} ui_settings_model_result_t;

typedef struct {
    int expanded_group;
    size_t cursor;
    /* First row drawn, so the list can be longer than the screen. Adjusted by
     * ui_settings_model_window_top() rather than set directly. */
    size_t window_top;
    /* Armed by a click on a number field: the encoder then changes the value
     * instead of moving the cursor. One knob does both jobs, so which job it
     * is doing has to be a state, and one the screen can show. */
    bool editing;
    /* Whether this device has a home screen at all, taken at init. Decides
     * one row: the choice between the list and the carousel means nothing on
     * a device that shows neither. */
    bool home_screen;
} ui_settings_model_t;

/* Brightness runs 10..100 rather than 0..100: the panel is unreadable below
 * about 10, and 0 looks like the device died. The top used to be 90 for no
 * reason anybody could name - the backlight's own limit is 100 and the setting
 * has always accepted it - so the last tenth was simply out of reach from the
 * device (Ден asked for it back, 2026-09-18). The step is what one detent
 * changes - fine enough to settle on a level, coarse enough to cross the range
 * without grinding the knob. */
#define UI_SETTINGS_BRIGHTNESS_MIN 10
#define UI_SETTINGS_BRIGHTNESS_MAX 100
#define UI_SETTINGS_BRIGHTNESS_STEP 5

/* `home_screen` is what ui_menu_home_screen_needed() says for the device as it
 * is running right now - see the field it sets. */
void ui_settings_model_init(ui_settings_model_t *model, bool home_screen);
/* Whether the Bluetooth module is on this board, from the wiring. Once, at
 * boot, before the settings screen is first built. */
void ui_settings_model_set_bluetooth(bool fitted);
// The same for the FM tuner, whose level row is there only with one.
void ui_settings_model_set_fm(bool fitted);
// And for the S/PDIF output, whose switch is there only with one.
void ui_settings_model_set_spdif(bool fitted);
/* Whether the panel is built in the minimal style, whose player draws the
 * buffer one way only: the row that picks how is not there. */
void ui_settings_model_set_minimal(bool minimal);
ui_settings_model_result_t ui_settings_model_move(ui_settings_model_t *model, int direction);
ui_settings_model_result_t ui_settings_model_activate(ui_settings_model_t *model);
ui_settings_row_id_t ui_settings_model_selected(const ui_settings_model_t *model);
/* How many rows the list holds - what the screen draws, including the About
 * row at the end. The address band is one past that: it is a cursor position,
 * not a row to draw, so counting it here would scroll the list to make room
 * for something already on screen. */
size_t ui_settings_model_row_count(const ui_settings_model_t *model);
/* Answers the band for `index == ui_settings_model_row_count()`, which is how
 * the cursor's position past the end of the list is read back. */
ui_settings_row_t ui_settings_model_row_at(const ui_settings_model_t *model, size_t index);
bool ui_settings_model_is_expanded(const ui_settings_model_t *model, ui_settings_group_t group);

/* True for the fields the encoder edits in place instead of toggling. */
bool ui_settings_row_is_number(ui_settings_row_id_t id);
bool ui_settings_model_is_editing(const ui_settings_model_t *model);
/* Arms or disarms editing of the field under the cursor. NO_CHANGE on a row
 * that holds no number, which is what keeps the click a toggle everywhere
 * else. */
ui_settings_model_result_t ui_settings_model_toggle_edit(ui_settings_model_t *model);

/* First model row to draw, given how many rows fit. Moves as little as it can:
 * the window follows the cursor off either edge and otherwise stays put, so
 * the list does not jump under a cursor that is already visible. Takes a
 * mutable model because scrolling is a change to remember, not a view derived
 * fresh each frame. */
size_t ui_settings_model_window_top(ui_settings_model_t *model, size_t visible_count);
/* Moves the window one row without being asked by the cursor, for the arrows
 * under a finger. The cursor is carried along when the window would otherwise
 * leave it behind, since the window follows it back on the next draw. Refused
 * at either end, on a number being edited, and where the cursor would have to
 * leave an open group. */
ui_settings_model_result_t ui_settings_model_scroll(ui_settings_model_t *model, int direction,
                                                    size_t visible_count);
/* True when there are rows above or below the window - what the screen needs
 * to say the list continues. */
bool ui_settings_model_has_rows_above(const ui_settings_model_t *model);
bool ui_settings_model_has_rows_below(const ui_settings_model_t *model, size_t visible_count);

/* One detent, clamped to the range. Separate from the model because the value
 * lives in settings.csv, not here: the screen owns how it is reached, the
 * settings own what it is. */
int ui_settings_brightness_step(int value, int direction);
int ui_settings_brightness_clamp(int value);
/* The volume per encoder detent, one percent per detent while it is being
 * set. Mirrors DEVICE_VOLUME_STEP_MIN/MAX, which this component cannot see. */
#define UI_SETTINGS_VOLUME_STEP_MIN 1
#define UI_SETTINGS_VOLUME_STEP_MAX 20
int ui_settings_volume_step_step(int value, int direction);
/* A tone control, one decibel per detent. Mirrors DEVICE_TONE_DB_MIN/MAX. */
#define UI_SETTINGS_TONE_MIN (-12)
#define UI_SETTINGS_TONE_MAX 12
int ui_settings_tone_step(int value, int direction);
/* The FM level, one decibel per detent. Mirrors DEVICE_FM_GAIN_DB_MIN/MAX. */
#define UI_SETTINGS_FM_GAIN_MIN (-6)
#define UI_SETTINGS_FM_GAIN_MAX 12
int ui_settings_fm_gain_step(int value, int direction);
/* The balance, a step per detent. Mirrors DEVICE_BALANCE_MIN/MAX. */
#define UI_SETTINGS_BALANCE_MIN (-10)
#define UI_SETTINGS_BALANCE_MAX 10
int ui_settings_balance_step(int value, int direction);
