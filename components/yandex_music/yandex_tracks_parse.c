#include <stdio.h>
#include <string.h>

#include "yandex_json_reader.h"
#include "yandex_track.h"

/* Joins performers into one credit line. Unlike an id, this is display text:
 * when the line will not fit, the artists that do are kept and the rest are
 * dropped, because a track credited to the first two of three names is still
 * worth playing. */
static bool yandex_parse_artists(json_reader_t *reader, char *output, size_t capacity)
{
    if (!json_accept(reader, '[')) return false;
    output[0] = '\0';
    size_t length = 0U;
    json_skip_whitespace(reader);
    if (json_accept(reader, ']')) return true;

    while (true) {
        json_reader_t artist = *reader;
        char name[YANDEX_TRACK_ARTIST_MAX + 1U];
        if (json_enter_object_key(&artist, "name") &&
            json_read_string_clipped(&artist, name, sizeof(name)) && name[0] != '\0') {
            const size_t separator = (length > 0U) ? 2U : 0U;
            const size_t needed = separator + strlen(name);
            if (length + needed < capacity) {
                if (separator > 0U) {
                    memcpy(output + length, ", ", separator);
                    length += separator;
                }
                strcpy(output + length, name);
                length += strlen(name);
            }
        }
        if (!json_skip_value(reader)) return false;
        json_skip_whitespace(reader);
        if (json_accept(reader, ',')) continue;
        return json_accept(reader, ']');
    }
}

/* Reads one "track" object. The walk is by structure rather than by key name
 * on purpose: a batch of five carries 35 "id" fields and 24 "name" fields,
 * and all but five of each belong to nested albums, artists and labels. */
static bool yandex_parse_track(json_reader_t *reader, yandex_track_t *track)
{
    *track = (yandex_track_t){0};
    bool available = true;

    if (!json_accept(reader, '{')) return false;
    json_skip_whitespace(reader);
    if (json_accept(reader, '}')) return false;
    while (true) {
        char key[32];
        if (!json_read_string(reader, key, sizeof(key))) key[0] = '\0';
        if (!json_accept(reader, ':')) return false;

        if (strcmp(key, "id") == 0) {
            /* A string in the rotor's answers; written as a number elsewhere,
             * which reads the same once it is text. */
            json_reader_t number = *reader;
            uint32_t value = 0U;
            if (!json_read_string(reader, track->id, sizeof(track->id))) {
                if (!json_read_uint(&number, &value)) return false;
                *reader = number;
                snprintf(track->id, sizeof(track->id), "%u", (unsigned)value);
            }
        } else if (strcmp(key, "title") == 0) {
            if (!json_read_string_clipped(reader, track->title, sizeof(track->title))) {
                return false;
            }
        } else if (strcmp(key, "version") == 0) {
            if (!json_read_string_clipped(reader, track->version, sizeof(track->version))) {
                return false;
            }
        } else if (strcmp(key, "coverUri") == 0) {
            /* Display only, and the track is perfectly playable without it, so
             * a cover that will not fit is dropped rather than refused. */
            if (!json_read_string_clipped(reader, track->cover, sizeof(track->cover))) {
                return false;
            }
        } else if (strcmp(key, "durationMs") == 0) {
            if (!json_read_uint(reader, &track->duration_ms)) return false;
        } else if (strcmp(key, "r128") == 0) {
            /* An object; only its "i" is wanted ("tp", the true peak, is the
             * volume's business). A shape that is not that is skipped, not
             * fatal: the track plays the same, only measured instead. */
            json_reader_t loudness = *reader;
            float lufs = 0.0f;
            if (json_enter_object_key(&loudness, "i") && json_read_number(&loudness, &lufs) &&
                lufs < 0.0f && lufs > -70.0f) {
                track->has_loudness = true;
                track->loudness_lufs = lufs;
            }
            if (!json_skip_value(reader)) return false;
        } else if (strcmp(key, "available") == 0) {
            if (!json_read_bool(reader, &available)) return false;
        } else if (strcmp(key, "artists") == 0) {
            if (!yandex_parse_artists(reader, track->artist, sizeof(track->artist))) {
                return false;
            }
        } else if (!json_skip_value(reader)) {
            return false;
        }

        json_skip_whitespace(reader);
        if (json_accept(reader, ',')) continue;
        if (!json_accept(reader, '}')) return false;
        break;
    }

    return available && track->id[0] != '\0';
}

bool yandex_tracks_parse_batch(const char *json, yandex_track_batch_t *batch)
{
    if (json == NULL || batch == NULL) return false;
    *batch = (yandex_track_batch_t){0};

    json_reader_t reader = {.cursor = json};
    json_reader_t probe = reader;
    if (json_enter_object_key(&probe, "result")) {
        reader = probe;
    }
    /* Read before descending into the sequence, from a copy: the reader never
     * rewinds, and batchId sits beside "sequence" rather than inside it. Too
     * long to fit is not an error - the feedback endpoint accepts events
     * without a batch id, so the field is simply left empty. */
    json_reader_t batch_id = reader;
    if (json_enter_object_key(&batch_id, "batchId")) {
        (void)json_read_string(&batch_id, batch->batch_id, sizeof(batch->batch_id));
    }
    /* Neither is clipped: a session id is part of a path, and half of one
     * names nobody's session. Too long leaves it empty. */
    json_reader_t session = reader;
    if (json_enter_object_key(&session, "radioSessionId") &&
        !json_read_string(&session, batch->session_id, sizeof(batch->session_id))) {
        batch->session_id[0] = '\0';
    }
    json_reader_t unknown = reader;
    if (json_enter_object_key(&unknown, "unknownSession")) {
        (void)json_read_bool(&unknown, &batch->unknown_session);
    }

    if (!json_enter_object_key(&reader, "sequence")) return false;
    if (!json_accept(&reader, '[')) return false;
    json_skip_whitespace(&reader);
    if (json_accept(&reader, ']')) return false;

    while (true) {
        json_reader_t entry = reader;
        yandex_track_t track;
        bool liked = false;
        json_reader_t like = reader;
        if (json_enter_object_key(&like, "liked")) {
            (void)json_read_bool(&like, &liked);
        }
        if (json_enter_object_key(&entry, "track") && yandex_parse_track(&entry, &track) &&
            batch->count < YANDEX_TRACK_BATCH_MAX) {
            track.liked = liked;
            batch->tracks[batch->count++] = track;
        }
        if (!json_skip_value(&reader)) return batch->count > 0U;
        json_skip_whitespace(&reader);
        if (json_accept(&reader, ',')) continue;
        break;
    }
    return batch->count > 0U;
}

bool yandex_search_parse_tracks(const char *json, yandex_track_t *tracks, size_t max,
                                size_t *count)
{
    if (json == NULL || tracks == NULL || count == NULL) return false;
    *count = 0U;
    json_reader_t reader = {.cursor = json};
    if (!json_enter_object_key(&reader, "result") || !json_enter_object_key(&reader, "tracks") ||
        !json_enter_object_key(&reader, "results") || !json_accept(&reader, '[')) {
        return false;
    }
    json_skip_whitespace(&reader);
    if (json_accept(&reader, ']')) return true;
    while (*count < max) {
        json_reader_t entry = reader;
        if (yandex_parse_track(&entry, &tracks[*count])) ++*count;
        if (!json_skip_value(&reader)) break;
        json_skip_whitespace(&reader);
        if (!json_accept(&reader, ',')) break;
    }
    return true;
}
