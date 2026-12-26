#include <assert.h>
#include <stdio.h>

#include "ui_knobs.h"

#define L1 BOARD_INPUT_ACTION_ENCODER_LEFT
#define R1 BOARD_INPUT_ACTION_ENCODER_RIGHT
#define P1 BOARD_INPUT_ACTION_ENCODER_BUTTON
#define H1 BOARD_INPUT_ACTION_ENCODER_LONG
#define L2 BOARD_INPUT_ACTION_ENCODER2_LEFT
#define R2 BOARD_INPUT_ACTION_ENCODER2_RIGHT
#define P2 BOARD_INPUT_ACTION_ENCODER2_BUTTON
#define H2 BOARD_INPUT_ACTION_ENCODER2_LONG

static void expect(board_input_action_t action, ui_knobs_screen_t screen, board_input_action_t want)
{
    assert(ui_knobs_translate(action, screen) == want);
}

static void test_on_the_player(void)
{
    const ui_knobs_screen_t s = UI_KNOBS_SCREEN_PLAYER;
    // The first: the volume, the pause at once, home.
    expect(R1, s, R1);
    expect(L1, s, L1);
    expect(P1, s, BOARD_INPUT_ACTION_PLAY_PAUSE);
    expect(H1, s, H1);
    // The second's own, read by the player: the list, the modes.
    expect(P2, s, P2);
    expect(R2, s, R2);
    expect(H2, s, H2);
}

static void test_scrubbing_and_tuning(void)
{
    // The second works the mode, the first stays the volume.
    expect(R2, UI_KNOBS_SCREEN_SEEK, R1);
    expect(P2, UI_KNOBS_SCREEN_SEEK, P1);
    expect(H2, UI_KNOBS_SCREEN_SEEK, H2);
    expect(R1, UI_KNOBS_SCREEN_SEEK, BOARD_INPUT_ACTION_VOLUME_UP);
    expect(L1, UI_KNOBS_SCREEN_TUNE, BOARD_INPUT_ACTION_VOLUME_DOWN);
    expect(P1, UI_KNOBS_SCREEN_TUNE, BOARD_INPUT_ACTION_PLAY_PAUSE);
    expect(L2, UI_KNOBS_SCREEN_TUNE, L1);
    expect(P2, UI_KNOBS_SCREEN_TUNE, P1);
    // Held while tuning: the frequency kept and added to the presets.
    expect(H2, UI_KNOBS_SCREEN_TUNE, H1);
}

static void test_in_a_list(void)
{
    const ui_knobs_screen_t s = UI_KNOBS_SCREEN_LIST;
    expect(R2, s, R1);
    expect(P2, s, P1);
    expect(H2, s, H2);
    expect(R1, s, BOARD_INPUT_ACTION_VOLUME_UP);
    expect(P1, s, BOARD_INPUT_ACTION_NONE);
    expect(H1, s, H1);
}

static void test_the_quick_panel_and_elsewhere(void)
{
    expect(R2, UI_KNOBS_SCREEN_QUICK, R1);
    expect(P2, UI_KNOBS_SCREEN_QUICK, P1);
    expect(H2, UI_KNOBS_SCREEN_QUICK, H1);
    expect(L1, UI_KNOBS_SCREEN_QUICK, BOARD_INPUT_ACTION_VOLUME_DOWN);
    expect(P1, UI_KNOBS_SCREEN_QUICK, BOARD_INPUT_ACTION_NONE);
    // The home screen and the settings: both are the one encoder.
    const ui_knobs_screen_t s = UI_KNOBS_SCREEN_OTHER;
    expect(R1, s, R1);
    expect(P1, s, P1);
    expect(L2, s, L1);
    expect(P2, s, P1);
    expect(H2, s, H1);
    // Nothing else is touched.
    expect(BOARD_INPUT_ACTION_BTN_NEXT, s, BOARD_INPUT_ACTION_BTN_NEXT);
    expect(BOARD_INPUT_ACTION_QUICK_MENU, UI_KNOBS_SCREEN_PLAYER, BOARD_INPUT_ACTION_QUICK_MENU);
}

static void test_the_radio_dial_waits_for_the_knob_to_rest(void)
{
    ui_knobs_dial_t dial = {0};
    size_t target = 99U;
    // Three detents right from the station playing, the last stop shown at each.
    assert(ui_knobs_dial_turn(&dial, 1, 4U, 10U, 1000U) == 5U);
    assert(ui_knobs_dial_turn(&dial, 1, 4U, 10U, 1100U) == 6U);
    assert(ui_knobs_dial_turn(&dial, 1, 4U, 10U, 1200U) == 7U);
    assert(!ui_knobs_dial_due(&dial, 1200U + UI_KNOBS_DIAL_SETTLE_MS - 1U, &target));
    assert(ui_knobs_dial_due(&dial, 1200U + UI_KNOBS_DIAL_SETTLE_MS, &target));
    assert(target == 7U);
    // Once.
    assert(!ui_knobs_dial_due(&dial, 5000U, &target));
    // Round the ends, both ways.
    assert(ui_knobs_dial_turn(&dial, -1, 0U, 10U, 6000U) == 9U);
    ui_knobs_dial_cancel(&dial);
    assert(ui_knobs_dial_turn(&dial, 1, 9U, 10U, 7000U) == 0U);
    // A list that shrank under the turn.
    ui_knobs_dial_cancel(&dial);
    assert(ui_knobs_dial_turn(&dial, 1, 12U, 10U, 8000U) == 1U);
    ui_knobs_dial_cancel(&dial);
    assert(ui_knobs_dial_turn(&dial, 1, 0U, 0U, 9000U) == 0U);
    assert(!ui_knobs_dial_due(&dial, 20000U, &target));
}

int main(void)
{
    test_on_the_player();
    test_scrubbing_and_tuning();
    test_in_a_list();
    test_the_quick_panel_and_elsewhere();
    test_the_radio_dial_waits_for_the_knob_to_rest();
    puts("ui_knobs tests passed");
    return 0;
}
