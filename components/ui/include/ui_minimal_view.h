#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_source.h"
#include "device_language.h"

/* What the minimal style's player shows, worked out apart from drawing it.
 *
 * The style has one frame for every source and every panel - status row,
 * number, name, track, spectrum, stream parameters, one full-width line and a
 * row under it - and only what fills it changes. Those answers are here, pure,
 * so the host tests can hold them; ui_minimal.c only draws them. The three
 * now-playing lines are not: they come from ui_now_playing.h, which both
 * styles and the web page share. */

/* "MP3 · 256 kbps · 44.1 kHz": what is known, in that order, with nothing in
 * place of what is not - a dash would hold a place in a line that has no
 * shape to keep, unlike the classic style's. Empty when nothing is known
 * yet. `two_lines` breaks after the bitrate, for a portrait panel. */
void ui_min_params_text(char *text, size_t text_size, const char *codec, uint16_t bitrate_kbps,
                        uint32_t sample_rate_hz, bool two_lines);

/* "07 / 16", 1-based as on every screen, the number padded to the width of
 * the count and to two digits at least, so the slash stays put while the
 * station changes. Empty when there is no list to count in. */
void ui_min_index_text(char *text, size_t text_size, size_t index, size_t count);

/* The status row's label, in capitals: "ИНТЕРНЕТ-РАДИО", "USB", "SD", "FM",
 * the media server's own name for DLNA. `narrow` asks for the short ones a
 * 240 px wide panel has room for. A server name is raised to capitals in its
 * ASCII letters only; an empty one falls back to "DLNA". */
void ui_min_source_label(char *text, size_t text_size, audio_source_t source,
                         const char *dlna_server, bool narrow, device_language_t language);

typedef enum {
    UI_MIN_LINE_NONE = 0,
    // A stream: how full the decoder's input is, in grey.
    UI_MIN_LINE_BUFFER,
    // A track with a position: how far in, in white.
    UI_MIN_LINE_PROGRESS,
    // The tuner: the band, with the needle at the frequency.
    UI_MIN_LINE_BAND,
} ui_min_line_kind_t;

#define UI_MIN_LINE_TEXT_MAX 24

/* The full-width line and the row under it. `permille` is how far along the
 * line is filled, or where the needle stands on the band; the band's own
 * labels come from ui_min_fm_marks(). */
typedef struct {
    ui_min_line_kind_t kind;
    uint16_t permille;
    char left[UI_MIN_LINE_TEXT_MAX];
    char right[UI_MIN_LINE_TEXT_MAX];
} ui_min_line_t;

/* What the readings at hand say for this source. `fill` is
 * player_control_input_fill(), `elapsed`/`total` player_control_track_progress()
 * - each with whether it answered. A track whose length is not known yet
 * shows its time and an empty line rather than a guess. A phone over
 * Bluetooth reports neither, and gets no line. */
void ui_min_line(ui_min_line_t *line, audio_source_t source, bool have_fill, uint8_t fill,
                 bool have_progress, uint32_t elapsed_s, uint32_t total_s, uint32_t fm_khz,
                 device_language_t language);

/* The band the FM line spans. 87.5 rather than the tuner's 87.0: no station
 * in the listeners' countries sits under it, and the half megahertz is room
 * the marks would otherwise spend on nothing. */
#define UI_MIN_FM_BAND_LOW_KHZ 87500U
#define UI_MIN_FM_BAND_HIGH_KHZ 108000U

// Where `khz` stands along the band, 0..1000, held to the band's ends.
uint16_t ui_min_fm_permille(uint32_t khz);

/* The marks under the band, in kHz, low to high: every 4 MHz from 88, or for
 * a narrow panel 88, 96, 104 and 108. Returns how many were written. */
size_t ui_min_fm_marks(uint32_t *khz, size_t capacity, bool narrow);

/* The spectrum's columns, each as a count of lit cells, 0..rows.
 *
 * `levels` are the analyser's bands, 0..255, low frequencies first; there
 * need not be as many as columns. A column takes the loudest band that falls
 * in it - an average would flatten a lone peak, and a peak is what the eye
 * follows - and a band wider than a column feeds each column it covers. A
 * level rounds to the nearest cell, so silence is a dark strip and a level
 * just over zero is not a lit floor. */
void ui_min_spectrum_cells(const uint8_t *levels, size_t band_count, uint8_t *cells,
                           size_t columns, uint8_t rows);

/* A reading held until a new value has lasted, for the tuner's marks.
 *
 * The chip's stereo flag and signal level flicker at the edge of reception -
 * a station on the line between stereo and mono flips several times a
 * second, and the bars climb and drop by one with it - which on the screen
 * read as a fault rather than as a margin. A value is shown once it has been
 * read without a break for `hold_ms`; going back to the shown one cancels the
 * wait, so a reading that wobbles between two values stays on the first. The
 * first reading is shown at once - there is nothing to wait out yet. Pure:
 * the clock is passed in. */
typedef struct {
    bool started;
    uint8_t shown;
    uint8_t candidate;
    uint32_t since_ms;
} ui_min_steady_t;

uint8_t ui_min_steady(ui_min_steady_t *steady, uint8_t value, uint32_t hold_ms, uint32_t now_ms);

