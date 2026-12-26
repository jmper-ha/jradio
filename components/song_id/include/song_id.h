#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Telling a song by its sound: a few seconds of a stream become a signature,
 * and a recognition service answers with the song. Prebuilt for jRadio; the
 * caller captures the sound, makes the HTTPS request from the URL, headers
 * and body this gives, and hands the answer back to be read.
 *
 * Pure: no allocation, no I/O, no platform calls. */

// The rate the signature is taken at; any stream is brought to it first.
#define SONG_ID_RATE_HZ 16000U

/* Any stream's stereo 16-bit PCM to 16 kHz mono. The caller allocates
 * song_id_resampler_size() bytes. */
typedef struct song_id_resampler song_id_resampler_t;
size_t song_id_resampler_size(void);
void song_id_resampler_init(song_id_resampler_t *resampler, uint32_t rate);
/* Takes `frames` stereo frames and writes up to `out_max` samples to `out`;
 * returns how many it wrote. What does not fit is lost. */
size_t song_id_resample(song_id_resampler_t *resampler, const int16_t *stereo, size_t frames,
                        int16_t *out, size_t out_max);

/* The signature being built; song_id_signature_size() bytes - some 860 KB,
 * PSRAM's - allocated by the caller for the length of one recognition. */
typedef struct song_id_signature song_id_signature_t;
size_t song_id_signature_size(void);
void song_id_signature_init(song_id_signature_t *signature);
// 16 kHz mono samples, any number at a time.
void song_id_signature_feed(song_id_signature_t *signature, const int16_t *samples, size_t count);
/* The signature of everything fed so far, into `out`; 0 when it does not
 * fit. Feeding may go on afterwards, for a longer one. */
size_t song_id_signature_encode(const song_id_signature_t *signature, uint8_t *out, size_t size);
uint32_t song_id_signature_ms(const song_id_signature_t *signature);

/* The request: an HTTPS POST to this URL, made fresh from 16 random bytes
 * for every question; 0 when it does not fit. */
size_t song_id_request_url(const uint8_t random[16], char *out, size_t size);
// The request's headers, User-Agent among them; false past the last.
bool song_id_request_header(size_t index, const char **name, const char **value);
/* The request's JSON body around an encoded signature; 0 when it does not
 * fit. `timestamp_ms` is the Unix time. */
size_t song_id_request_body(const uint8_t *signature, size_t length, uint32_t sample_ms,
                            uint64_t timestamp_ms, char *out, size_t size);

#define SONG_ID_TEXT_MAX 96U
#define SONG_ID_URL_MAX 256U
typedef struct {
    char artist[SONG_ID_TEXT_MAX];
    char title[SONG_ID_TEXT_MAX];
    // The artwork's URL as the answer gives it; "" for none.
    char cover[SONG_ID_URL_MAX];
    // Where in the song the sound that was sent begins; 0 when not given.
    uint32_t offset_ms;
    // The song's id in Apple's catalogue; "" for none.
    char catalogue_id[24];
} song_id_answer_t;

/* The song in the service's answer, read without allocating. False for an
 * answer that names none - speech, an advert, a song it does not know - and
 * for one that could not be read. */
bool song_id_read_answer(const char *json, size_t length, song_id_answer_t *answer);
