#include <assert.h>
#include <string.h>
#include <stdbool.h>
#include <stdio.h>

#include "board_features.h"
#include "ui_menu.h"

/* Visibility is a mask now, so a bare `true` here would mean "only internet
   radio" rather than "everything". These two say what the tests mean. */
#define ALL UI_MENU_VISIBLE_ALL
#define WITHOUT(item) (UI_MENU_VISIBLE_ALL & ~UI_MENU_VISIBLE(item))

static void test_encoder_navigation_wraps(void)
{
    ui_menu_state_t state;

    ui_menu_init(&state);
    assert(ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_RIGHT));
    /* The second row on screen, not item 1: which item that is depends on what
     * this board carries. */
    assert(ui_menu_selected_index(&state) == (uint8_t)ui_menu_visible_item_at(1U, ALL));
    assert(ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_LEFT));
    assert(ui_menu_selected_index(&state) == 0);
    assert(ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_LEFT));
    /* Settings, not UI_MENU_ITEM_COUNT - 1: it is the last row on screen even
     * in a build where the item above it does not exist. */
    assert(ui_menu_selected_index(&state) == UI_MENU_ITEM_SETTINGS);
}

static void test_activate_maps_current_source(void)
{
    ui_menu_state_t state;

    ui_menu_init(&state);
    assert(ui_menu_activate(&state) == AUDIO_SOURCE_INTERNET_RADIO);
    /* Rows on screen rather than items in the enum: a built-out item is not
     * one of the steps. */
    for (int index = 0; index < (int)ui_menu_visible_count(ALL) - 1; ++index) {
        assert(ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_RIGHT));
    }
    assert(ui_menu_activate(&state) == AUDIO_SOURCE_NONE);
}

static void test_each_item_names_the_source_it_opens(void)
{
    assert(ui_menu_item_source(UI_MENU_ITEM_INTERNET_RADIO) == AUDIO_SOURCE_INTERNET_RADIO);
    assert(ui_menu_item_source(UI_MENU_ITEM_USB_FILES) == AUDIO_SOURCE_USB);
    assert(ui_menu_item_source(UI_MENU_ITEM_SD_CARD) == AUDIO_SOURCE_SD);
    assert(ui_menu_item_source(UI_MENU_ITEM_FM_RADIO) == AUDIO_SOURCE_FM);
    assert(ui_menu_item_source(UI_MENU_ITEM_YANDEX_MUSIC) == AUDIO_SOURCE_YANDEX);
    assert(ui_menu_item_source(UI_MENU_ITEM_SETTINGS) == AUDIO_SOURCE_NONE);
    assert(ui_menu_item_source(UI_MENU_ITEM_COUNT) == AUDIO_SOURCE_NONE);
}

static void test_select_source_moves_menu_cursor(void)
{
    ui_menu_state_t state;

    ui_menu_init(&state);
    assert(ui_menu_select_source(&state, AUDIO_SOURCE_USB));
    assert(ui_menu_activate(&state) == AUDIO_SOURCE_USB);
    /* No row for a part that is not on the board, so the cursor has nowhere to
     * go - which is also what stops the web from starting it. */
    ui_menu_set_source_visible(&state, UI_MENU_ITEM_USB_FILES, false);
    assert(!ui_menu_select_source(&state, AUDIO_SOURCE_USB));
    assert(!ui_menu_select_source(&state, AUDIO_SOURCE_NONE));

#if BOARD_HAS_YANDEX_MUSIC
    /* Yandex Music is a real source now, so leaving the player has a row to
     * come back to - it used to map to AUDIO_SOURCE_NONE, which no row
     * matches. */
    assert(ui_menu_select_source(&state, AUDIO_SOURCE_YANDEX));
    assert(ui_menu_selected_index(&state) == UI_MENU_ITEM_YANDEX_MUSIC);
    assert(ui_menu_activate(&state) == AUDIO_SOURCE_YANDEX);
#endif
}

static void test_settings_is_the_last_row_and_is_not_a_source(void)
{
    /* Settings shares AUDIO_SOURCE_NONE with the unimplemented sources, so the
     * only thing separating them is this predicate - without it, selecting
     * Settings would silently do nothing like selecting Bluetooth does. */
    ui_menu_state_t state;
    ui_menu_init(&state);
    assert(!ui_menu_selection_is_settings(&state));

    for (int index = 0; index < (int)ui_menu_visible_count(ALL) - 1; ++index) {
        (void)ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_RIGHT);
    }
    assert(ui_menu_selected_index(&state) == UI_MENU_ITEM_SETTINGS);
    assert(ui_menu_selection_is_settings(&state));
    assert(ui_menu_activate(&state) == AUDIO_SOURCE_NONE);
    /* Both languages, because the home screen is where the translation used to
       stop: every row but Settings was English on a Russian device. */
    assert(ui_menu_item_label(UI_MENU_ITEM_SETTINGS, DEVICE_LANGUAGE_RU)[0] != '\0');
    assert(strcmp(ui_menu_item_label(UI_MENU_ITEM_SETTINGS, DEVICE_LANGUAGE_RU),
                  ui_menu_item_label(UI_MENU_ITEM_SETTINGS, DEVICE_LANGUAGE_EN)) != 0);
    assert(strcmp(ui_menu_item_label(UI_MENU_ITEM_INTERNET_RADIO, DEVICE_LANGUAGE_RU),
                  ui_menu_item_label(UI_MENU_ITEM_INTERNET_RADIO, DEVICE_LANGUAGE_EN)) != 0);

    /* One step back leaves a source row, so the sources stay contiguous. */
    (void)ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_LEFT);
    assert(!ui_menu_selection_is_settings(&state));

    assert(!ui_menu_selection_is_settings(NULL));
}

static void test_only_the_parts_this_build_has_get_a_row(void)
{
    /* The device must not offer what it cannot do. A source whose part is not
     * in the wiring, or whose feature is FEATURE_OFF, has no row - not a
     * greyed one, none - because the press would land on nothing. The parts
     * are in every build and come and go by their bit, which the UI sets
     * from the wiring. */
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_INTERNET_RADIO, ALL));
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_SETTINGS, ALL));
    const ui_menu_item_t parts[] = {UI_MENU_ITEM_USB_FILES, UI_MENU_ITEM_SD_CARD,
                                    UI_MENU_ITEM_BLUETOOTH, UI_MENU_ITEM_FM_RADIO};
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        assert(ui_menu_item_is_visible(parts[i], ALL));
        assert(!ui_menu_item_is_visible(parts[i], ALL & ~UI_MENU_VISIBLE(parts[i])));
    }
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_DLNA, ALL) == (bool)BOARD_HAS_DLNA);
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC, ALL) ==
           (bool)BOARD_HAS_YANDEX_MUSIC);
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_COUNT, ALL));

    /* Two always, the four parts (every build has them, and ALL says the
     * wiring does), plus the features this build has. Counting the parts by
     * the header's BOARD_HAS_* passed only on a board whose header named all
     * of them. */
    const uint8_t expected = (uint8_t)(2 + 4 + BOARD_HAS_DLNA + BOARD_HAS_YANDEX_MUSIC);
    assert(ui_menu_visible_count(ALL) == expected);

    /* Walking the rows only ever lands on items this build has, which is what
     * makes the row count above more than arithmetic. */
    for (uint8_t row = 0U; row < expected; ++row) {
        assert(ui_menu_item_is_visible(ui_menu_visible_item_at(row, ALL), ALL));
        assert(ui_menu_visible_position(ui_menu_visible_item_at(row, ALL), ALL) == row);
    }
}

static void test_a_two_row_home_screen_is_not_worth_showing(void)
{
    /* Internet radio and Settings are always there, so two rows means the
     * screen offers no choice at all - it costs a press to reach either of the
     * only two places there are. Such a build has no home screen and the long
     * press swaps between them directly.
     *
     * Both answers are checked from whichever build this happens to be: the
     * host cannot compile both boards at once, and a rule tested on one side
     * only is half a rule. */
    assert(!ui_menu_home_screen_needed(2U));
    assert(ui_menu_home_screen_needed(3U));
    assert(ui_menu_home_screen_needed(UI_MENU_ITEM_COUNT));
    /* Fewer than two cannot happen, and must not read as "show it" if it
     * somehow did. */
    assert(!ui_menu_home_screen_needed(0U));
    assert(!ui_menu_home_screen_needed(1U));
}

static void test_hiding_yandex_takes_its_row_out_of_the_run(void)
{
#if BOARD_HAS_YANDEX_MUSIC
    ui_menu_state_t state;
    ui_menu_init(&state);
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC,
                                   ui_menu_visible_mask(&state)));
    const uint8_t shown = ui_menu_visible_count(ALL);
    /* The row Yandex Music occupies in this build, rather than its place in
     * the enum: the items before it are only there if the board carries
     * them. */
    const uint8_t row = ui_menu_visible_position(UI_MENU_ITEM_YANDEX_MUSIC, ALL);
    const ui_menu_item_t above = ui_menu_item_step(UI_MENU_ITEM_YANDEX_MUSIC, -1, ALL);
    const ui_menu_item_t below = ui_menu_item_step(UI_MENU_ITEM_YANDEX_MUSIC, 1, ALL);

    ui_menu_set_source_visible(&state, UI_MENU_ITEM_YANDEX_MUSIC, false);
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC,
                                    ui_menu_visible_mask(&state)));
    assert(ui_menu_visible_count(WITHOUT(UI_MENU_ITEM_YANDEX_MUSIC)) == shown - 1U);
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC, WITHOUT(UI_MENU_ITEM_YANDEX_MUSIC)));

    /* The next item moves up into the row, and nothing above it moves. The rows
     * are what the screen draws, so this is the whole of "the item
     * disappeared". */
    assert(ui_menu_visible_item_at(row, WITHOUT(UI_MENU_ITEM_YANDEX_MUSIC)) == below);
    assert(ui_menu_visible_position(below, WITHOUT(UI_MENU_ITEM_YANDEX_MUSIC)) == row);
    assert(ui_menu_visible_position(above, WITHOUT(UI_MENU_ITEM_YANDEX_MUSIC)) == row - 1U);

    /* The encoder steps over the gap rather than into it, in both directions. */
    (void)ui_menu_select_source(&state, AUDIO_SOURCE_INTERNET_RADIO);
    for (int index = 0; index < UI_MENU_ITEM_COUNT; ++index) {
        assert(ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_RIGHT));
        assert(ui_menu_selected_index(&state) != UI_MENU_ITEM_YANDEX_MUSIC);
    }
    for (int index = 0; index < UI_MENU_ITEM_COUNT; ++index) {
        assert(ui_menu_handle_input(&state, BOARD_INPUT_ACTION_ENCODER_LEFT));
        assert(ui_menu_selected_index(&state) != UI_MENU_ITEM_YANDEX_MUSIC);
    }
    /* And a source with no row cannot draw the cursor onto one. */
    assert(!ui_menu_select_source(&state, AUDIO_SOURCE_YANDEX));

    /* The cursor cannot be left standing on a row that has just gone. */
    ui_menu_init(&state);
    assert(ui_menu_select_source(&state, AUDIO_SOURCE_YANDEX));
    ui_menu_set_source_visible(&state, UI_MENU_ITEM_YANDEX_MUSIC, false);
    assert(ui_menu_selected_index(&state) == UI_MENU_ITEM_INTERNET_RADIO);
#else
    /* Built out: the switch cannot bring it back. */
    ui_menu_state_t state;
    ui_menu_init(&state);
    ui_menu_set_source_visible(&state, UI_MENU_ITEM_YANDEX_MUSIC, true);
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC,
                                    ui_menu_visible_mask(&state)));
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC, ALL));
#endif
}

/* The second switch, and the reason visibility became a mask: the two must be
   independent. Turning the media server off has to leave Yandex Music exactly
   where it was, and the row below it has to move up by one - not two. */
static void test_the_two_switches_do_not_disturb_each_other(void)
{
#if BOARD_HAS_DLNA && BOARD_HAS_YANDEX_MUSIC
    ui_menu_state_t state;
    ui_menu_init(&state);
    const uint8_t shown = ui_menu_visible_count(ALL);

    ui_menu_set_source_visible(&state, UI_MENU_ITEM_DLNA, false);
    const ui_menu_visible_mask_t without_dlna = ui_menu_visible_mask(&state);
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_DLNA, without_dlna));
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC, without_dlna));
    assert(ui_menu_visible_count(without_dlna) == shown - 1U);

    ui_menu_set_source_visible(&state, UI_MENU_ITEM_YANDEX_MUSIC, false);
    const ui_menu_visible_mask_t neither = ui_menu_visible_mask(&state);
    assert(ui_menu_visible_count(neither) == shown - 2U);

    /* And back, one at a time. */
    ui_menu_set_source_visible(&state, UI_MENU_ITEM_DLNA, true);
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_DLNA, ui_menu_visible_mask(&state)));
    assert(!ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC,
                                    ui_menu_visible_mask(&state)));

    /* The cursor cannot be left on the row that has just gone. */
    ui_menu_init(&state);
    assert(ui_menu_select_source(&state, AUDIO_SOURCE_DLNA));
    ui_menu_set_source_visible(&state, UI_MENU_ITEM_DLNA, false);
    assert(ui_menu_selected_index(&state) == UI_MENU_ITEM_INTERNET_RADIO);
    /* And a source with no row cannot draw it back. */
    assert(!ui_menu_select_source(&state, AUDIO_SOURCE_DLNA));
#endif
}

/* Visible and startable are different questions. A source that needs the
   network keeps its row when there is none - moving every row below it would
   be a worse answer than a dim one - but it cannot be started. */
static void test_network_sources_need_a_network(void)
{
    assert(!ui_menu_item_is_enabled(UI_MENU_ITEM_INTERNET_RADIO, ALL, false));
    assert(ui_menu_item_is_visible(UI_MENU_ITEM_INTERNET_RADIO, ALL));
    assert(ui_menu_item_is_enabled(UI_MENU_ITEM_INTERNET_RADIO, ALL, true));

    /* Settings is how the network gets set up again, so it is never the row
       that goes dim. */
    assert(ui_menu_item_is_enabled(UI_MENU_ITEM_SETTINGS, ALL, false));

    if (ui_menu_item_is_visible(UI_MENU_ITEM_YANDEX_MUSIC, ALL)) {
        assert(!ui_menu_item_is_enabled(UI_MENU_ITEM_YANDEX_MUSIC, ALL, false));
        assert(ui_menu_item_is_enabled(UI_MENU_ITEM_YANDEX_MUSIC, ALL, true));
        /* Switched off in Settings beats every other answer: there is no row. */
        assert(!ui_menu_item_is_enabled(UI_MENU_ITEM_YANDEX_MUSIC, WITHOUT(UI_MENU_ITEM_YANDEX_MUSIC), true));
    }
    /* The media server sits on the LAN rather than on the internet, and it
       still needs the join: with none there is nothing to search for and
       nothing to stream. */
    if (ui_menu_item_is_visible(UI_MENU_ITEM_DLNA, ALL)) {
        assert(!ui_menu_item_is_enabled(UI_MENU_ITEM_DLNA, ALL, false));
        assert(ui_menu_item_is_enabled(UI_MENU_ITEM_DLNA, ALL, true));
    }
    if (ui_menu_item_is_visible(UI_MENU_ITEM_USB_FILES, ALL)) {
        assert(ui_menu_item_is_enabled(UI_MENU_ITEM_USB_FILES, ALL, false));
    }
    if (ui_menu_item_is_visible(UI_MENU_ITEM_SD_CARD, ALL)) {
        assert(ui_menu_item_is_enabled(UI_MENU_ITEM_SD_CARD, ALL, false));
    }
}

/* Seven rows on a panel that holds six: the window moves only when the
   cursor would leave it, and a list that fits never scrolls. */
static void test_menu_window_follows_the_cursor(void)
{
    assert(ui_menu_window_top(0U, 6U, 6U, 8U) == 0U);
    assert(ui_menu_window_top(3U, 2U, 8U, 8U) == 0U);
    assert(ui_menu_window_top(0U, 5U, 7U, 6U) == 0U);
    assert(ui_menu_window_top(0U, 6U, 7U, 6U) == 1U);
    assert(ui_menu_window_top(1U, 3U, 7U, 6U) == 1U);
    assert(ui_menu_window_top(1U, 0U, 7U, 6U) == 0U);
    /* A row switched off under a scrolled window pulls it back in range. */
    assert(ui_menu_window_top(2U, 5U, 7U, 6U) == 1U);
    assert(ui_menu_window_top(0U, 7U, 8U, 5U) == 3U);
    assert(ui_menu_window_top(0U, 0U, 8U, 0U) == 0U);
}

static void test_select_item_takes_only_a_row_on_screen(void)
{
    ui_menu_state_t state;
    ui_menu_init(&state);
    assert(ui_menu_select_item(&state, UI_MENU_ITEM_SETTINGS));
    assert(ui_menu_selection_is_settings(&state));
    state.visible &= ~UI_MENU_VISIBLE(UI_MENU_ITEM_INTERNET_RADIO + 1);
    const uint8_t before = ui_menu_selected_index(&state);
    assert(!ui_menu_select_item(&state, (ui_menu_item_t)(UI_MENU_ITEM_INTERNET_RADIO + 1)));
    assert(ui_menu_selected_index(&state) == before);
    assert(!ui_menu_select_item(&state, UI_MENU_ITEM_COUNT));
    assert(!ui_menu_select_item(NULL, UI_MENU_ITEM_SETTINGS));
}

/* The network's sources, the drives, what is wired to the board, Settings -
 * the screens' order, whatever the enum's is. */
static void test_the_screens_order_groups_the_sources(void)
{
    const ui_menu_item_t expected[UI_MENU_ITEM_COUNT] = {
        UI_MENU_ITEM_INTERNET_RADIO, UI_MENU_ITEM_YANDEX_MUSIC, UI_MENU_ITEM_DLNA,
        UI_MENU_ITEM_USB_FILES,      UI_MENU_ITEM_SD_CARD,      UI_MENU_ITEM_BLUETOOTH,
        UI_MENU_ITEM_FM_RADIO,       UI_MENU_ITEM_SETTINGS,
    };
    for (uint8_t rank = 0U; rank < UI_MENU_ITEM_COUNT; ++rank) {
        assert(ui_menu_item_in_order(rank) == expected[rank]);
    }
    // What a build shows keeps that order, and stepping walks it.
    ui_menu_item_t item = ui_menu_visible_item_at(0U, ALL);
    for (uint8_t row = 0U; row < ui_menu_visible_count(ALL); ++row) {
        assert(ui_menu_visible_item_at(row, ALL) == item);
        assert(ui_menu_visible_position(item, ALL) == row);
        item = ui_menu_item_step(item, 1, ALL);
    }
    assert(item == ui_menu_visible_item_at(0U, ALL));
}

int main(void)
{
    test_the_screens_order_groups_the_sources();
    test_encoder_navigation_wraps();
    test_each_item_names_the_source_it_opens();
    test_activate_maps_current_source();
    test_select_source_moves_menu_cursor();
    test_settings_is_the_last_row_and_is_not_a_source();
    test_only_the_parts_this_build_has_get_a_row();
    test_a_two_row_home_screen_is_not_worth_showing();
    test_hiding_yandex_takes_its_row_out_of_the_run();
    test_the_two_switches_do_not_disturb_each_other();
    test_network_sources_need_a_network();
    test_menu_window_follows_the_cursor();
    test_select_item_takes_only_a_row_on_screen();
    puts("ui_menu tests passed");
    return 0;
}
