#include "radio_cover_fetch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "radio_cover.h"
#include "song_id.h"
#include "song_id_capture.h"
#include "yandex_link.h"
#include "yandex_search.h"
#include "yandex_track.h"

static const char *TAG = "radio_cover";

#define COVER_HTTP_TIMEOUT_MS 5000
// Deezer's five answers came to 13 KB at most, Apple's to 8 KB.
#define COVER_SEARCH_MAX (24U * 1024U)
/* Yandex answers a page of twenty tracks, each with its albums, and has no
 * smaller page to ask for. */
#define COVER_YANDEX_MAX (128U * 1024U)
#define COVER_YANDEX_TRACKS 10U
// Yandex's sizes are fixed; the nearest above the tile's.
#define COVER_YANDEX_SIZE "200x200"
/* A station's own picture can be large - Radio Paradise's are 500 px and
 * 58 KB; Deezer's at COVER_PX are 4 KB. */
#define COVER_IMAGE_MAX (96U * 1024U)
/* The tile is ALBUM_ART_MAX_SIZE at most; asked for at that, the picture
 * needs no scaling down. */
#define COVER_PX 160U
/* ota_check's worker's size, which does the same TLS handshake: iTunes'
 * search is HTTPS. The stack is in PSRAM, as that worker's and the radio's
 * own HTTPS task's are, so it costs the decoder's internal RAM nothing. */
#define COVER_TASK_STACK 8192U
// Songs a station plays again within the hour are not looked up again.
#define COVER_CACHE_SIZE 8U
/* A title comes in this long before its song is heard - the prebuffer is
 * between them, up to eight seconds - so a song is listened to only after. */
#define LISTEN_AFTER_TITLE_MS 10000U
/* Five seconds first, which tells most songs; ten, then twelve - the same
 * capture, kept going - for one that a voice or a crossfade hid, or that
 * the phone's app told on 2026-12-26 by listening longer. Shazam finds
 * nothing in fifteen or more: the same recordings told at 14 s answered
 * nothing at 15 (Arabesque, Мартынов, 2026-12-26). */
static const uint32_t k_listen_ms[] = {5000U, 10000U, 12000U};
// A stream that stops while being listened to: given up this much later.
#define LISTEN_SLACK_MS 4000U
#define LISTEN_SIGNATURE_MAX (16U * 1024U)
// Base64 of the signature, and the JSON around it.
#define LISTEN_BODY_MAX (24U * 1024U)
// The answer is 7 KB for a song.
#define LISTEN_ANSWER_MAX (32U * 1024U)
/* A song heard is listened for again a little after it ends - by its length
 * in Apple's catalogue less where in it the sound was - so the next song is
 * named soon after it starts. How long a wait is trusted is the player's
 * call (player_control.c). */
#define LISTEN_AFTER_END_MS 5000U
#define LISTEN_AGAIN_MIN_MS 5000U
#define LISTEN_AGAIN_MAX_MS (60U * 60U * 1000U)

typedef struct {
    uint32_t hash;
    // The picture's URL; "" for a song neither catalogue has.
    char url[RADIO_COVER_URL_MAX];
    // The song's length where the catalogue gave it, 0 otherwise.
    uint32_t length_ms;
} cache_entry_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
// The question, under the lock.
static uint32_t s_asked_generation;
static char s_asked_title[RADIO_COVER_TEXT_MAX * 2U];
static char s_asked_url[192];
static radio_cover_ask_t s_asked_how;
static int64_t s_asked_us;
// The answer, under the lock.
static bool s_answered;
static uint32_t s_answer_generation;
static uint8_t *s_answer_bytes;
static size_t s_answer_length;
static char s_answer_heard[RADIO_COVER_FETCH_HEARD_MAX];
static uint32_t s_answer_again_ms;
// The worker's alone; in PSRAM, being 2 KB of URLs.
static cache_entry_t *s_cache;
static size_t s_cache_next;

static uint32_t hash_of(const char *text)
{
    // FNV-1a: a key for eight titles, not a checksum.
    uint32_t hash = 2166136261U;
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0'; ++c) {
        hash = (hash ^ *c) * 16777619U;
    }
    return hash == 0U ? 1U : hash;
}

/* One GET into a PSRAM buffer of `capacity`. Returns the buffer - the
 * caller's - or NULL for anything but a 200 with a body. */
static uint8_t *fetch(const char *url, size_t capacity, size_t *length)
{
    *length = 0U;
    uint8_t *buffer = heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buffer == NULL) return NULL;
    const esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_GET,
        .timeout_ms = COVER_HTTP_TIMEOUT_MS,
        .user_agent = "jRadio/1.0",
        .keep_alive_enable = false,
        // A long Cyrillic query is three bytes a letter in the request line.
        .buffer_size_tx = 1024,
        // iTunes' search, the one HTTPS this asks; the bundle is ignored on HTTP.
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        free(buffer);
        return NULL;
    }
    esp_err_t err = esp_http_client_open(client, 0);
    if (err == ESP_OK && esp_http_client_fetch_headers(client) < 0) err = ESP_FAIL;
    int status = 0;
    int read = 0;
    if (err == ESP_OK) {
        status = esp_http_client_get_status_code(client);
        read = esp_http_client_read_response(client, (char *)buffer, (int)capacity);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (err != ESP_OK || status != 200 || read <= 0) {
        ESP_LOGW(TAG, "GET %.60s: %s, HTTP %d", url, esp_err_to_name(err), status);
        free(buffer);
        return NULL;
    }
    *length = (size_t)read;
    return buffer;
}

/* Yandex's catalogue, on the linked account; nothing without one. `ask`
 * is what is searched for, `query` the line every answer is matched against. */
static bool look_up_yandex(const radio_cover_query_t *ask, const radio_cover_query_t *query,
                           char *url, size_t size)
{
    char text[RADIO_COVER_TEXT_MAX * 2U + 2U];
    snprintf(text, sizeof(text), "%s %s", ask->artist, ask->track);
    char *answer = heap_caps_malloc(COVER_YANDEX_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    yandex_track_t *tracks = heap_caps_calloc(COVER_YANDEX_TRACKS, sizeof(*tracks),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool found = false;
    size_t count = 0U;
    const bool asked = answer != NULL && tracks != NULL &&
                       yandex_search_tracks(text, answer, COVER_YANDEX_MAX) == ESP_OK;
    // An answer with no track list at all is a search that found nothing.
    if (asked && !yandex_search_parse_tracks(answer, tracks, COVER_YANDEX_TRACKS, &count)) {
        ESP_LOGI(TAG, "Yandex: no tracks in an answer of %u bytes", (unsigned)strlen(answer));
    } else if (asked) {
        for (size_t i = 0U; i < count && !found; ++i) {
            found = radio_cover_matches(query, tracks[i].artist, tracks[i].title) &&
                    yandex_cover_url_sized(tracks[i].cover, COVER_YANDEX_SIZE, url, size);
        }
        if (!found && count == 1U) {
            found = radio_cover_matches_lone(query, tracks[0].title) &&
                    yandex_cover_url_sized(tracks[0].cover, COVER_YANDEX_SIZE, url, size);
        }
        // What it offered instead, which is what tells a gap in its catalogue
        // from a song the matching should have taken.
        if (!found) {
            ESP_LOGI(TAG, "Yandex: %u tracks for %s - %s", (unsigned)count, query->artist,
                     query->track);
            for (size_t i = 0U; i < count; ++i) {
                ESP_LOGI(TAG, "Yandex %u: %s - %s", (unsigned)(i + 1U), tracks[i].artist,
                         tracks[i].title);
            }
        }
    }
    free(tracks);
    free(answer);
    return found;
}

static void remember(uint32_t hash, const char *url, uint32_t length_ms)
{
    for (size_t i = 0U; i < COVER_CACHE_SIZE; ++i) {
        if (s_cache[i].hash == hash) {
            snprintf(s_cache[i].url, sizeof(s_cache[i].url), "%s", url);
            s_cache[i].length_ms = length_ms;
            return;
        }
    }
    s_cache[s_cache_next].hash = hash;
    snprintf(s_cache[s_cache_next].url, sizeof(s_cache[s_cache_next].url), "%s", url);
    s_cache[s_cache_next].length_ms = length_ms;
    s_cache_next = (s_cache_next + 1U) % COVER_CACHE_SIZE;
}

static uint8_t *search(const char *host, const char *path, size_t *length)
{
    char url[640];
    if (snprintf(url, sizeof(url), "%s%s", host, path) >= (int)sizeof(url)) return NULL;
    return fetch(url, COVER_SEARCH_MAX, length);
}

/* The picture's URL for the line into `url`, from the cache, Deezer, or
 * failing that iTunes. False for no song or none found - which is cached as
 * well, so an advert repeated every quarter hour is asked about once. A
 * catalogue that did not answer at all is not "nothing found": nothing is
 * cached then, and the line is asked about again next time. */
/* `length_ms`, the song's length where the catalogue that had the cover
 * gives one (Deezer, iTunes), 0 otherwise. */
static bool look_up(const char *title, char *url, size_t size, uint32_t *length_ms)
{
    *length_ms = 0U;
    const uint32_t hash = hash_of(title);
    for (size_t i = 0U; i < COVER_CACHE_SIZE; ++i) {
        if (s_cache[i].hash == hash) {
            snprintf(url, size, "%s", s_cache[i].url);
            *length_ms = s_cache[i].length_ms;
            return url[0] != '\0';
        }
    }
    url[0] = '\0';
    radio_cover_query_t query;
    if (!radio_cover_split(title, &query)) return false;
    char path[512];
    char id[RADIO_COVER_ID_LEN + 1U];
    const char *from = "Deezer";
    size_t length = 0U;
    /* The line as it is, then by its first artist (radio_cover_lead_query()),
     * then by the title alone: Deezer does not read Cyrillic as Latin, and it
     * has Ветлицкая only as "Natalia Vetlitskaya". The answer is matched
     * against the whole line every time. Plain HTTP, so the extra questions
     * cost no TLS. */
    radio_cover_query_t lead;
    const bool has_lead = radio_cover_lead_query(&query, &lead);
    radio_cover_query_t title_only = query;
    title_only.artist[0] = '\0';
    const radio_cover_query_t *const passes[] = {&query, has_lead ? &lead : NULL, &title_only};
    uint8_t *found = NULL;
    for (size_t pass = 0U; pass < 3U && url[0] == '\0'; ++pass) {
        if (passes[pass] == NULL) continue;
        if (radio_cover_search_path(passes[pass], path, sizeof(path)) == 0U) return false;
        found = search("http://api.deezer.com", path, &length);
        if (found == NULL) return false;
        if (radio_cover_pick((const char *)found, length, &query, id, sizeof(id), length_ms)) {
            memcpy(url, "http://cdn-images.dzcdn.net", 28U);
            if (radio_cover_image_path(id, COVER_PX, url + 27, size - 27U) == 0U) url[0] = '\0';
        }
        free(found);
    }
    // Yandex too is asked again by the first artist; it is the same TLS cost.
    if (url[0] == '\0' && (look_up_yandex(&query, &query, url, size) ||
                            (has_lead && look_up_yandex(&lead, &query, url, size)))) {
        from = "Yandex";
    }
    if (url[0] == '\0') {
        from = "iTunes";
        if (radio_cover_itunes_search_path(&query, path, sizeof(path)) == 0U) return false;
        found = search("https://itunes.apple.com", path, &length);
        if (found == NULL) return false;
        (void)radio_cover_pick_itunes((const char *)found, length, &query, COVER_PX, url, size,
                                      length_ms);
        free(found);
    }
    remember(hash, url, *length_ms);
    if (url[0] != '\0') {
        ESP_LOGI(TAG, "found on %s: %s", from, title);
    } else {
        ESP_LOGI(TAG, "no cover: %s", title);
    }
    return url[0] != '\0';
}

// A newer question has come in, and this one's answer would be thrown away.
static bool superseded(uint32_t generation)
{
    taskENTER_CRITICAL(&s_lock);
    const bool newer = s_asked_generation != generation;
    taskEXIT_CRITICAL(&s_lock);
    return newer;
}

/* One POST of a recognition, the answer into a PSRAM buffer. Where it goes
 * and how it is dressed is the library's (song_id.h). */
static uint8_t *ask_shazam(const char *body, size_t *length)
{
    *length = 0U;
    uint8_t random[16];
    esp_fill_random(random, sizeof(random));
    char url[400];
    if (song_id_request_url(random, url, sizeof(url)) == 0U) return NULL;
    uint8_t *buffer = heap_caps_malloc(LISTEN_ANSWER_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buffer == NULL) return NULL;
    const esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = COVER_HTTP_TIMEOUT_MS,
        .keep_alive_enable = false,
        .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        free(buffer);
        return NULL;
    }
    const char *name = NULL;
    const char *value = NULL;
    for (size_t i = 0U; song_id_request_header(i, &name, &value); ++i) {
        esp_http_client_set_header(client, name, value);
    }
    const int body_length = (int)strlen(body);
    esp_err_t err = esp_http_client_open(client, body_length);
    if (err == ESP_OK && esp_http_client_write(client, body, body_length) != body_length) {
        err = ESP_FAIL;
    }
    if (err == ESP_OK && esp_http_client_fetch_headers(client) < 0) err = ESP_FAIL;
    int status = 0;
    int read = 0;
    if (err == ESP_OK) {
        status = esp_http_client_get_status_code(client);
        read = esp_http_client_read_response(client, (char *)buffer, (int)LISTEN_ANSWER_MAX);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (err != ESP_OK || status != 200 || read <= 0) {
        ESP_LOGW(TAG, "Shazam: %s, HTTP %d", esp_err_to_name(err), status);
        free(buffer);
        return NULL;
    }
    *length = (size_t)read;
    return buffer;
}

static uint64_t unix_ms(void)
{
    struct timeval now;
    gettimeofday(&now, NULL);
    return (uint64_t)now.tv_sec * 1000U + (uint64_t)now.tv_usec / 1000U;
}

/* Listens to what is playing and asks Shazam what it is: five seconds, then
 * ten. Blocks for as long as that takes, and gives up the moment a newer
 * question comes in. */
/* `started_us` is when the sound sent began to be heard, which is where the
 * answer's offset into the song is from. */
static bool recognize(uint32_t generation, song_id_answer_t *heard, int64_t *started_us)
{
    song_id_signature_t *signature =
        heap_caps_malloc(song_id_signature_size(), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *bytes = heap_caps_malloc(LISTEN_SIGNATURE_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    char *body = heap_caps_malloc(LISTEN_BODY_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool found = false;
    if (signature == NULL || bytes == NULL || body == NULL) {
        ESP_LOGW(TAG, "Shazam: no room to listen");
    } else if (!song_id_capture_start(SONG_ID_CAPTURE_MAX)) {
        ESP_LOGW(TAG, "Shazam: no room for the sound");
    } else {
        song_id_signature_init(signature);
        size_t fed = 0U;
        const int64_t started = esp_timer_get_time();
        *started_us = started;
        for (size_t step = 0U; step < sizeof(k_listen_ms) / sizeof(k_listen_ms[0]) && !found;
             ++step) {
            const size_t wanted = (size_t)k_listen_ms[step] * SONG_ID_RATE_HZ / 1000U;
            const int64_t deadline =
                started + (int64_t)(k_listen_ms[step] + LISTEN_SLACK_MS) * 1000;
            // The spectrum is worked out as the sound comes, not all at the end.
            while (fed < wanted) {
                const size_t count = song_id_capture_count();
                if (count > fed) {
                    /* Half a second at a time, a tick between: seconds of sound
                     * come at once as a new station starts, and fed whole they
                     * kept core 0's idle task out for five seconds - the task
                     * watchdog fired, 2026-12-26. */
                    const size_t piece = count - fed < SONG_ID_RATE_HZ / 2U
                                             ? count - fed
                                             : SONG_ID_RATE_HZ / 2U;
                    song_id_signature_feed(signature, song_id_capture_samples() + fed, piece);
                    fed += piece;
                    if (fed < count) {
                        vTaskDelay(1);
                        continue;
                    }
                }
                if (fed >= wanted) break;
                if (superseded(generation)) goto done;
                if (esp_timer_get_time() > deadline) {
                    ESP_LOGI(TAG, "Shazam: the sound stopped coming, %u of %u samples",
                             (unsigned)fed, (unsigned)wanted);
                    goto done;
                }
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            const size_t length = song_id_signature_encode(signature, bytes, LISTEN_SIGNATURE_MAX);
            if (length == 0U ||
                song_id_request_body(bytes, length, song_id_signature_ms(signature), unix_ms(),
                                     body, LISTEN_BODY_MAX) == 0U) {
                break;
            }
            size_t answer_length = 0U;
            uint8_t *answer = ask_shazam(body, &answer_length);
            if (answer == NULL) break;
            found = song_id_read_answer((const char *)answer, answer_length, heard);
            free(answer);
            ESP_LOGI(TAG, "Shazam, %u s: %s%s%s", (unsigned)(k_listen_ms[step] / 1000U),
                     found ? heard->artist : "nothing", found ? " - " : "",
                     found ? heard->title : "");
        }
    }
done:
    song_id_capture_stop();
    free(body);
    free(bytes);
    free(signature);
    return found;
}

// The heard song's length in Apple's catalogue, by its id; 0 when not to be had.
static uint32_t apple_length_ms(const char *apple_id)
{
    char path[64];
    if (radio_cover_heard_lookup_path(apple_id, path, sizeof(path)) == 0U) return 0U;
    size_t length = 0U;
    uint32_t song_ms = 0U;
    uint8_t *found = search("https://itunes.apple.com", path, &length);
    bool known = found != NULL && radio_cover_read_length((const char *)found, length, &song_ms);
    free(found);
    if (!known) {
        // A song the default store does not sell may be in the Russian one.
        strncat(path, "&country=ru", sizeof(path) - strlen(path) - 1U);
        found = search("https://itunes.apple.com", path, &length);
        known = found != NULL && radio_cover_read_length((const char *)found, length, &song_ms);
        free(found);
    }
    return known ? song_ms : 0U;
}

/* When to listen again for a song heard `heard->offset_ms` into it, the
 * sound having started at `started_us`: by Apple's length, else by
 * `catalogue_ms`, a catalogue's that the cover was looked up in; 0 when
 * neither is known. */
static uint32_t listen_again_ms(const song_id_answer_t *heard, int64_t started_us,
                                uint32_t catalogue_ms)
{
    if (heard->offset_ms == 0U) {
        ESP_LOGI(TAG, "Shazam: no place in the song");
        return 0U;
    }
    uint32_t song_ms = apple_length_ms(heard->catalogue_id);
    const char *from = "Apple";
    if (song_ms == 0U) {
        song_ms = catalogue_ms;
        from = "the catalogue";
    }
    if (song_ms == 0U) {
        ESP_LOGI(TAG, "Shazam: no length for the song (Apple id \"%s\")", heard->catalogue_id);
        return 0U;
    }
    /* Heard past its end: the length is another version's - Никольский's
     * Музыкант, 268 s by Deezer, was heard at 302 s on 2026-12-26, and every
     * "it ends in five seconds" made the cover blink. */
    if (heard->offset_ms + LISTEN_AFTER_END_MS > song_ms) {
        ESP_LOGI(TAG, "Shazam: %u s into a song of %u s by %s: not its length",
                 (unsigned)(heard->offset_ms / 1000U), (unsigned)(song_ms / 1000U), from);
        return 0U;
    }
    const int64_t since_ms = (esp_timer_get_time() - started_us) / 1000;
    int64_t left = (int64_t)song_ms - (int64_t)heard->offset_ms - since_ms + LISTEN_AFTER_END_MS;
    if (left < (int64_t)LISTEN_AGAIN_MIN_MS) left = LISTEN_AGAIN_MIN_MS;
    if (left > (int64_t)LISTEN_AGAIN_MAX_MS) left = LISTEN_AGAIN_MAX_MS;
    ESP_LOGI(TAG, "Shazam: %u s into a song of %u s by %s, next listen in %u s",
             (unsigned)(heard->offset_ms / 1000U), (unsigned)(song_ms / 1000U), from,
             (unsigned)(left / 1000));
    return (uint32_t)left;
}

static void answer(uint32_t generation, uint8_t *bytes, size_t length, const char *heard,
                   uint32_t again_ms)
{
    uint8_t *stale = NULL;
    taskENTER_CRITICAL(&s_lock);
    stale = s_answer_bytes;
    s_answered = true;
    s_answer_generation = generation;
    s_answer_bytes = bytes;
    s_answer_length = length;
    snprintf(s_answer_heard, sizeof(s_answer_heard), "%s", heard);
    s_answer_again_ms = again_ms;
    taskEXIT_CRITICAL(&s_lock);
    free(stale);
}

/* The song that is playing, by its sound: for a line that names no song,
 * and when asked outright, what was heard becomes the line (`heard`); for a
 * line that does, only a cover it plausibly belongs to is taken. */
static void listen_for(uint32_t generation, const char *title, bool outright, int64_t asked_us,
                       char *url, size_t size, char *heard_line, size_t heard_size,
                       uint32_t *again_ms)
{
    radio_cover_query_t query;
    const bool named = !outright && radio_cover_split(title, &query);
    // A new title: until the song - or the jingle - it names is the one heard.
    while (!outright && title[0] != '\0' &&
           esp_timer_get_time() < asked_us + (int64_t)LISTEN_AFTER_TITLE_MS * 1000) {
        if (superseded(generation)) {
            ESP_LOGI(TAG, "not listening: a newer question for %s", title);
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    song_id_answer_t heard;
    ESP_LOGI(TAG, "listening for: %s", title[0] != '\0' ? title : "(no title)");
    int64_t started_us = 0;
    if (!recognize(generation, &heard, &started_us)) return;
    if (named && !radio_cover_resembles(&query, heard.artist, heard.title)) {
        ESP_LOGI(TAG, "Shazam heard another song than the line's: %s", title);
        return;
    }
    if (!radio_cover_heard_picture(heard.cover, COVER_PX, url, size)) {
        url[0] = '\0';
        ESP_LOGI(TAG, "Shazam named no picture for it");
    }
    if (named) {
        remember(hash_of(title), url, 0U);
        return;
    }
    snprintf(heard_line, heard_size, "%s - %s", heard.artist, heard.title);
    /* A song Apple does not sell comes with no picture and no id to get its
     * length by (Самоцветы, 2026-12-26), but the catalogues the station
     * titles are looked up in may have it, and Deezer gives its length. */
    uint32_t catalogue_ms = 0U;
    if (url[0] == '\0' || heard.catalogue_id[0] == '\0') {
        char other[RADIO_COVER_URL_MAX];
        if (look_up(heard_line, other, sizeof(other), &catalogue_ms) && url[0] == '\0') {
            snprintf(url, size, "%s", other);
        }
    }
    *again_ms = listen_again_ms(&heard, started_us, catalogue_ms);
}

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        uint32_t generation;
        char title[sizeof(s_asked_title)];
        char stream_url[sizeof(s_asked_url)];
        radio_cover_ask_t how;
        int64_t asked_us;
        taskENTER_CRITICAL(&s_lock);
        generation = s_asked_generation;
        memcpy(title, s_asked_title, sizeof(title));
        memcpy(stream_url, s_asked_url, sizeof(stream_url));
        how = s_asked_how;
        asked_us = s_asked_us;
        taskEXIT_CRITICAL(&s_lock);

        uint8_t *bytes = NULL;
        size_t length = 0U;
        char url[RADIO_COVER_URL_MAX] = "";
        char heard[RADIO_COVER_FETCH_HEARD_MAX] = "";
        uint32_t again_ms = 0U;
        if (how == RADIO_COVER_ASK_LISTEN) {
            listen_for(generation, title, true, asked_us, url, sizeof(url), heard, sizeof(heard),
                       &again_ms);
        } else {
            if (radio_cover_stream_image(stream_url)) {
                bytes = fetch(stream_url, COVER_IMAGE_MAX, &length);
            }
            uint32_t length_ms = 0U;
            if (bytes == NULL && !look_up(title, url, sizeof(url), &length_ms) &&
                how == RADIO_COVER_ASK_LOOK_LISTEN) {
                listen_for(generation, title, false, asked_us, url, sizeof(url), heard,
                           sizeof(heard), &again_ms);
            }
        }
        if (bytes == NULL && url[0] != '\0') bytes = fetch(url, COVER_IMAGE_MAX, &length);
        if (superseded(generation)) {
            free(bytes);
            continue;
        }
        answer(generation, bytes, length, heard, again_ms);
    }
}

bool radio_cover_fetch_request(uint32_t generation, const char *title, const char *stream_url,
                               radio_cover_ask_t how)
{
    if (s_cache == NULL) {
        s_cache = heap_caps_calloc(COVER_CACHE_SIZE, sizeof(*s_cache),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_cache == NULL) return false;
    }
    if (s_task == NULL) {
        if (xTaskCreatePinnedToCoreWithCaps(worker, "radio_cover", COVER_TASK_STACK, NULL, 2,
                                            &s_task, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) !=
            pdPASS) {
            s_task = NULL;
            ESP_LOGW(TAG, "no room for the %u-byte stack", COVER_TASK_STACK);
            return false;
        }
    }
    taskENTER_CRITICAL(&s_lock);
    s_asked_generation = generation;
    snprintf(s_asked_title, sizeof(s_asked_title), "%s", title == NULL ? "" : title);
    snprintf(s_asked_url, sizeof(s_asked_url), "%s", stream_url == NULL ? "" : stream_url);
    s_asked_how = how;
    s_asked_us = esp_timer_get_time();
    taskEXIT_CRITICAL(&s_lock);
    xTaskNotifyGive(s_task);
    return true;
}

void radio_cover_fetch_cancel(void)
{
    taskENTER_CRITICAL(&s_lock);
    ++s_asked_generation;
    taskEXIT_CRITICAL(&s_lock);
}

bool radio_cover_fetch_take(uint32_t *generation, uint8_t **bytes, size_t *length, char *heard,
                            size_t heard_size, uint32_t *again_ms)
{
    if (generation == NULL || bytes == NULL || length == NULL || heard == NULL ||
        heard_size == 0U || again_ms == NULL) {
        return false;
    }
    taskENTER_CRITICAL(&s_lock);
    const bool answered = s_answered;
    if (answered) {
        *generation = s_answer_generation;
        *bytes = s_answer_bytes;
        *length = s_answer_length;
        snprintf(heard, heard_size, "%s", s_answer_heard);
        *again_ms = s_answer_again_ms;
        s_answered = false;
        s_answer_bytes = NULL;
        s_answer_length = 0U;
    }
    taskEXIT_CRITICAL(&s_lock);
    return answered;
}
