#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Where the listener is dragging the playing file to.
 *
 * Scrubbing is a mode: a triple click opens it, the encoder moves a target
 * that is shown instead of the real position, and a press commits the target
 * and hands the knob back to the volume. The track keeps playing throughout -
 * only the readout follows the knob. That target is all this holds; the jump
 * itself is a command to player_control.
 *
 * The length is copied in when the mode opens rather than re-read per turn.
 * It is an estimate from the bitrate for everything but WAV, so it can move
 * under a variable-bitrate file, and a scale that changed while the user was
 * pointing at it would move the target they had already chosen.
 */

/* One click of the encoder, at the ends of the range this scales over. */
#define UI_SEEK_STEP_MIN_S 5U
#define UI_SEEK_STEP_MAX_S 60U

/* The remote's two seek keys open the same mode, and with no press of the
 * knob to end it the jump is made this long after the last key: a held key
 * moves the target a step a frame, and one jump at the end costs a DLNA
 * stream one reconnect instead of one a step. */
#define UI_SEEK_REMOTE_COMMIT_MS 1500U

typedef struct {
    bool active;
    uint32_t total_seconds;
    uint32_t target_seconds;
    // Moved by the remote, and when last: the mode then ends on its own.
    bool timed;
    uint32_t moved_ms;
} ui_seek_t;

void ui_seek_reset(ui_seek_t *seek);

/* Opens the mode at the position playing now. False - and nothing opened -
 * when the track has no length yet: without one there is no scale to move
 * along, and the bar the user would be aiming with is not on screen either. */
bool ui_seek_begin(ui_seek_t *seek, uint32_t elapsed_seconds, uint32_t total_seconds);

/* One encoder click, positive for forwards. True when the target actually
 * moved, so a turn against either end does not redraw the screen. */
bool ui_seek_move(ui_seek_t *seek, int direction);

/* One press of a remote seek key: the same step, and the jump timed from it.
 * A later turn of the knob takes the mode over and ends the timing - the
 * knob's scrub waits for its press. */
bool ui_seek_nudge(ui_seek_t *seek, int direction, uint32_t now_ms);
// Whether the remote's scrub has waited long enough to jump.
bool ui_seek_due(const ui_seek_t *seek, uint32_t now_ms);

/* A finger dragged `moved_px` along the bar, `span_px` wide, since it came
 * down with the target at `from_seconds`: the target goes as far along the
 * track as the finger went along the bar, so the bar follows the finger.
 * Steps of a click each left the finger at the right edge with the bar
 * halfway (Ден, 2026-11-24). True when the target moved. */
bool ui_seek_drag(ui_seek_t *seek, uint32_t from_seconds, int moved_px, int span_px);

bool ui_seek_is_active(const ui_seek_t *seek);
uint32_t ui_seek_target(const ui_seek_t *seek);
uint8_t ui_seek_percent(const ui_seek_t *seek);

/* How far one click moves, for a track of this length. */
uint32_t ui_seek_step_seconds(uint32_t total_seconds);
