#include "ui_settings_model.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

/* Every model here is built with a home screen, which is the ordinary device;
 * the one without is what test_a_device_with_no_home_screen_drops_that_row()
 * covers. */

static void test_collapsed_groups_and_cursor(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    /* Four headings and About, which is always the last row of the list. */
    assert(ui_settings_model_row_count(&model) == 5U);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_LANGUAGE_GROUP);

    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_GENERAL_GROUP);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_SOUND_GROUP);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_DISPLAY_GROUP);
    /* Then About, the last row that is drawn... */
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_ABOUT);
    assert(ui_settings_model_row_at(&model, model.cursor).kind == UI_SETTINGS_ROW_ACTION);
    /* ...and one stop past it the address band along the bottom, which is a
     * cursor position and not a row. It is where the cursor ends up, and only
     * then does the screen stop. */
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_ADDRESS_BAND);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_move(&model, -1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_ABOUT);
}

static void test_the_address_band_is_a_stop_not_a_row(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    const size_t count = ui_settings_model_row_count(&model);
    /* The band is not counted among the rows the screen draws: it is painted
     * along the bottom whatever the list is doing, and counting it would make
     * the window scroll to reveal something already on screen. Four headings
     * and About are what is counted - About *is* drawn, which is exactly the
     * difference between the two. */
    assert(count == 5U);
    const ui_settings_row_t band = ui_settings_model_row_at(&model, count);
    assert(band.id == UI_SETTINGS_ROW_ADDRESS_BAND);
    assert(band.kind == UI_SETTINGS_ROW_BAND);
    /* And it holds no number, so a click there is never the knob being armed. */
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_ADDRESS_BAND));

    model.cursor = count;
    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(!ui_settings_model_is_editing(&model));
    /* Nor is it a group to open. */
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_ADDRESS_BAND);

    /* With a group open the cursor stays in it, so the band cannot be reached
     * from inside one - the same rule the headings follow. */
    ui_settings_model_init(&model, true);
    (void)ui_settings_model_move(&model, 1);
    (void)ui_settings_model_move(&model, 1);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    while (ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED) {
        assert(ui_settings_model_selected(&model) != UI_SETTINGS_ROW_ADDRESS_BAND);
        /* About follows the same rule, and for the same reason: it is in no
         * group, so an open group pens the cursor away from it. */
        assert(ui_settings_model_selected(&model) != UI_SETTINGS_ROW_ABOUT);
    }
}

static void test_about_is_the_last_row_and_opens_rather_than_changes(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    const size_t count = ui_settings_model_row_count(&model);
    const ui_settings_row_t about = ui_settings_model_row_at(&model, count - 1U);
    assert(about.id == UI_SETTINGS_ROW_ABOUT);
    /* Its own kind, so the screen can tell "press opens something" from
     * "press changes a value" without testing the id. */
    assert(about.kind == UI_SETTINGS_ROW_ACTION);
    /* In no group, like the band - it is about the device, not about one of
     * the three things the groups collect. */
    assert(about.group == UI_SETTINGS_GROUP_COUNT);

    model.cursor = count - 1U;
    /* Holds no number and is no group, so neither the knob nor an expand can
     * be armed on it. What a press does is the screen's business. */
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_ABOUT));
    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_ABOUT);

    /* It is there whatever else the screen is showing: opening a group adds
     * that group's fields above it and leaves it last. */
    ui_settings_model_init(&model, true);
    (void)ui_settings_model_move(&model, 1);
    (void)ui_settings_model_activate(&model);
    const size_t expanded = ui_settings_model_row_count(&model);
    assert(ui_settings_model_row_at(&model, expanded - 1U).id == UI_SETTINGS_ROW_ABOUT);

    /* And on a device with no home screen, where a row is taken away rather
     * than added. */
    ui_settings_model_init(&model, false);
    const size_t no_home = ui_settings_model_row_count(&model);
    assert(ui_settings_model_row_at(&model, no_home - 1U).id == UI_SETTINGS_ROW_ABOUT);
}

static void test_the_band_does_not_scroll_the_list(void)
{
    /* The list is short enough to fit today, but the window is what would move
     * if the band were ever counted as a row - so the check is written against
     * a window too small for the list rather than against today's numbers. */
    const size_t visible = 2U;
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    const size_t count = ui_settings_model_row_count(&model);
    model.cursor = count - 1U;
    const size_t top = ui_settings_model_window_top(&model, visible);
    assert(top == count - visible);
    /* Onto the band: the rows stay exactly where the last row left them. */
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_ADDRESS_BAND);
    assert(ui_settings_model_window_top(&model, visible) == top);
    assert(!ui_settings_model_has_rows_below(&model, visible));
}

static void test_expand_limits_cursor_to_group(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_row_count(&model) == 6U);
    assert(ui_settings_model_row_at(&model, 0U).id == UI_SETTINGS_ROW_LANGUAGE_GROUP);
    assert(ui_settings_model_row_at(&model, 1U).id == UI_SETTINGS_ROW_LANGUAGE_FIELD);
    assert(ui_settings_model_row_at(&model, 1U).kind == UI_SETTINGS_ROW_FIELD);

    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_LANGUAGE_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_LANGUAGE_FIELD);
    assert(ui_settings_model_move(&model, -1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_LANGUAGE_GROUP);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_row_count(&model) == 5U);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_LANGUAGE_GROUP);
}

static void test_each_group_has_expected_fields(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    /* General holds home screen, scrolling, the buffer reading, autoplay, what
     * the file player does at the end of a folder and the weather switch, plus the Yandex Music and DLNA switches in a build
     * that has those features - the rows here that a board option can take
     * away. */
    assert(ui_settings_model_row_count(&model) ==
           12U + BOARD_HAS_YANDEX_MUSIC + BOARD_HAS_DLNA + BOARD_HAS_BLUETOOTH);
    assert(ui_settings_model_row_at(&model, 2U).id == UI_SETTINGS_ROW_HOME_SCREEN_FIELD);
    assert(ui_settings_model_row_at(&model, 3U).id == UI_SETTINGS_ROW_SCROLL_FIELD);
    assert(ui_settings_model_row_at(&model, 4U).id == UI_SETTINGS_ROW_BUFFER_FIELD);
    assert(ui_settings_model_row_at(&model, 5U).id == UI_SETTINGS_ROW_AUTOPLAY_FIELD);

    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_HOME_SCREEN_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_SCROLL_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_BUFFER_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_AUTOPLAY_FIELD);
    // Two values the press flips between, like the buffer reading.
    assert(ui_settings_model_row_at(&model, 6U).id == UI_SETTINGS_ROW_FILES_END_FIELD);

    /* The minimal style draws the buffer one way, so the row choosing how is
     * gone and autoplay moves up into its place. */
    ui_settings_model_set_minimal(true);
    assert(ui_settings_model_row_count(&model) ==
           11U + BOARD_HAS_YANDEX_MUSIC + BOARD_HAS_DLNA + BOARD_HAS_BLUETOOTH);
    assert(ui_settings_model_row_at(&model, 4U).id == UI_SETTINGS_ROW_AUTOPLAY_FIELD);
    ui_settings_model_set_minimal(false);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_FILES_END_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_FILES_END_FIELD));
    /* The weather is one switch here; the service and the pin are the page's.
     * A choice, not a number - the knob never captures it. */
    assert(ui_settings_model_row_at(&model, 7U).id == UI_SETTINGS_ROW_WEATHER_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_WEATHER_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_WEATHER_FIELD));
#if BOARD_HAS_YANDEX_MUSIC
    assert(ui_settings_model_row_at(&model, 8U).id == UI_SETTINGS_ROW_YANDEX_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_YANDEX_FIELD);
#endif
#if BOARD_HAS_DLNA
    assert(ui_settings_model_row_at(&model, 8U + BOARD_HAS_YANDEX_MUSIC).id ==
           UI_SETTINGS_ROW_DLNA_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_DLNA_FIELD);
#endif
#if BOARD_HAS_BLUETOOTH
    /* The module as an output: a switch here, the speaker on the page. */
    assert(ui_settings_model_row_at(&model, 8U + BOARD_HAS_YANDEX_MUSIC + BOARD_HAS_DLNA).id ==
           UI_SETTINGS_ROW_BT_OUTPUT_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_BT_OUTPUT_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_BT_OUTPUT_FIELD));
#endif
    /* The encoder's volume step, last: a number the knob edits like the
     * brightness. */
    const size_t encoder_row =
        8U + BOARD_HAS_YANDEX_MUSIC + BOARD_HAS_DLNA + BOARD_HAS_BLUETOOTH;
    assert(ui_settings_model_row_at(&model, encoder_row).id ==
           UI_SETTINGS_ROW_VOLUME_STEP_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_VOLUME_STEP_FIELD);
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_VOLUME_STEP_FIELD));
    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_is_editing(&model));
    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_CHANGED);
    /* And the cursor still cannot walk out of the expanded group. */
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_NO_CHANGE);
}

static void test_the_display_group_holds_a_number_the_knob_edits(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    assert(!ui_settings_model_is_editing(&model));
    /* Down to Display and open it: the style first, a choice the click flips,
     * then brightness, then the screensaver's mode - its wait and its idle
     * level are the page's, since 2026-09-12 - then the two flips. */
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_DISPLAY_GROUP);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_row_count(&model) == 12U);
    assert(ui_settings_model_row_at(&model, 4U).id == UI_SETTINGS_ROW_STYLE_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_STYLE_FIELD));
    assert(ui_settings_model_row_at(&model, 5U).id == UI_SETTINGS_ROW_BRIGHTNESS_FIELD);
    assert(ui_settings_model_row_at(&model, 6U).id == UI_SETTINGS_ROW_SCREENSAVER_FIELD);
    assert(ui_settings_model_row_at(&model, 7U).id == UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD);
    assert(ui_settings_model_row_at(&model, 8U).id == UI_SETTINGS_ROW_FLIP_HORIZONTAL_FIELD);
    assert(ui_settings_model_row_at(&model, 9U).id == UI_SETTINGS_ROW_INVERT_COLORS_FIELD);
    /* The theme last, a choice the click steps through - not a number the
     * knob takes. */
    assert(ui_settings_model_row_at(&model, 10U).id == UI_SETTINGS_ROW_THEME_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_THEME_FIELD));

    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_STYLE_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_BRIGHTNESS_FIELD);
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_BRIGHTNESS_FIELD));
    /* The mode is a choice a click cycles, like every other field. */
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_SCREENSAVER_FIELD));
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD));

    /* Armed, the knob stops moving the cursor - otherwise the screen would be
     * editing one row while highlighting another. */
    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_is_editing(&model));
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_move(&model, -1) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_BRIGHTNESS_FIELD);
    /* And a group cannot be collapsed out from under the value being edited. */
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_NO_CHANGE);

    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(!ui_settings_model_is_editing(&model));
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_SCREENSAVER_FIELD);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD);
    /* A row with no number never captures the knob, which is what keeps the
     * click a toggle on every other field. */
    assert(ui_settings_model_toggle_edit(&model) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(!ui_settings_model_is_editing(&model));
}

static void test_the_sound_group_holds_two_numbers_and_a_choice(void)
{
    ui_settings_model_t model;
    // Without a tuner first: no FM level among the sound rows.
    ui_settings_model_set_fm(false);
    ui_settings_model_init(&model, true);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_SOUND_GROUP);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    // Four headings, seven fields, About.
    assert(ui_settings_model_row_count(&model) == 12U);
    assert(ui_settings_model_row_at(&model, 10U).id == UI_SETTINGS_ROW_DISPLAY_GROUP);
    // With one, the level is the last of them.
    ui_settings_model_set_fm(true);
    assert(ui_settings_model_row_count(&model) == 13U);
    assert(ui_settings_model_row_at(&model, 10U).id == UI_SETTINGS_ROW_FM_GAIN_FIELD);
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_FM_GAIN_FIELD));
    // The S/PDIF switch only with the output wired, last in the group.
    ui_settings_model_set_spdif(true);
    assert(ui_settings_model_row_count(&model) == 14U);
    assert(ui_settings_model_row_at(&model, 11U).id == UI_SETTINGS_ROW_SPDIF_OUTPUT_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_SPDIF_OUTPUT_FIELD));
    ui_settings_model_set_spdif(false);
    ui_settings_model_set_fm(BOARD_HAS_FM_RADIO);
    assert(ui_settings_model_row_at(&model, 3U).id == UI_SETTINGS_ROW_TONE_BASS_FIELD);
    assert(ui_settings_model_row_at(&model, 4U).id == UI_SETTINGS_ROW_TONE_TREBLE_FIELD);
    // The balance under the tone: a speaker's setting, like them.
    assert(ui_settings_model_row_at(&model, 5U).id == UI_SETTINGS_ROW_BALANCE_FIELD);
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_BALANCE_FIELD));
    assert(ui_settings_model_row_at(&model, 6U).id == UI_SETTINGS_ROW_LOUDNESS_FIELD);
    assert(ui_settings_model_row_at(&model, 7U).id == UI_SETTINGS_ROW_LOUDNESS_TREBLE_FIELD);
    assert(ui_settings_model_row_at(&model, 8U).id == UI_SETTINGS_ROW_LEVEL_NORMALIZE_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_LEVEL_NORMALIZE_FIELD));
    // The slow start right under the levelling: both are about a station's level.
    assert(ui_settings_model_row_at(&model, 9U).id == UI_SETTINGS_ROW_SOFT_START_FIELD);
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_SOFT_START_FIELD));
    // The tone controls take the knob; loudness and its switch are clicked.
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_TONE_BASS_FIELD));
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_TONE_TREBLE_FIELD));
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_LOUDNESS_FIELD));
    assert(!ui_settings_row_is_number(UI_SETTINGS_ROW_LOUDNESS_TREBLE_FIELD));

    assert(ui_settings_tone_step(0, 1) == 1);
    assert(ui_settings_tone_step(0, -1) == -1);
    assert(ui_settings_tone_step(UI_SETTINGS_TONE_MAX, 1) == UI_SETTINGS_TONE_MAX);
    assert(ui_settings_tone_step(UI_SETTINGS_TONE_MIN, -1) == UI_SETTINGS_TONE_MIN);
    assert(ui_settings_tone_step(40, 0) == UI_SETTINGS_TONE_MAX);
    assert(ui_settings_fm_gain_step(0, 1) == 1);
    assert(ui_settings_fm_gain_step(UI_SETTINGS_FM_GAIN_MIN, -1) == UI_SETTINGS_FM_GAIN_MIN);
    assert(ui_settings_fm_gain_step(UI_SETTINGS_FM_GAIN_MAX, 1) == UI_SETTINGS_FM_GAIN_MAX);
    assert(ui_settings_row_is_number(UI_SETTINGS_ROW_FM_GAIN_FIELD));
    assert(ui_settings_balance_step(0, -1) == -1);
    assert(ui_settings_balance_step(UI_SETTINGS_BALANCE_MIN, -1) == UI_SETTINGS_BALANCE_MIN);
    assert(ui_settings_balance_step(UI_SETTINGS_BALANCE_MAX, 1) == UI_SETTINGS_BALANCE_MAX);
}

static void test_brightness_steps_and_stops_at_the_ends(void)
{
    assert(ui_settings_brightness_step(50, 1) == 50 + UI_SETTINGS_BRIGHTNESS_STEP);
    assert(ui_settings_brightness_step(50, -1) == 50 - UI_SETTINGS_BRIGHTNESS_STEP);
    assert(ui_settings_brightness_step(50, 0) == 50);

    /* The ends hold rather than wrap: a knob that jumps from dimmest to
     * brightest in one detent is a flash in the face at night. */
    assert(ui_settings_brightness_step(UI_SETTINGS_BRIGHTNESS_MAX, 1) ==
           UI_SETTINGS_BRIGHTNESS_MAX);
    assert(ui_settings_brightness_step(UI_SETTINGS_BRIGHTNESS_MIN, -1) ==
           UI_SETTINGS_BRIGHTNESS_MIN);

    /* A value from outside the range - an older settings.csv, or one edited by
     * hand - is pulled in rather than stepped from where it was. */
    assert(ui_settings_brightness_clamp(0) == UI_SETTINGS_BRIGHTNESS_MIN);
    assert(ui_settings_brightness_clamp(100) == UI_SETTINGS_BRIGHTNESS_MAX);
    assert(ui_settings_brightness_step(100, 1) == UI_SETTINGS_BRIGHTNESS_MAX);
    assert(ui_settings_brightness_step(1, -1) == UI_SETTINGS_BRIGHTNESS_MIN);

    /* Every step lands inside the range, from every start. */
    for (int value = -20; value <= 120; ++value) {
        for (int direction = -1; direction <= 1; ++direction) {
            const int next = ui_settings_brightness_step(value, direction);
            assert(next >= UI_SETTINGS_BRIGHTNESS_MIN && next <= UI_SETTINGS_BRIGHTNESS_MAX);
        }
    }
}

static void test_the_window_follows_the_cursor_and_otherwise_holds_still(void)
{
    /* The list outgrew the screen, and before the window existed the rows past
     * the fifth were drawn underneath an opaque label - present, invisible,
     * and unreachable. */
    /* Deliberately one short of what the screen now shows: the point of the
     * window is the case where the list does not fit, and the real screen has
     * grown out of it for the moment. */
    const size_t visible = 5U;
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);

    /* Collapsed, everything fits: no window movement and nothing to indicate. */
    assert(ui_settings_model_row_count(&model) <= visible);
    assert(ui_settings_model_window_top(&model, visible) == 0U);
    assert(!ui_settings_model_has_rows_above(&model));
    assert(!ui_settings_model_has_rows_below(&model, visible));

    /* Open Display, a group that overflows five rows: 4 headings + 7 fields
     * + About. */
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    const size_t count = ui_settings_model_row_count(&model);
    assert(count == 12U);
    /* The furthest the cursor goes: the last field of the open group. About
     * is the row after it and belongs to no group, so an open group cannot
     * reach it - hence "count - 2" rather than "count - 1". */
    const size_t bottom = count - 2U;
    /* And how far the window has to move to show that row: just enough, which
     * is what "follows the cursor and otherwise holds still" means. */
    const size_t scrolled = bottom - visible + 1U;
    /* The cursor is still on the heading at row 3, which is on screen, so the
     * window has not moved. */
    assert(ui_settings_model_window_top(&model, visible) == 0U);
    assert(ui_settings_model_has_rows_below(&model, visible));
    assert(!ui_settings_model_has_rows_above(&model));

    /* The cursor sits on the Display heading at row 3, so the field under it
     * is still on screen and the window holds. */
    for (size_t step = 0U; step < 1U; ++step) {
        assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
        assert(ui_settings_model_window_top(&model, visible) == 0U);
    }
    /* Every field past the window pulls it by exactly one row - enough to
     * show the cursor, and no more - down to the last field of the group. */
    for (size_t row = 5U; row <= bottom; ++row) {
        assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
        assert(model.cursor == row);
        assert(ui_settings_model_window_top(&model, visible) == row - visible + 1U);
    }
    assert(model.cursor == bottom);
    assert(ui_settings_model_window_top(&model, visible) == scrolled);
    assert(ui_settings_model_has_rows_above(&model));
    /* About is still below the window, so the list does still continue - it
     * is simply not somewhere this cursor can go. */
    assert(ui_settings_model_has_rows_below(&model, visible));

    /* Coming back up, the window holds rather than snapping back while the
     * cursor is still inside it - a list that scrolled on each step would
     * move under a cursor that never left the screen - and only once the
     * cursor climbs out of the top does it follow, one row at a time. */
    while (ui_settings_model_move(&model, -1) == UI_SETTINGS_MODEL_CHANGED) {
        const size_t expected = model.cursor < scrolled ? model.cursor : scrolled;
        assert(ui_settings_model_window_top(&model, visible) == expected);
    }
    /* The cursor is back on the Display heading, which is the top of what the
     * group can reach - so this is the whole group seen without the window
     * moving again. */
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_DISPLAY_GROUP);

    /* Collapsing the group shrinks the list under a scrolled window: it has to
     * come back rather than leave the screen showing blank rows. */
    model.window_top = 1U;
    while (ui_settings_model_move(&model, -1) == UI_SETTINGS_MODEL_CHANGED) { }
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_window_top(&model, visible) == 0U);

    /* Every reachable cursor position is inside its own window - the property
     * the whole thing exists for. */
    ui_settings_model_init(&model, true);
    for (ui_settings_group_t group = UI_SETTINGS_GROUP_LANGUAGE;
         group < UI_SETTINGS_GROUP_COUNT; ++group) {
        ui_settings_model_init(&model, true);
        while (ui_settings_model_row_at(&model, model.cursor).group != group ||
               ui_settings_model_row_at(&model, model.cursor).kind != UI_SETTINGS_ROW_GROUP) {
            if (ui_settings_model_move(&model, 1) != UI_SETTINGS_MODEL_CHANGED) break;
        }
        (void)ui_settings_model_activate(&model);
        do {
            const size_t top = ui_settings_model_window_top(&model, visible);
            assert(model.cursor >= top && model.cursor < top + visible);
        } while (ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    }
}

static void test_the_arrows_move_the_window_and_carry_the_cursor(void)
{
    ui_settings_model_t model;
    ui_settings_model_init(&model, true);
    const size_t visible = 3U;
    assert(ui_settings_model_scroll(&model, -1, visible) == UI_SETTINGS_MODEL_NO_CHANGE);
    assert(ui_settings_model_scroll(&model, 1, visible) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_window_top(&model, visible) == 1U);
    // The cursor was on the row that left, and the window would have come back for it.
    assert(model.cursor == 1U);
    while (ui_settings_model_scroll(&model, 1, visible) == UI_SETTINGS_MODEL_CHANGED) {
    }
    assert(!ui_settings_model_has_rows_below(&model, visible));
    assert(ui_settings_model_has_rows_above(&model));
    const size_t bottom = ui_settings_model_window_top(&model, visible);
    assert(model.cursor == bottom);
    assert(ui_settings_model_scroll(&model, -1, visible) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_window_top(&model, visible) == bottom - 1U);
    // Everything on the screen: no window to move.
    assert(ui_settings_model_scroll(&model, 1, ui_settings_model_row_count(&model)) ==
           UI_SETTINGS_MODEL_NO_CHANGE);
}

static void test_a_device_with_no_home_screen_drops_that_row(void)
{
    /* With only the radio and Settings to switch between, the choice between
     * the list home screen and the carousel picks between two screens the
     * device never shows. The row is not disabled but absent: a setting that
     * changes nothing is worse than no setting, because it looks like it
     * should. */
    ui_settings_model_t model;
    ui_settings_model_init(&model, false);
    assert(ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
    assert(ui_settings_model_selected(&model) == UI_SETTINGS_ROW_GENERAL_GROUP);
    assert(ui_settings_model_activate(&model) == UI_SETTINGS_MODEL_CHANGED);

    ui_settings_model_t with_home;
    ui_settings_model_init(&with_home, true);
    (void)ui_settings_model_move(&with_home, 1);
    (void)ui_settings_model_activate(&with_home);
    assert(ui_settings_model_row_count(&model) ==
           ui_settings_model_row_count(&with_home) - 1U);

    /* Scrolling is what the row above it becomes, so nothing below shifts by
     * more than the one row that went. */
    assert(ui_settings_model_row_at(&model, 2U).id == UI_SETTINGS_ROW_SCROLL_FIELD);
    assert(ui_settings_model_row_at(&model, 3U).id == UI_SETTINGS_ROW_BUFFER_FIELD);
    assert(ui_settings_model_row_at(&model, 4U).id == UI_SETTINGS_ROW_AUTOPLAY_FIELD);

    /* And the cursor cannot reach it: walking the whole group never lands on
     * a row the model does not hand out. */
    do {
        assert(ui_settings_model_selected(&model) != UI_SETTINGS_ROW_HOME_SCREEN_FIELD);
    } while (ui_settings_model_move(&model, 1) == UI_SETTINGS_MODEL_CHANGED);
}

static void test_the_volume_step_moves_one_percent_and_stops_at_the_ends(void)
{
    assert(ui_settings_volume_step_step(5, 1) == 6);
    assert(ui_settings_volume_step_step(5, -1) == 4);
    assert(ui_settings_volume_step_step(UI_SETTINGS_VOLUME_STEP_MIN, -1) ==
           UI_SETTINGS_VOLUME_STEP_MIN);
    assert(ui_settings_volume_step_step(UI_SETTINGS_VOLUME_STEP_MAX, 1) ==
           UI_SETTINGS_VOLUME_STEP_MAX);
    // A value from nowhere - a zeroed struct - is pulled back into range.
    assert(ui_settings_volume_step_step(0, 0) == UI_SETTINGS_VOLUME_STEP_MIN);
}

static void test_the_longest_list_needs_the_window(void)
{
    /* Six rows is what ui.c draws. General is deeper than that now, so the
     * screen scrolls again - which is fine, and is why the window exists, but
     * it is a fact worth failing on rather than discovering on the panel. */
    ui_settings_model_t model;
    size_t longest = 0U;
    for (ui_settings_group_t group = UI_SETTINGS_GROUP_LANGUAGE;
         group < UI_SETTINGS_GROUP_COUNT; ++group) {
        ui_settings_model_init(&model, true);
        model.expanded_group = (int)group;
        const size_t count = ui_settings_model_row_count(&model);
        if (count > longest) longest = count;
    }
    /* Four headings, the deepest group's fields, and About. */
    assert(longest == 12U + BOARD_HAS_YANDEX_MUSIC + BOARD_HAS_DLNA + BOARD_HAS_BLUETOOTH);
    /* Whatever the longest is, every row of it is reachable with the window. */
    ui_settings_model_init(&model, true);
    model.expanded_group = (int)UI_SETTINGS_GROUP_GENERAL;
    for (size_t cursor = 0U; cursor < longest; ++cursor) {
        model.cursor = cursor;
        const size_t top = ui_settings_model_window_top(&model, 6U);
        assert(cursor >= top && cursor < top + 6U);
    }
}

int main(void)
{
    test_collapsed_groups_and_cursor();
    test_the_address_band_is_a_stop_not_a_row();
    test_about_is_the_last_row_and_opens_rather_than_changes();
    test_the_band_does_not_scroll_the_list();
    test_expand_limits_cursor_to_group();
    test_each_group_has_expected_fields();
    test_the_display_group_holds_a_number_the_knob_edits();
    test_the_sound_group_holds_two_numbers_and_a_choice();
    test_brightness_steps_and_stops_at_the_ends();
    test_the_window_follows_the_cursor_and_otherwise_holds_still();
    test_the_arrows_move_the_window_and_carry_the_cursor();
    test_a_device_with_no_home_screen_drops_that_row();
    test_the_volume_step_moves_one_percent_and_stops_at_the_ends();
    test_the_longest_list_needs_the_window();
    puts("ui_settings_model tests passed");
    return 0;
}
