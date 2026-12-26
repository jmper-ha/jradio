#include "ui_knobs.h"

#include <stdbool.h>

static board_input_action_t ui_knobs_first(board_input_action_t action, ui_knobs_screen_t screen)
{
    const bool turn =
        action == BOARD_INPUT_ACTION_ENCODER_LEFT || action == BOARD_INPUT_ACTION_ENCODER_RIGHT;
    switch (screen) {
    case UI_KNOBS_SCREEN_PLAYER:
        // The turn is the volume here already; the press no longer waits for a second.
        return action == BOARD_INPUT_ACTION_ENCODER_BUTTON ? BOARD_INPUT_ACTION_PLAY_PAUSE : action;
    case UI_KNOBS_SCREEN_SEEK:
    case UI_KNOBS_SCREEN_TUNE:
        // The second encoder is working the mode; this one is still the sound.
        if (turn) {
            return action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? BOARD_INPUT_ACTION_VOLUME_UP
                                                              : BOARD_INPUT_ACTION_VOLUME_DOWN;
        }
        return action == BOARD_INPUT_ACTION_ENCODER_BUTTON ? BOARD_INPUT_ACTION_PLAY_PAUSE : action;
    case UI_KNOBS_SCREEN_LIST:
    case UI_KNOBS_SCREEN_QUICK:
        if (turn) {
            return action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? BOARD_INPUT_ACTION_VOLUME_UP
                                                              : BOARD_INPUT_ACTION_VOLUME_DOWN;
        }
        /* The press would choose the row the second encoder is on - a choice
         * made with the hand that was turning the volume. */
        return action == BOARD_INPUT_ACTION_ENCODER_BUTTON ? BOARD_INPUT_ACTION_NONE : action;
    default:
        return action;
    }
}

static board_input_action_t ui_knobs_second(board_input_action_t action, ui_knobs_screen_t screen)
{
    // What the one encoder would have sent.
    board_input_action_t as_first = BOARD_INPUT_ACTION_NONE;
    switch (action) {
    case BOARD_INPUT_ACTION_ENCODER2_LEFT: as_first = BOARD_INPUT_ACTION_ENCODER_LEFT; break;
    case BOARD_INPUT_ACTION_ENCODER2_RIGHT: as_first = BOARD_INPUT_ACTION_ENCODER_RIGHT; break;
    case BOARD_INPUT_ACTION_ENCODER2_BUTTON: as_first = BOARD_INPUT_ACTION_ENCODER_BUTTON; break;
    case BOARD_INPUT_ACTION_ENCODER2_LONG: as_first = BOARD_INPUT_ACTION_ENCODER_LONG; break;
    default: return action;
    }
    switch (screen) {
    case UI_KNOBS_SCREEN_PLAYER:
        /* Its turn does nothing on the player, its press and hold are read
         * there as its own: the press opens the list or, doubled, a mode. */
        return action;
    case UI_KNOBS_SCREEN_SEEK:
        /* The hold abandons the scrub and stays on the player; the one
         * encoder's hold would also have gone home. */
        return action == BOARD_INPUT_ACTION_ENCODER2_LONG ? action : as_first;
    case UI_KNOBS_SCREEN_LIST:
        // The hold closes the list back to the player, where the one encoder's went home.
        return action == BOARD_INPUT_ACTION_ENCODER2_LONG ? action : as_first;
    default:
        /* Tuning by hand keeps its hold - the frequency kept and added to the
         * presets - and everywhere else the second is the one encoder. */
        return as_first;
    }
}

board_input_action_t ui_knobs_translate(board_input_action_t action, ui_knobs_screen_t screen)
{
    switch (action) {
    case BOARD_INPUT_ACTION_ENCODER_LEFT:
    case BOARD_INPUT_ACTION_ENCODER_RIGHT:
    case BOARD_INPUT_ACTION_ENCODER_BUTTON:
    case BOARD_INPUT_ACTION_ENCODER_LONG:
        return ui_knobs_first(action, screen);
    default:
        return ui_knobs_second(action, screen);
    }
}

size_t ui_knobs_dial_turn(ui_knobs_dial_t *dial, int direction, size_t current, size_t count,
                          uint32_t now_ms)
{
    if (dial == NULL || count == 0U) {
        if (dial != NULL) dial->pending = false;
        return current;
    }
    // A station the list no longer has - an edit from the web - starts from the top.
    size_t from = dial->pending ? dial->target : current;
    if (from >= count) from = 0U;
    dial->target = direction > 0 ? (from + 1U) % count : (from + count - 1U) % count;
    dial->pending = true;
    dial->last_ms = now_ms;
    return dial->target;
}

bool ui_knobs_dial_due(ui_knobs_dial_t *dial, uint32_t now_ms, size_t *target)
{
    if (dial == NULL || !dial->pending ||
        (uint32_t)(now_ms - dial->last_ms) < UI_KNOBS_DIAL_SETTLE_MS) {
        return false;
    }
    dial->pending = false;
    if (target != NULL) *target = dial->target;
    return true;
}

void ui_knobs_dial_cancel(ui_knobs_dial_t *dial)
{
    if (dial != NULL) dial->pending = false;
}
