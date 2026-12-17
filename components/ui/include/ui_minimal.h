#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

#include "audio_source.h"
#include "device_language.h"
#include "ui_minimal_parts.h"
#include "ui_minimal_view.h"
#include "ui_now_playing.h"
#include "ui_text_scroll.h"

/* The minimal style's player: one frame for every source, drawn from what
 * ui.c hands it and from nothing else.
 *
 * Built only when the style is chosen (the switch takes a restart), as one
 * opaque panel over the classic player's screen rather than as a screen of its
 * own. Everything in ui.c that asks whether the player is on show compares
 * against that screen - the strip refresh, the marquees, the touch - and the
 * panel leaves every one of those answers as it was. LVGL starts drawing from
 * the topmost object that covers an area, so the classic objects under it are
 * kept up to date but never drawn.
 *
 * What to show is gathered by ui.c, which owns the state it comes from - the
 * station just picked while the switch is pending, the clock, the weather -
 * and passed in whole; the decisions in it are ui_minimal_view.c's. */

typedef enum {
    UI_MIN_SOUND_LOCAL = 0,
    UI_MIN_SOUND_BLUETOOTH,
    UI_MIN_SOUND_SPDIF,
} ui_min_sound_out_t;

typedef struct {
    audio_source_t source;
    device_language_t language;
    // The media server's name, for the DLNA label; NULL or empty for "DLNA".
    const char *dlna_server;

    ui_minimal_status_t status;

    // The station's place in its list; a count of zero shows no number.
    size_t index;
    size_t count;
    const ui_now_playing_t *now;
    /* What the player is doing, when it is worth a line: connecting,
     * reconnecting, failed. It takes the performer's row while it lasts. */
    const char *state;
    /* The track's mark, for a source that keeps one: -1 none, 0 not marked,
     * 1 liked, 2 disliked - ui.c's own encoding. It stands where the number
     * would, which a Yandex wave has no use for. */
    int8_t like;
    // Paused: a mark beside the number, the rest of the frame as it was.
    bool paused;

    const char *codec;
    uint16_t bitrate_kbps;
    uint32_t sample_rate_hz;
    uint8_t volume;
    ui_min_sound_out_t sound_out;

    /* Aiming a jump within the track: the line shows the place aimed at, in
     * the accent, rather than the place played - as the classic scrubber. */
    bool seeking;

    bool have_fill;
    uint8_t fill;
    bool have_progress;
    uint32_t elapsed_s;
    uint32_t total_s;
    uint32_t fm_khz;
    /* The digits as the classic screen settled them: the knob's frequency
     * while tuning by hand, the chip's moving one during a search - which
     * fm_khz does not follow. Accent while tuning. */
    const char *fm_digits;
    bool tuning;
    // The tuner's reception, drawn where a stream has its parameters.
    bool fm_stereo;
    bool fm_rds;
    uint8_t fm_signal;  // 0..PLAYER_FM_SIGNAL_BARS
} ui_minimal_input_t;

// Builds the panel on `screen`. Once, at start-up.
void ui_minimal_create(lv_obj_t *screen);

// Whether the panel exists - the style was chosen at this boot.
bool ui_minimal_active(void);

// Brings the panel in line with `input`; touches LVGL only where it changed.
void ui_minimal_update(const ui_minimal_input_t *input);

/* The panel's own heart and speaker, for ui.c's touch to find where they are
 * drawn; NULL without the panel. */
lv_obj_t *ui_minimal_like(void);
lv_obj_t *ui_minimal_volume_icon(void);
// The source's name at the left of the status row, which opens the others.
lv_obj_t *ui_minimal_source_title(void);
// The status row's temperature, which a tap opens the weather from.
lv_obj_t *ui_minimal_temperature(void);

// Moves the marquees one frame. From the poll loop, like the classic ones.
void ui_minimal_tick(ui_text_scroll_mode_t mode, uint32_t now_ms);
/* After ui_min_set_palette: the colours the player set by its state, set
 * again in the new theme. */
void ui_minimal_repaint(void);

/* The analyser's bands, 0..255 each, low first: the spectrum redraws when a
 * column's lit cells change. */
void ui_minimal_spectrum(const uint8_t *levels, size_t bands);
