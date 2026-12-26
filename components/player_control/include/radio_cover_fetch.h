#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The network half of radio_cover.h: a task of its own that looks a song up
 * and downloads its picture, so that neither the player's task nor the
 * stream waits on Deezer. It only fetches. What is shown, and when, is the
 * player's (player_control.c), which takes the bytes from here and puts them
 * up the way it puts up a station's picture. */

/* "Artist - Title" as Shazam names them; the snapshot's stream_title,
 * which it is shown in. */
#define RADIO_COVER_FETCH_HEARD_MAX 192U

typedef enum {
    // The cover by the title, from the station or a catalogue.
    RADIO_COVER_ASK_LOOK,
    /* The same, and failing that the song listened for (song_id.h): a title
     * no catalogue has a cover for, or one that names no song - "" or a
     * station's slogan. Up to twenty seconds. */
    RADIO_COVER_ASK_LOOK_LISTEN,
    // Listened for at once, whatever the title says: the remote's key.
    RADIO_COVER_ASK_LISTEN,
} radio_cover_ask_t;

/* Asks for the cover of `title`, superseding any question still open; the
 * answer carries `generation` back, so one that comes in after the song has
 * changed again is told apart. `stream_url` is the station's own StreamUrl,
 * "" for none. False when the task could not be started. */
bool radio_cover_fetch_request(uint32_t generation, const char *title, const char *stream_url,
                               radio_cover_ask_t how);

/* Drops the question still open: a recognition stops listening at once, so
 * the next station's sound is not taken for the last one's song. */
void radio_cover_fetch_cancel(void);

/* An answer, if one has come in since the last call: true with `bytes` (the
 * picture, the caller's to free with free(); NULL when nothing was found),
 * the generation it answers, and in `heard` the song that was listened for
 * where the title named none or the question was RADIO_COVER_ASK_LISTEN -
 * "" otherwise, and when nothing was heard. `again_ms` is how soon the heard
 * song ends and the next is worth listening for; 0 when that is not known. */
bool radio_cover_fetch_take(uint32_t *generation, uint8_t **bytes, size_t *length, char *heard,
                            size_t heard_size, uint32_t *again_ms);
