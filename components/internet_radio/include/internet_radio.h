#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#include "icy_metadata.h"
#include "internet_radio_state.h"
#include "station_catalog.h"

#define INTERNET_RADIO_TITLE_MAX_LEN ICY_METADATA_TITLE_MAX_LEN

typedef struct {
    internet_radio_state_t state;
    size_t station_index;
    /* 64, as the snapshot's context it is copied into (PLAYER_NAME_MAX_LEN).
     * At 32 the 31 bytes held a Windows-1251 icy-name whole but only half of
     * it once read as UTF-8, two bytes a letter: "Радио Олимп, Челя". */
    char station[64];
    char title[INTERNET_RADIO_TITLE_MAX_LEN];
    char codec[8];
    uint16_t bitrate_kbps;
    uint32_t sample_rate_hz;
    /* How full the decoder's input buffer is, 0..100. Reads ~50 on a healthy
     * stream because the read loop targets half the buffer; see
     * radio_prebuffer_percent(). */
    uint8_t buffer_percent;
} internet_radio_status_t;

/* Supplies the next track of a source that is a chain of finite tracks rather
 * than an endless stream - a Yandex Music station. Returns a URL that stays
 * valid until the next call, or NULL when the chain cannot go on; `title`
 * receives the line to show while it plays.
 *
 * A function pointer rather than a direct call because the chain lives in the
 * yandex_music component, and the audio path must not depend on it: what this
 * file knows is "an HTTP stream that ends and is followed by another one",
 * which is all it needs to know. */
typedef const char *(*internet_radio_track_source_fn)(char *title, size_t title_size);

/* The link for the track already on the air, for reopening it where a pause
 * left it. Returns NULL when it cannot be had, and the chain then moves on to
 * the next track the way it always did.
 *
 * Separate from the source above because the two ask opposite questions - "the
 * next one" against "this one again" - and because this must teach the station
 * nothing: a track resumed is not a track played twice. */
typedef const char *(*internet_radio_track_reopen_fn)(void);

/* Starts such a chain under `display_name`, fed by `source` and resumed by
 * `reopen`. The first track is fetched here, so this blocks for as long as the
 * API calls take.
 *
 * The two functions are arguments rather than something registered beforehand,
 * and that is the whole point. There are two kinds of chain now - the rotor
 * and a media server - and only one can be current, so a chain started while
 * the other one's feeder was installed asked *that* one for a link. It
 * answered NULL, because its source had been closed, and the station failed
 * with "produced no first track": Yandex Music was dead until a reboot from
 * the moment a single track had played off a media server. Passing them here
 * makes starting a chain fed by somebody else impossible to write. */
bool internet_radio_start_track_chain(const char *display_name,
                                      internet_radio_track_source_fn source,
                                      internet_radio_track_reopen_fn reopen);

/* Ends the current track early and moves the chain on. False when what is
 * playing is not a chain: a station has no next track, only a next station. */
bool internet_radio_skip_track(void);

/* Whether the chain's current track can be jumped in: playing, its length in
 * bytes known, and a format that picks up at any byte (MP3, ADTS AAC). */
bool internet_radio_track_seekable(void);
/* Jumps to `seconds` into the current track, `total_seconds` long - the
 * source knows the length, the radio only the bytes. The jump is made by the
 * decode task; false when the track cannot be jumped in. */
bool internet_radio_seek_track(uint32_t seconds, uint32_t total_seconds);

/* The listener's nudge for the station playing, in whole decibels, held to
 * AUDIO_LEVEL_NUDGE_LIMIT_DB and kept with what the levelling measured for
 * it. False when no station is playing: a chain's tracks each have their own
 * loudness, and one nudge for all of them would mean nothing. */
bool internet_radio_set_level_nudge(int nudge_db);

esp_err_t internet_radio_init(void);
esp_err_t internet_radio_start(void);
esp_err_t internet_radio_stop(void);
esp_err_t internet_radio_pause(void);
esp_err_t internet_radio_resume(void);
void internet_radio_get_status(internet_radio_status_t *status);
/* The picture the station names for the song playing, StreamUrl as it came,
 * or "" when it names none. */
void internet_radio_get_cover_url(char *url, size_t size);
/* How far into the current track the output is, counted from what has gone to
 * the DAC. False until there is a format to count in, and when nothing is on.
 * Means something only for a chain: a station has no start to count from. */
bool internet_radio_track_elapsed(uint32_t *seconds);
size_t internet_radio_station_count(void);
const station_catalog_entry_t *internet_radio_station_at(size_t index);
bool internet_radio_start_saved_station(void);
bool internet_radio_saved_station_index(size_t *index);
bool internet_radio_start_station_index(size_t index);
/* Plays a URL that is in no catalogue - the playlist editor trying a station
 * before it is saved. Nothing is written to the catalogue or to the resume
 * point; stopping is the ordinary stop. */
bool internet_radio_test_stream(const char *url, const char *name);
/* Whether any station in the catalogue names this picture file. The playlist
 * editor's save uses it to sweep away the ones nothing refers to. */
bool internet_radio_icon_in_use(const char *icon);
size_t internet_radio_current_station_index(void);
/* Replaces the saved station catalog. Never stops playback itself: if the
 * station that was playing is gone from the new list, *out_active_station_removed
 * is set and it is the caller's job to stop the source (stopping blocks for
 * seconds, which must not happen on the HTTP server task). */
esp_err_t internet_radio_catalog_replace(const char *text, size_t length, size_t *out_count,
                                         bool *out_active_station_removed);
