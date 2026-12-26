#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The stream's sound for song_id.h: what the radio hands its output, turned
 * to 16 kHz mono as it goes and kept until a recognition has read it. Taken
 * at the output rather than where the stream comes in, because a title
 * arrives seconds ahead of the song it names - the prebuffer is between -
 * and it is the song being heard that is asked about. */

/* The radio's task, with every block it writes out: stereo 16-bit `frames`
 * at `rate`. Costs a load and a branch while nothing is being captured. */
void song_id_feed(const int16_t *stereo, size_t frames, uint32_t rate);

/* Twelve seconds, the longest a recognition listens: 384 KB of PSRAM. */
#define SONG_ID_CAPTURE_MAX (12U * 16000U)

/* Starts keeping up to `samples` (at most SONG_ID_CAPTURE_MAX) of 16 kHz
 * sound, dropping what an earlier capture kept. False when there is no room
 * for the buffer, which is taken once, in PSRAM, and kept. */
bool song_id_capture_start(size_t samples);
// How many samples have come in; they stay put until the next start.
size_t song_id_capture_count(void);
const int16_t *song_id_capture_samples(void);
void song_id_capture_stop(void);
