#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A cover for the song a station is playing, looked up by the line in its
 * ICY metadata - a station sends no picture, only "Artist - Title". Asked for
 * by Ден, 2026-12-25: the station's own picture replaced by the song's while
 * it plays, and the station's back when nothing is found.
 *
 * The catalogue is Deezer's first: of iTunes and Deezer, tried on what the
 * playlist's stations were playing that day, Deezer found all eleven songs and
 * iTunes put a Jack Johnson song under the James Taylor Quartet and an
 * orchestra's cover under Pink Floyd. It answers over plain HTTP, pictures
 * included, so the lookup takes no second TLS session beside an HTTPS
 * stream. A station that names its own picture in StreamUrl (Radio Paradise)
 * is believed instead.
 *
 * Deezer's search is free text and its first answer is not to be trusted, so
 * an answer is only taken when its artist and its title are the line's:
 * the artist's words the same set either way round ("ЛЕПС, ГРИГОРИЙ" is
 * "Григорий Лепс"), and the titles the same from the start. Stations write
 * the line either way round - Radio Montmartre sends "Title - ARTIST" - so
 * both are tried. "Реклама" or "Европа Плюс - Лучшая музыка" finds nothing,
 * which is the point. Pure, and tested on the host. */

#define RADIO_COVER_TEXT_MAX 96U
// Deezer's picture id: 32 hex digits.
#define RADIO_COVER_ID_LEN 32U
// A picture's whole URL, Apple's or a station's.
#define RADIO_COVER_URL_MAX 256U
// What ends the first of several artists on the line.
#define RADIO_COVER_ARTIST_BREAKS "/&,"

typedef struct {
    char artist[RADIO_COVER_TEXT_MAX];
    char track[RADIO_COVER_TEXT_MAX];
} radio_cover_query_t;

/* The two halves of "Artist - Title", the bracketed bits - "[1950]",
 * "(by Morandi)" - left out. False when the line has no dash between two
 * halves: a station's own slogan, an advert. */
bool radio_cover_split(const char *title, radio_cover_query_t *query);

/* What the tuner's song is now, from the line it had and the radiotext just
 * read, into `line` (`size` bytes; it holds the line it had). RDS sends its
 * text in pieces and stations add to it - Europa Plus's "... ** www.
 * europaplus" came whole as "... ** www.europaplus.ru" eleven seconds later
 * (2026-12-26) and was asked about twice - so a text that only lengthens or
 * shortens the line is the same song, and the line stays as it was. Slogans
 * and phone numbers sent between titles name no song and leave it alone too;
 * only a text that names another song replaces it. True when it did. */
bool radio_cover_tuner_line(char *line, size_t size, const char *radiotext);

/* The search's path and query on api.deezer.com, for the five best answers.
 * Zero when it does not fit. */
size_t radio_cover_search_path(const radio_cover_query_t *query, char *out, size_t size);

/* The picture id of the first of the search's answers that is the song, into
 * `id` (RADIO_COVER_ID_LEN + 1 bytes at least), and the song's length into
 * `length_ms` (may be NULL; 0 when the answer has none). False when none is. */
bool radio_cover_pick(const char *json, size_t length, const radio_cover_query_t *query,
                      char *id, size_t id_size, uint32_t *length_ms);

/* The second catalogue, asked only when Deezer finds nothing: iTunes, on
 * Ден's word, 2026-12-25. Its search answers HTTPS alone - a TLS session,
 * spent only then - but its pictures come over plain HTTP. Its answers go
 * through the same matching as Deezer's, which is what made its earlier
 * misses (a cover version under Pink Floyd) harmless. The path and query on
 * itunes.apple.com, zero when it does not fit; a Cyrillic line asks the
 * Russian store. */
size_t radio_cover_itunes_search_path(const radio_cover_query_t *query, char *out, size_t size);

/* The first answer that is the song, as a plain-http URL of its picture at
 * `px` square, and its length as radio_cover_pick() gives it. False when none is. */
bool radio_cover_pick_itunes(const char *json, size_t length, const radio_cover_query_t *query,
                             unsigned px, char *url, size_t size, uint32_t *length_ms);

/* Whether a catalogue's own artist and title are the line's song, by the
 * same rules - for a catalogue read elsewhere (Yandex's, yandex_search.h). */
bool radio_cover_matches(const radio_cover_query_t *query, const char *artist,
                         const char *title);

/* The same song asked for by its first artist alone, for a second search
 * when the first finds nothing: Дорога.FM glues its artists together,
 * "ПОЛОТНО, АНАТОЛИЙКАРМАНОВ, ФЕДОР", and a word that is two names finds
 * nothing anywhere. The match is still made against the whole line. False
 * when the line has only the one artist. */
bool radio_cover_lead_query(const radio_cover_query_t *query, radio_cover_query_t *lead);

/* For a catalogue's only answer to the search: its title the line's whole
 * title and at least 15 letters long, whoever it is credited to. The two
 * readers above apply this themselves. */
bool radio_cover_matches_lone(const radio_cover_query_t *query, const char *title);

/* The picture's path on cdn-images.dzcdn.net, `px` square. */
size_t radio_cover_image_path(const char *id, unsigned px, char *out, size_t size);

/* Whether a StreamUrl names a picture this can fetch: plain http, ending in
 * .jpg, .jpeg or .png before any query. An https one is passed over rather
 * than costing a TLS session. */
bool radio_cover_stream_image(const char *url);

/* The path on itunes.apple.com that looks the heard song up by its id, for
 * its length; 0 when the id is not a number or does not fit. */
size_t radio_cover_heard_lookup_path(const char *apple_id, char *out, size_t size);

/* The song's length from that lookup's answer. False when the answer has no
 * song, or one with no length. */
bool radio_cover_read_length(const char *json, size_t length, uint32_t *ms);

/* The heard song's artwork as a plain-http URL at `px` square: the answer
 * names it at 400x400 over https on mzstatic, which serves any size over
 * either. False for a URL that is not Apple's. */
bool radio_cover_heard_picture(const char *cover, unsigned px, char *url, size_t size);

/* Whether what was heard is the line's song, more loosely than a search's
 * answer: its artist or its title will do. A recognition is not a search,
 * so the line did not shape the answer; what this guards against is the
 * song before - a title comes in seconds ahead of its sound - and a station
 * that names one song and plays another. */
bool radio_cover_resembles(const radio_cover_query_t *query, const char *artist,
                           const char *title);
