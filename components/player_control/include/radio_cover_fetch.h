#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The network half of radio_cover.h: a task of its own that looks a song up
 * and downloads its picture, so that neither the player's task nor the
 * stream waits on Deezer. It only fetches. What is shown, and when, is the
 * player's (player_control.c), which takes the bytes from here and puts them
 * up the way it puts up a station's picture. */

/* Asks for the cover of `title`, superseding any question still open; the
 * answer carries `generation` back, so one that comes in after the song has
 * changed again is told apart. `stream_url` is the station's own StreamUrl,
 * "" for none. False when the task could not be started. */
bool radio_cover_fetch_request(uint32_t generation, const char *title, const char *stream_url);

/* An answer, if one has come in since the last call: true with `bytes` (the
 * picture, the caller's to free with free(); NULL when nothing was found)
 * and the generation it answers. */
bool radio_cover_fetch_take(uint32_t *generation, uint8_t **bytes, size_t *length);
