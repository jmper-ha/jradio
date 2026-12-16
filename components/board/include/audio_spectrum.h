#pragma once

#include <stddef.h>
#include <stdint.h>

/* The spectrum the minimal style's player shows: how loud each part of the
 * band is, low notes on the left.
 *
 * A Fourier transform of the last 1024 samples (23 ms at 44.1 kHz), taken by
 * the screen when it draws rather than by the audio path, which only keeps
 * the samples (see board_audio_spectrum_take). The bins are gathered into
 * bands spaced by octave fractions from 50 Hz to 16 kHz - a note's octave up
 * is a column further, as the ear hears it - and each band is the loudest bin
 * in it, in decibels, tilted up towards the treble: music has less energy the
 * higher it goes, and without the tilt the right half of the strip would
 * never light.
 *
 * The bands rise at once and fall at a fixed rate, the way an analyser's bars
 * do, so a drum hit is seen and the strip does not flicker between frames.
 * Pure: the clock is passed in, and the host tests hold it. */

#define AUDIO_SPECTRUM_SAMPLES 1024U
#define AUDIO_SPECTRUM_BANDS 40U
#define AUDIO_SPECTRUM_LOW_HZ 50.0f
#define AUDIO_SPECTRUM_HIGH_HZ 16000.0f
// The range a band's level spans, 0 to 255, below full scale.
#define AUDIO_SPECTRUM_FLOOR_DB (-66.0f)
// How fast a band falls once the sound has left it; 48 looked sluggish (Ден, 2026-12-16).
#define AUDIO_SPECTRUM_FALL_DB_PER_S 96.0f
// Added per octave above 1 kHz and taken per octave below it.
#define AUDIO_SPECTRUM_TILT_DB_PER_OCTAVE 3.0f

typedef struct {
    float re[AUDIO_SPECTRUM_SAMPLES];
    float im[AUDIO_SPECTRUM_SAMPLES];
    float window[AUDIO_SPECTRUM_SAMPLES];
    float cos_table[AUDIO_SPECTRUM_SAMPLES / 2U];
    float sin_table[AUDIO_SPECTRUM_SAMPLES / 2U];
    // Each band as last shown, in decibels above the floor.
    float shown_db[AUDIO_SPECTRUM_BANDS];
    uint32_t rate;
    // The first bin and one past the last of each band, for `rate`.
    uint16_t first_bin[AUDIO_SPECTRUM_BANDS];
    uint16_t end_bin[AUDIO_SPECTRUM_BANDS];
} audio_spectrum_t;

void audio_spectrum_init(audio_spectrum_t *spectrum);

/* One frame: `samples` are the last AUDIO_SPECTRUM_SAMPLES mono samples,
 * oldest first, at `rate`; `elapsed_ms` is how long since the last frame,
 * which is what the fall is counted in. `levels` gets AUDIO_SPECTRUM_BANDS
 * values, 0..255. */
void audio_spectrum_run(audio_spectrum_t *spectrum, const int16_t *samples, uint32_t rate,
                        uint32_t elapsed_ms, uint8_t *levels);

/* Lets the bands fall for `elapsed_ms` with no sound in them: a pause, or a
 * source that sends nothing through this path. */
void audio_spectrum_fall(audio_spectrum_t *spectrum, uint32_t elapsed_ms, uint8_t *levels);
