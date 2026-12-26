#include "radio_cover_fetch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "radio_cover.h"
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

typedef struct {
    uint32_t hash;
    // The picture's URL; "" for a song neither catalogue has.
    char url[RADIO_COVER_URL_MAX];
} cache_entry_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
// The question, under the lock.
static uint32_t s_asked_generation;
static char s_asked_title[RADIO_COVER_TEXT_MAX * 2U];
static char s_asked_url[192];
// The answer, under the lock.
static bool s_answered;
static uint32_t s_answer_generation;
static uint8_t *s_answer_bytes;
static size_t s_answer_length;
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
            ESP_LOGI(TAG, "Yandex: %u tracks, first %s - %s", (unsigned)count,
                     count > 0U ? tracks[0].artist : "", count > 0U ? tracks[0].title : "");
        }
    }
    free(tracks);
    free(answer);
    return found;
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
static bool look_up(const char *title, char *url, size_t size)
{
    const uint32_t hash = hash_of(title);
    for (size_t i = 0U; i < COVER_CACHE_SIZE; ++i) {
        if (s_cache[i].hash == hash) {
            snprintf(url, size, "%s", s_cache[i].url);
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
        if (radio_cover_pick((const char *)found, length, &query, id, sizeof(id))) {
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
        (void)radio_cover_pick_itunes((const char *)found, length, &query, COVER_PX, url, size);
        free(found);
    }
    s_cache[s_cache_next].hash = hash;
    snprintf(s_cache[s_cache_next].url, sizeof(s_cache[s_cache_next].url), "%s", url);
    s_cache_next = (s_cache_next + 1U) % COVER_CACHE_SIZE;
    if (url[0] != '\0') {
        ESP_LOGI(TAG, "found on %s: %s", from, title);
    } else {
        ESP_LOGI(TAG, "no cover: %s", title);
    }
    return url[0] != '\0';
}

static void answer(uint32_t generation, uint8_t *bytes, size_t length)
{
    uint8_t *stale = NULL;
    taskENTER_CRITICAL(&s_lock);
    stale = s_answer_bytes;
    s_answered = true;
    s_answer_generation = generation;
    s_answer_bytes = bytes;
    s_answer_length = length;
    taskEXIT_CRITICAL(&s_lock);
    free(stale);
}

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        uint32_t generation;
        char title[sizeof(s_asked_title)];
        char stream_url[sizeof(s_asked_url)];
        taskENTER_CRITICAL(&s_lock);
        generation = s_asked_generation;
        memcpy(title, s_asked_title, sizeof(title));
        memcpy(stream_url, s_asked_url, sizeof(stream_url));
        taskEXIT_CRITICAL(&s_lock);

        uint8_t *bytes = NULL;
        size_t length = 0U;
        if (radio_cover_stream_image(stream_url)) {
            bytes = fetch(stream_url, COVER_IMAGE_MAX, &length);
        }
        char url[RADIO_COVER_URL_MAX];
        if (bytes == NULL && look_up(title, url, sizeof(url))) {
            bytes = fetch(url, COVER_IMAGE_MAX, &length);
        }
        answer(generation, bytes, length);
    }
}

bool radio_cover_fetch_request(uint32_t generation, const char *title, const char *stream_url)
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
    taskEXIT_CRITICAL(&s_lock);
    xTaskNotifyGive(s_task);
    return true;
}

bool radio_cover_fetch_take(uint32_t *generation, uint8_t **bytes, size_t *length)
{
    if (generation == NULL || bytes == NULL || length == NULL) return false;
    taskENTER_CRITICAL(&s_lock);
    const bool answered = s_answered;
    if (answered) {
        *generation = s_answer_generation;
        *bytes = s_answer_bytes;
        *length = s_answer_length;
        s_answered = false;
        s_answer_bytes = NULL;
        s_answer_length = 0U;
    }
    taskEXIT_CRITICAL(&s_lock);
    return answered;
}
