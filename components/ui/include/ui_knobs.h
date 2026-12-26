#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board_input.h"

/* Two encoders, and what each means on the screen in front of them.
 *
 * Asked for on the forum and laid out by Ден (2026-12-26): with a second
 * encoder wired, the first keeps the sound - its turn is the volume on every
 * screen that plays, its press is play and pause at once (no double press
 * left to wait for), its hold goes home - and the second takes the choosing:
 * its press opens the list, a double press scrubs a file or tunes FM by hand,
 * its hold closes the list or abandons the scrub, and in the list its turn
 * and press move and choose. Where neither plays a part of its own - the home
 * screen, the settings, a question on screen - both are the one encoder they
 * always were.
 *
 * Pure, and tested on the host: ui.c works out the screen and carries the
 * answer out. The answer is an action the rest of the input handling already
 * knows, or one of the second encoder's own, left for the player and the
 * lists to read where no existing action says it. A board with one encoder
 * never calls this. */

typedef enum {
    // The player of a source, nothing over it.
    UI_KNOBS_SCREEN_PLAYER = 0,
    // The player, scrubbing a file.
    UI_KNOBS_SCREEN_SEEK,
    // The FM player, tuning by hand.
    UI_KNOBS_SCREEN_TUNE,
    // A list of stations, files, presets or waves, opened over what plays.
    UI_KNOBS_SCREEN_LIST,
    // The quick panel.
    UI_KNOBS_SCREEN_QUICK,
    // Anything else: the home screen, the settings, the Yandex pairing.
    UI_KNOBS_SCREEN_OTHER,
} ui_knobs_screen_t;

board_input_action_t ui_knobs_translate(board_input_action_t action, ui_knobs_screen_t screen);

/* The second encoder's turn on the radio's player: a station a detent, as
 * the Prev and Next keys step them - but not tuned in at each, or a quick
 * turn past five stations opened five streams one after another. The
 * station turned to is shown, and started once the knob has rested this
 * long (agreed with Ден, 2026-12-26). */
#define UI_KNOBS_DIAL_SETTLE_MS 700U

typedef struct {
    bool pending;
    size_t target;
    uint32_t last_ms;
} ui_knobs_dial_t;

/* A detent `direction` (+1 or -1) from the station turned to so far, or from
 * `current` when the turn starts, round the `count` stations. Answers the
 * station now shown; `count` 0 leaves nothing pending. */
size_t ui_knobs_dial_turn(ui_knobs_dial_t *dial, int direction, size_t current, size_t count,
                          uint32_t now_ms);
// True once, when the knob has rested: `target` is the station to start.
bool ui_knobs_dial_due(ui_knobs_dial_t *dial, uint32_t now_ms, size_t *target);
void ui_knobs_dial_cancel(ui_knobs_dial_t *dial);
