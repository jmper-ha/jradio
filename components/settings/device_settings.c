#include "device_settings.h"

#include "settings_csv.h"
#include "settings_nvs.h"
#include "device_timezone.h"

#ifdef ESP_PLATFORM
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool read_value(const settings_csv_snapshot_t *csv, const char *key, char *value,
                       size_t value_size)
{
    return settings_csv_snapshot_get(csv, key, value, value_size);
}

/* The volume and the brightness live in NVS (settings_nvs.h) for the
 * device's own settings file only: a test or a second instance on another
 * path keeps everything in its file. */
static bool kept_in_nvs(const device_settings_t *settings)
{
    return settings != NULL && strcmp(settings->storage_path, DEVICE_SETTINGS_PATH) == 0;
}

static bool save_value(device_settings_t *settings, const char *key, const char *value)
{
    if (settings == NULL || settings->storage_path[0] == '\0') return false;
    return settings_csv_set(settings->storage_path, key, value);
}

/* One tab-separated field out of `text` into `out`, returning where the next
 * one starts. A field that is missing altogether leaves `out` empty, which is
 * what a station with no idForFrom looks like. */
static const char *unpack_field(const char *text, char *out, size_t out_size)
{
    out[0] = '\0';
    if (text == NULL) return NULL;
    const char *tab = strchr(text, '\t');
    const size_t length = tab == NULL ? strlen(text) : (size_t)(tab - text);
    if (length < out_size) {
        memcpy(out, text, length);
        out[length] = '\0';
    }
    return tab == NULL ? NULL : tab + 1;
}

/* Copies `value`, turning into spaces everything that would break the file it
 * is about to be written into: settings.csv splits a line on its first comma,
 * and the tab is what separates the fields inside this one value. A station
 * name is the account's own text - "Хиты 90-х, лучшее" is an ordinary name. */
static void pack_field(char *out, size_t out_size, const char *value)
{
    size_t index = 0U;
    for (; value[index] != '\0' && index + 1U < out_size; ++index) {
        const char c = value[index];
        out[index] = (c == ',' || c == '\t' || c == '\r' || c == '\n') ? ' ' : c;
    }
    out[index] = '\0';
}

static bool parse_bool(const char *value, bool *result)
{
    if (strcmp(value, "0") == 0) {
        *result = false;
        return true;
    }
    if (strcmp(value, "1") == 0) {
        *result = true;
        return true;
    }
    return false;
}

/* The provider's name in settings.csv, and back. Names rather than numbers in
 * the file, so a line in it can be read by a person and so the order of the
 * enum is free to change. An unknown name is "off": the safe reading of a
 * word the firmware does not have is to fetch nothing. */
static const char *weather_provider_text(device_weather_provider_t provider)
{
    switch (provider) {
    case DEVICE_WEATHER_OPEN_METEO: return "open_meteo";
    case DEVICE_WEATHER_WTTR: return "wttr";
    case DEVICE_WEATHER_OPENWEATHERMAP: return "openweathermap";
    case DEVICE_WEATHER_OFF: break;
    }
    return "off";
}

static device_weather_provider_t weather_provider_from_text(const char *text)
{
    for (device_weather_provider_t provider = DEVICE_WEATHER_OPEN_METEO;
         provider <= DEVICE_WEATHER_OPENWEATHERMAP; ++provider) {
        if (strcmp(text, weather_provider_text(provider)) == 0) return provider;
    }
    return DEVICE_WEATHER_OFF;
}

const unsigned short device_screensaver_seconds_choices[DEVICE_SCREENSAVER_SECONDS_CHOICES] = {
    15, 30, 60, 120, 300, 600,
};

bool device_settings_screensaver_seconds_valid(unsigned int seconds)
{
    for (size_t index = 0; index < DEVICE_SCREENSAVER_SECONDS_CHOICES; ++index) {
        if (device_screensaver_seconds_choices[index] == seconds) return true;
    }
    return false;
}

/* Same rules as the weather's name: words in the file, unknown reads as off. */
static const char *screensaver_text(device_screensaver_t mode)
{
    switch (mode) {
    case DEVICE_SCREENSAVER_DIM: return "dim";
    case DEVICE_SCREENSAVER_BLANK: return "blank";
    case DEVICE_SCREENSAVER_CLOCK: return "clock";
    case DEVICE_SCREENSAVER_CLOCK_STILL: return "clock_still";
    case DEVICE_SCREENSAVER_WEATHER: return "weather";
    case DEVICE_SCREENSAVER_OFF: break;
    }
    return "off";
}

static device_screensaver_t screensaver_from_text(const char *text)
{
    for (device_screensaver_t mode = DEVICE_SCREENSAVER_DIM; mode <= DEVICE_SCREENSAVER_WEATHER;
         ++mode) {
        if (strcmp(text, screensaver_text(mode)) == 0) return mode;
    }
    return DEVICE_SCREENSAVER_OFF;
}

bool device_settings_coordinate_valid(const char *text, int limit)
{
    if (text == NULL || limit <= 0) return false;
    const char *cursor = text;
    if (*cursor == '-' || *cursor == '+') ++cursor;
    size_t digits = 0U;
    while (*cursor >= '0' && *cursor <= '9') {
        ++cursor;
        ++digits;
    }
    if (digits == 0U || digits > 3U) return false;
    if (*cursor == '.') {
        ++cursor;
        size_t decimals = 0U;
        while (*cursor >= '0' && *cursor <= '9') {
            ++cursor;
            ++decimals;
        }
        /* Six places is a tenth of a metre; more is not a location anybody
         * typed, and the buffer is sized for six. No bare point either. */
        if (decimals == 0U || decimals > 6U) return false;
    }
    if (*cursor != '\0') return false;
    if (strlen(text) >= DEVICE_COORDINATE_MAX) return false;
    /* Range, on the parsed value: "90.5" has the right shape and is still
     * off the globe. strtod is exact enough here - the question is whether
     * the number is inside a bound, not what its sixth decimal is. */
    const double value = strtod(text, NULL);
    return value >= -(double)limit && value <= (double)limit;
}

static bool device_settings_fm_frequency_valid(unsigned long khz)
{
    return khz >= 87000UL && khz <= 108000UL;
}

/* The standard theme's eight, pinned in ui_theme.c as well - this layer knows
 * nothing of the screen, and test_device_settings and test_ui_theme hold the
 * two copies to the same numbers. */
const uint32_t device_theme_default_colors[DEVICE_THEME_COLORS] = {
    0x101820, 0xFFFFFF, 0xB0BEC5, 0xB0BEC5, 0x78909C, 0xF2A33C, 0x000000, 0xF2A33C,
};

// The minimal style's seven, pinned in ui_theme.c as well, for the same reason.
const uint32_t device_min_theme_default_colors[DEVICE_MIN_THEME_COLORS] = {
    0x0B0B0C, 0xF2F2EF, 0xD8D8D4, 0xB8B8B4, 0x9A9A96, 0xFFB347, 0x6A6A66,
};

/* A line written before the spectrum had a colour of its own: its cells keep
 * the standard grey they were drawn in. */
#define MIN_THEME_COLORS_BEFORE_SPECTRUM 6U

/* The colours a line written before the screensaver's ground was one of them
 * holds: the rest keep the defaults, which is the black it had then. */
#define THEME_COLORS_BEFORE_SAVER 6U
/* And before the lit source had its own: it takes the line's accent, which
 * is what it was drawn in, not the standard one. */
#define THEME_COLORS_BEFORE_SOURCE 7U
#define THEME_COLOR_ACCENT 5U
#define THEME_COLOR_SOURCE 7U

bool device_settings_parse_color(const char *text, uint32_t *rgb)
{
    if (text == NULL || rgb == NULL) return false;
    if (text[0] == '#') ++text;
    uint32_t value = 0U;
    size_t length = 0U;
    for (; text[length] != '\0'; ++length) {
        const char c = text[length];
        int digit = -1;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        if (digit < 0 || length >= 6U) return false;
        value = (value << 4) | (uint32_t)digit;
    }
    if (length != 6U) return false;
    *rgb = value;
    return true;
}

/* "101820 FFFFFF ..." - spaces, since a value may not hold the comma that
 * ends a key. Up to `max` colours into `out`, their number into `count`;
 * false for anything that is not a colour, or one too many. */
static bool color_list_from_text(const char *text, uint32_t *out, size_t max, size_t *count)
{
    const char *cursor = text;
    *count = 0U;
    for (;;) {
        while (*cursor == ' ') ++cursor;
        if (*cursor == '\0') return true;
        if (*count == max) return false;
        char word[8];
        size_t length = 0U;
        while (cursor[length] != '\0' && cursor[length] != ' ') ++length;
        if (length >= sizeof(word)) return false;
        memcpy(word, cursor, length);
        word[length] = '\0';
        if (!device_settings_parse_color(word, &out[*count])) return false;
        ++*count;
        cursor += length;
    }
}

static void color_list_to_text(const uint32_t *colors, size_t count, char *text, size_t size)
{
    size_t used = 0U;
    for (size_t index = 0U; index < count && used < size; ++index) {
        used += (size_t)snprintf(text + used, size - used, index == 0U ? "%06X" : " %06X",
                                 (unsigned)colors[index]);
    }
}

/* All or none: a line with one bad colour leaves the defaults, not a theme
 * with a hole in it. Six is all from a build before the screensaver had a
 * colour, seven from one before the lit source had, and both keep the theme
 * someone made then. */
static bool theme_colors_from_text(const char *text, uint32_t colors[DEVICE_THEME_COLORS])
{
    uint32_t parsed[DEVICE_THEME_COLORS];
    memcpy(parsed, device_theme_default_colors, sizeof(parsed));
    size_t count = 0U;
    if (!color_list_from_text(text, parsed, DEVICE_THEME_COLORS, &count)) return false;
    if (count != DEVICE_THEME_COLORS && count != THEME_COLORS_BEFORE_SOURCE &&
        count != THEME_COLORS_BEFORE_SAVER) {
        return false;
    }
    if (count < DEVICE_THEME_COLORS) parsed[THEME_COLOR_SOURCE] = parsed[THEME_COLOR_ACCENT];
    memcpy(colors, parsed, sizeof(parsed));
    return true;
}

bool device_settings_init_at(device_settings_t *settings, const char *path)
{
    if (settings == NULL || path == NULL || path[0] == '\0' ||
        strlen(path) >= sizeof(settings->storage_path)) return false;
    *settings = (device_settings_t){
        .language = DEVICE_LANGUAGE_RU,
        .home_screen = DEVICE_HOME_SCREEN_TEXT,
        .volume = DEVICE_VOLUME_DEFAULT,
        .brightness = DEVICE_BRIGHTNESS_DEFAULT,
        .ws2812_enabled = true,
        .ws2812_brightness = 40,
        .volume_step = DEVICE_VOLUME_STEP_DEFAULT,
        .tone_bass = 0,
        .tone_treble = 0,
        .loudness = DEVICE_LOUDNESS_OFF,
        .loudness_treble = false,
        .level_normalize = false,
        .spdif_output = false,
        .soft_start = true,
        .radio_covers = false,
        .song_id = DEVICE_SONG_ID_OFF,
        .fm_gain = 0,
        .balance = 0,
        .screensaver_seconds = DEVICE_SCREENSAVER_SECONDS_DEFAULT,
        .screensaver_brightness = DEVICE_SCREENSAVER_BRIGHTNESS_DEFAULT,
        .yandex_music = true,
        .dlna = true,
        .alarm = {.enabled = false,
                  .hour = DEVICE_ALARM_HOUR_DEFAULT,
                  .minute = DEVICE_ALARM_MINUTE_DEFAULT,
                  .days = ALARM_DAYS_ALL,
                  .station = DEVICE_ALARM_STATION_DEFAULT,
                  .volume = DEVICE_ALARM_VOLUME_DEFAULT,
                  .source = ALARM_SOURCE_RADIO,
                  .fm_station = DEVICE_ALARM_FM_STATION_DEFAULT},
        .alarm_off = {.enabled = false,
                      .hour = DEVICE_ALARM_OFF_HOUR_DEFAULT,
                      .minute = DEVICE_ALARM_OFF_MINUTE_DEFAULT,
                      .days = ALARM_DAYS_ALL},
    };
    memcpy(settings->storage_path, path, strlen(path) + 1U);
    memcpy(settings->theme_colors, device_theme_default_colors,
           sizeof(settings->theme_colors));
    memcpy(settings->min_theme_colors, device_min_theme_default_colors,
           sizeof(settings->min_theme_colors));
    memcpy(settings->timezone, DEVICE_TIMEZONE_DEFAULT_ID,
           sizeof(DEVICE_TIMEZONE_DEFAULT_ID));
    memcpy(settings->ntp_server, DEVICE_NTP_SERVER_DEFAULT,
           sizeof(DEVICE_NTP_SERVER_DEFAULT));
    settings->weather_service = DEVICE_WEATHER_OPEN_METEO;
    memcpy(settings->weather_latitude, DEVICE_WEATHER_LATITUDE_DEFAULT,
           sizeof(DEVICE_WEATHER_LATITUDE_DEFAULT));
    memcpy(settings->weather_longitude, DEVICE_WEATHER_LONGITUDE_DEFAULT,
           sizeof(DEVICE_WEATHER_LONGITUDE_DEFAULT));

    /* One read of the file for every key below - see settings_csv.h. */
    settings_csv_snapshot_t csv;
    settings_csv_snapshot_load(&csv, path);
    char value[32];
    if (read_value(&csv, "language", value, sizeof(value))) {
        if (strcmp(value, "en") == 0) settings->language = DEVICE_LANGUAGE_EN;
        else if (strcmp(value, "ru") != 0) settings->language = DEVICE_LANGUAGE_RU;
    }
    if (read_value(&csv, "home_screen", value, sizeof(value))) {
        if (strcmp(value, "feed") == 0) settings->home_screen = DEVICE_HOME_SCREEN_FEED;
        else if (strcmp(value, "text") != 0) settings->home_screen = DEVICE_HOME_SCREEN_TEXT;
    }
    if (read_value(&csv, "feed_reverse", value, sizeof(value))) {
        (void)parse_bool(value, &settings->feed_reverse);
    }
    if (read_value(&csv, "power_restore", value, sizeof(value))) {
        // "1" is SmartStart, as it was stored when that was all there was.
        bool smart = false;
        if (strcmp(value, "sleep") == 0) settings->power_restore = DEVICE_POWER_RESTORE_SLEEP;
        else if (parse_bool(value, &smart) && smart) {
            settings->power_restore = DEVICE_POWER_RESTORE_SMART;
        }
    }
    if (read_value(&csv, "scroll", value, sizeof(value))) {
        if (strcmp(value, "left") == 0) settings->scroll = DEVICE_SCROLL_LEFT;
        else if (strcmp(value, "bounce") != 0) settings->scroll = DEVICE_SCROLL_BOUNCE;
    }
    if (read_value(&csv, "buffer_view", value, sizeof(value))) {
        if (strcmp(value, "graph") == 0) settings->buffer_view = DEVICE_BUFFER_VIEW_GRAPH;
        else if (strcmp(value, "text") != 0) settings->buffer_view = DEVICE_BUFFER_VIEW_TEXT;
    }
    if (read_value(&csv, "files_end", value, sizeof(value))) {
        if (strcmp(value, "repeat") == 0) settings->files_end = DEVICE_FILES_END_REPEAT;
        else if (strcmp(value, "next_folder") == 0) {
            settings->files_end = DEVICE_FILES_END_NEXT_FOLDER;
        }
    }
    /* A zone this build does not have leaves the default standing rather than
     * an empty string: an unset TZ is UTC, and a clock three hours out with no
     * explanation is worse than one that ignored a line in a file. */
    char zone[DEVICE_TIMEZONE_ID_MAX];
    if (settings_csv_snapshot_get(&csv, "timezone", zone, sizeof(zone)) &&
        device_timezone_find(zone) != NULL) {
        memcpy(settings->timezone, zone, strlen(zone) + 1U);
    }
    char server[DEVICE_NTP_SERVER_MAX];
    if (settings_csv_snapshot_get(&csv, "ntp_server", server, sizeof(server)) && server[0] != '\0') {
        memcpy(settings->ntp_server, server, strlen(server) + 1U);
    }
    /* "-" stands for the built-in name, as it does for no speaker: the file
     * cannot hold an empty value. */
    if (settings_csv_snapshot_get(&csv, "device_name", settings->device_name,
                         sizeof(settings->device_name)) &&
        strcmp(settings->device_name, "-") == 0) {
        settings->device_name[0] = '\0';
    }
    if (read_value(&csv, "weather", value, sizeof(value))) {
        settings->weather_provider = weather_provider_from_text(value);
    }
    /* Written beside the provider whenever a service is chosen, so it is
     * only ever a service; a file from before it existed has none, and the
     * provider itself is the best guess when that one is on. */
    if (read_value(&csv, "weather_service", value, sizeof(value)) &&
        weather_provider_from_text(value) != DEVICE_WEATHER_OFF) {
        settings->weather_service = weather_provider_from_text(value);
    } else if (settings->weather_provider != DEVICE_WEATHER_OFF) {
        settings->weather_service = settings->weather_provider;
    }
    /* A coordinate that would not pass the setter leaves the default in
     * place, for the same reason a bad zone does: the alternative is a URL
     * with half a number in it, which the service answers with an error the
     * panel has no way to show. */
    char coordinate[DEVICE_COORDINATE_MAX];
    if (settings_csv_snapshot_get(&csv, "weather_latitude", coordinate, sizeof(coordinate)) &&
        device_settings_coordinate_valid(coordinate, 90)) {
        memcpy(settings->weather_latitude, coordinate, strlen(coordinate) + 1U);
    }
    if (settings_csv_snapshot_get(&csv, "weather_longitude", coordinate, sizeof(coordinate)) &&
        device_settings_coordinate_valid(coordinate, 180)) {
        memcpy(settings->weather_longitude, coordinate, strlen(coordinate) + 1U);
    }
    if (read_value(&csv, "display_flip_vertical", value, sizeof(value))) {
        (void)parse_bool(value, &settings->flip_vertical);
    }
    if (read_value(&csv, "display_flip_horizontal", value, sizeof(value))) {
        (void)parse_bool(value, &settings->flip_horizontal);
    }
    if (read_value(&csv, "display_invert_colors", value, sizeof(value))) {
        (void)parse_bool(value, &settings->invert_colors);
    }
    if (read_value(&csv, "autoplay", value, sizeof(value))) {
        (void)parse_bool(value, &settings->autoplay);
    }
    if (read_value(&csv, "yandex_music", value, sizeof(value))) {
        (void)parse_bool(value, &settings->yandex_music);
    }
    if (read_value(&csv, "dlna", value, sizeof(value))) {
        (void)parse_bool(value, &settings->dlna);
    }
    if (read_value(&csv, "bt_output", value, sizeof(value))) {
        (void)parse_bool(value, &settings->bt_output);
    }
    /* "-" stands for none: settings.csv has no empty values. */
    if (settings_csv_snapshot_get(&csv, "bt_speaker", settings->bt_speaker, sizeof(settings->bt_speaker)) &&
        strcmp(settings->bt_speaker, "-") == 0) {
        settings->bt_speaker[0] = '\0';
    }
    (void)settings_csv_snapshot_get(&csv, "bt_speakers", settings->bt_speakers, sizeof(settings->bt_speakers));
    if (strcmp(settings->bt_speakers, "-") == 0) settings->bt_speakers[0] = '\0';
    if (settings_csv_snapshot_get(&csv, "bt_speaker_name", settings->bt_speaker_name,
                         sizeof(settings->bt_speaker_name)) &&
        strcmp(settings->bt_speaker_name, "-") == 0) {
        settings->bt_speaker_name[0] = '\0';
    }
    if (read_value(&csv, "volume", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        /* A corrupt line leaves the default rather than silencing the device
         * or blasting it. */
        if (end != NULL && *end == '\0' && parsed >= 0 && parsed <= 100) {
            settings->volume = (unsigned char)parsed;
        }
    }
    /* NVS, where the volume has been kept since 2026-10-09, over the file:
     * the file's line is what an older firmware left, or a restore wrote. */
    uint8_t stored_volume = 0U;
    if (kept_in_nvs(settings) && settings_nvs_get_u8("volume", &stored_volume) &&
        stored_volume <= 100U) {
        settings->volume = stored_volume;
    }
    if (read_value(&csv, "brightness", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        /* A corrupt line leaves the default rather than blacking out the
         * screen - which would also hide the settings screen that fixes it. */
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= 100) {
            settings->brightness = (unsigned char)parsed;
        }
    }
    uint8_t stored_brightness = 0U;
    if (kept_in_nvs(settings) && settings_nvs_get_u8("brightness", &stored_brightness) &&
        stored_brightness > 0U && stored_brightness <= 100U) {
        settings->brightness = stored_brightness;
    }
    if (read_value(&csv, "ws2812_enabled", value, sizeof(value))) {
        (void)parse_bool(value, &settings->ws2812_enabled);
    }
    if (read_value(&csv, "ws2812_brightness", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= 1 && parsed <= 100) {
            settings->ws2812_brightness = (unsigned char)parsed;
        }
    }
    if (read_value(&csv, "volume_step", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= DEVICE_VOLUME_STEP_MIN &&
            parsed <= DEVICE_VOLUME_STEP_MAX) {
            settings->volume_step = (unsigned char)parsed;
        }
    }
    if (read_value(&csv, "tone_bass", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= DEVICE_TONE_DB_MIN &&
            parsed <= DEVICE_TONE_DB_MAX) {
            settings->tone_bass = (signed char)parsed;
        }
    }
    if (read_value(&csv, "tone_treble", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= DEVICE_TONE_DB_MIN &&
            parsed <= DEVICE_TONE_DB_MAX) {
            settings->tone_treble = (signed char)parsed;
        }
    }
    if (read_value(&csv, "loudness", value, sizeof(value))) {
        static const char *const k_loudness[] = {"off", "weak", "medium", "strong"};
        for (unsigned int index = 0U; index < sizeof(k_loudness) / sizeof(k_loudness[0]);
             ++index) {
            if (strcmp(value, k_loudness[index]) == 0) settings->loudness = (unsigned char)index;
        }
    }
    if (read_value(&csv, "loudness_treble", value, sizeof(value))) {
        (void)parse_bool(value, &settings->loudness_treble);
    }
    if (read_value(&csv, "level_normalize", value, sizeof(value))) {
        (void)parse_bool(value, &settings->level_normalize);
    }
    if (read_value(&csv, "spdif_output", value, sizeof(value))) {
        (void)parse_bool(value, &settings->spdif_output);
    }
    if (read_value(&csv, "soft_start", value, sizeof(value))) {
        (void)parse_bool(value, &settings->soft_start);
    }
    if (read_value(&csv, "radio_covers", value, sizeof(value))) {
        (void)parse_bool(value, &settings->radio_covers);
    }
    if (read_value(&csv, "song_id", value, sizeof(value))) {
        // "1" is what the first build wrote, a switch that meant all the time.
        settings->song_id = strcmp(value, "always") == 0 || strcmp(value, "1") == 0
                                ? DEVICE_SONG_ID_ALWAYS
                            : strcmp(value, "remote") == 0 ? DEVICE_SONG_ID_REMOTE
                                                           : DEVICE_SONG_ID_OFF;
    }
    if (read_value(&csv, "auto_brightness", value, sizeof(value))) {
        (void)parse_bool(value, &settings->auto_brightness);
    }
    if (read_value(&csv, "fm_gain", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && end != value && *end == '\0' && parsed >= DEVICE_FM_GAIN_DB_MIN &&
            parsed <= DEVICE_FM_GAIN_DB_MAX) {
            settings->fm_gain = (signed char)parsed;
        }
    }
    if (read_value(&csv, "balance", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && end != value && *end == '\0' && parsed >= DEVICE_BALANCE_MIN &&
            parsed <= DEVICE_BALANCE_MAX) {
            settings->balance = (signed char)parsed;
        }
    }
    if (read_value(&csv, "screensaver", value, sizeof(value))) {
        settings->screensaver = screensaver_from_text(value);
    }
    if (read_value(&csv, "theme", value, sizeof(value))) {
        if (strcmp(value, "contrast") == 0) settings->theme = DEVICE_THEME_CONTRAST;
        else if (strcmp(value, "custom") == 0) settings->theme = DEVICE_THEME_CUSTOM;
    }
    {
        char colors[64];
        if (read_value(&csv, "theme_custom", colors, sizeof(colors))) {
            (void)theme_colors_from_text(colors, settings->theme_colors);
        }
    }
    if (read_value(&csv, "min_theme", value, sizeof(value)) && strcmp(value, "custom") == 0) {
        settings->min_theme = DEVICE_THEME_CUSTOM;
    }
    {
        char colors[64];
        uint32_t parsed[DEVICE_MIN_THEME_COLORS];
        size_t count = 0U;
        // All of them or the defaults, so a theme never has a hole in it.
        if (read_value(&csv, "min_theme_custom", colors, sizeof(colors)) &&
            color_list_from_text(colors, parsed, DEVICE_MIN_THEME_COLORS, &count) &&
            (count == DEVICE_MIN_THEME_COLORS || count == MIN_THEME_COLORS_BEFORE_SPECTRUM)) {
            if (count < DEVICE_MIN_THEME_COLORS) {
                parsed[count] = device_min_theme_default_colors[count];
            }
            memcpy(settings->min_theme_colors, parsed, sizeof(parsed));
        }
    }
    if (read_value(&csv, "style", value, sizeof(value)) && strcmp(value, "minimal") == 0) {
        settings->style = DEVICE_STYLE_MINIMAL;
    }
    /* Either number off its list or range leaves the default, like the
     * brightness above: a hand-edited "0" here would be a panel that never
     * comes back on, and nothing on a dark panel can fix it. */
    if (read_value(&csv, "screensaver_seconds", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            device_settings_screensaver_seconds_valid((unsigned int)parsed)) {
            settings->screensaver_seconds = (unsigned short)parsed;
        }
    }
    // Anything but "idle" is the old behaviour, which a missing key is too.
    if (read_value(&csv, "screensaver_when", value, sizeof(value))) {
        settings->screensaver_when =
            strcmp(value, "idle") == 0 ? DEVICE_SCREENSAVER_WHEN_IDLE : DEVICE_SCREENSAVER_ALWAYS;
    }
    // Anything but "pause" is deep sleep, which is what a card from before it does.
    if (read_value(&csv, "timer_off", value, sizeof(value))) {
        settings->timer_off =
            strcmp(value, "pause") == 0 ? DEVICE_TIMER_OFF_PAUSE : DEVICE_TIMER_OFF_SLEEP;
    }
    if (read_value(&csv, "screensaver_brightness", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= 100) {
            settings->screensaver_brightness = (unsigned char)parsed;
        }
    }
    if (read_value(&csv, "alarm_enabled", value, sizeof(value))) {
        (void)parse_bool(value, &settings->alarm.enabled);
    }
    if (read_value(&csv, "alarm_time", value, sizeof(value))) {
        uint8_t hour = 0U;
        uint8_t minute = 0U;
        if (alarm_time_parse(value, &hour, &minute)) {
            settings->alarm.hour = hour;
            settings->alarm.minute = minute;
        }
    }
    /* Anything outside the seven bits - and zero with it - leaves every day
     * standing, which is the one reading of a damaged mask that still rings. */
    if (read_value(&csv, "alarm_days", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= (long)ALARM_DAYS_ALL) {
            settings->alarm.days = (uint8_t)parsed;
        }
    }
    if (read_value(&csv, "alarm_station", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= 0 &&
            parsed <= (long)DEVICE_ALARM_STATION_MAX) {
            settings->alarm.station = (uint8_t)parsed;
        }
    }
    if (read_value(&csv, "alarm_volume", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= 0 && parsed <= 100) {
            settings->alarm.volume = (unsigned char)parsed;
        }
    }
    // Anything but "fm" or "last" is the radio, which every board has.
    if (read_value(&csv, "alarm_source", value, sizeof(value))) {
        settings->alarm.source = strcmp(value, "fm") == 0     ? (uint8_t)ALARM_SOURCE_FM
                                 : strcmp(value, "last") == 0 ? (uint8_t)ALARM_SOURCE_LAST
                                                              : (uint8_t)ALARM_SOURCE_RADIO;
    }
    if (read_value(&csv, "alarm_fm_station", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= 0 &&
            parsed <= (long)DEVICE_ALARM_FM_STATION_MAX) {
            settings->alarm.fm_station = (uint8_t)parsed;
        }
    }
    /* The switch-off alarm, and the switch-off it replaced: that one had a
     * switch and a time of its own and the alarm's days. Read here, moved
     * over after the file is closed - only when the new keys are not there
     * yet, so it happens once. */
    bool old_stop_seen = false;
    bool old_stop_enabled = false;
    uint8_t old_stop_hour = DEVICE_ALARM_OFF_HOUR_DEFAULT;
    uint8_t old_stop_minute = DEVICE_ALARM_OFF_MINUTE_DEFAULT;
    const bool off_seen = read_value(&csv, "alarm_off_enabled", value, sizeof(value));
    if (off_seen) (void)parse_bool(value, &settings->alarm_off.enabled);
    if (read_value(&csv, "alarm_off_time", value, sizeof(value))) {
        uint8_t hour = 0U;
        uint8_t minute = 0U;
        if (alarm_time_parse(value, &hour, &minute)) {
            settings->alarm_off.hour = hour;
            settings->alarm_off.minute = minute;
        }
    }
    if (read_value(&csv, "alarm_off_days", value, sizeof(value))) {
        char *end = NULL;
        const long parsed = strtol(value, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= (long)ALARM_DAYS_ALL) {
            settings->alarm_off.days = (uint8_t)parsed;
        }
    }
    if (!off_seen && read_value(&csv, "alarm_stop_enabled", value, sizeof(value))) {
        old_stop_seen = parse_bool(value, &old_stop_enabled);
        if (read_value(&csv, "alarm_stop_time", value, sizeof(value))) {
            (void)alarm_time_parse(value, &old_stop_hour, &old_stop_minute);
        }
    }
    if (read_value(&csv, "fm_frequency", value, sizeof(value))) {
        char *end = NULL;
        const unsigned long parsed = strtoul(value, &end, 10);
        if (end != NULL && *end == '\0' && device_settings_fm_frequency_valid(parsed)) {
            settings->fm_frequency_khz = parsed;
        }
    }
    if (read_value(&csv, "last_source", value, sizeof(value))) {
        if (strcmp(value, "internet_radio") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_INTERNET_RADIO;
        } else if (strcmp(value, "usb") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_USB;
        } else if (strcmp(value, "sd") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_SD;
        } else if (strcmp(value, "yandex") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_YANDEX;
        } else if (strcmp(value, "dlna") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_DLNA;
        } else if (strcmp(value, "bluetooth") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_BLUETOOTH;
        } else if (strcmp(value, "fm") == 0) {
            settings->last_source = DEVICE_LAST_SOURCE_FM;
        }
    }
    /* Read into its own buffer: a path is far longer than the little `value`
     * the other keys share. */
    /* The key on disk is still "last_file": the field was renamed when the
     * SD card joined the USB drive, and settings.csv on devices in the field
     * was not. */
    (void)settings_csv_snapshot_get(&csv, "last_usb_file", settings->last_file,
                           sizeof(settings->last_file));
    /* One key holding the three, tab-separated - the shape stations.csv uses
     * for the same reason. Three keys would have needed three writes for one
     * identity, and two of them can legitimately be empty, which is a value
     * settings.csv refuses. */
    char yandex[DEVICE_LAST_YANDEX_PACKED_MAX];
    if (settings_csv_snapshot_get(&csv, "last_yandex", yandex, sizeof(yandex))) {
        const char *cursor = yandex;
        cursor = unpack_field(cursor, settings->last_yandex_id,
                              sizeof(settings->last_yandex_id));
        cursor = unpack_field(cursor, settings->last_yandex_name,
                              sizeof(settings->last_yandex_name));
        (void)unpack_field(cursor, settings->last_yandex_from,
                           sizeof(settings->last_yandex_from));
    }
    /* The same shape, and for the same reason: one place on one server, so one
     * value. The heading beside it is its own key - see the header. */
    char dlna[DEVICE_LAST_DLNA_PACKED_MAX];
    if (settings_csv_snapshot_get(&csv, "last_dlna", dlna, sizeof(dlna))) {
        const char *cursor = dlna;
        cursor = unpack_field(cursor, settings->last_dlna_server,
                              sizeof(settings->last_dlna_server));
        cursor = unpack_field(cursor, settings->last_dlna_container,
                              sizeof(settings->last_dlna_container));
        (void)unpack_field(cursor, settings->last_dlna_track,
                           sizeof(settings->last_dlna_track));
    }
    (void)settings_csv_snapshot_get(&csv, "last_dlna_title", settings->last_dlna_title,
                           sizeof(settings->last_dlna_title));
    settings_csv_snapshot_free(&csv);
    if (old_stop_seen) {
        /* The old switch-off went with the alarm's days, so the new alarm
         * starts on them; written out now, so this is the last load that
         * looks at the old keys. A failed write is tried again next boot. */
        const alarm_off_t moved = {.enabled = old_stop_enabled,
                                   .hour = old_stop_hour,
                                   .minute = old_stop_minute,
                                   .days = settings->alarm.days};
        settings->alarm_off = moved;
        char text[6];
        alarm_time_format(text, sizeof(text), moved.hour, moved.minute);
        (void)save_value(settings, "alarm_off_time", text);
        snprintf(text, sizeof(text), "%u", (unsigned int)moved.days);
        (void)save_value(settings, "alarm_off_days", text);
        // Last, since it is the key whose presence says the move is done.
        (void)save_value(settings, "alarm_off_enabled", moved.enabled ? "1" : "0");
    }
    /* A file from before the rule, or edited by hand, may pair the two; the
     * clock is what the weather screen is without its weather. Left in the
     * file, so a weather service turned on again from a backup finds it. */
    if (settings->screensaver == DEVICE_SCREENSAVER_WEATHER &&
        settings->weather_provider == DEVICE_WEATHER_OFF) {
        settings->screensaver = DEVICE_SCREENSAVER_CLOCK;
    }
    return true;
}

bool device_settings_init(device_settings_t *settings)
{
    return device_settings_init_at(settings, DEVICE_SETTINGS_PATH);
}

bool device_settings_set_language(device_settings_t *settings, device_language_t language)
{
    if (settings == NULL || language > DEVICE_LANGUAGE_EN) return false;
    if (!save_value(settings, "language", language == DEVICE_LANGUAGE_EN ? "en" : "ru")) return false;
    settings->language = language;
    return true;
}

bool device_settings_set_home_screen(device_settings_t *settings,
                                     device_home_screen_t home_screen)
{
    if (settings == NULL || home_screen > DEVICE_HOME_SCREEN_FEED) return false;
    if (!save_value(settings, "home_screen",
                    home_screen == DEVICE_HOME_SCREEN_FEED ? "feed" : "text")) return false;
    settings->home_screen = home_screen;
    return true;
}

bool device_settings_set_feed_reverse(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->feed_reverse == enabled) return true;
    if (!save_value(settings, "feed_reverse", enabled ? "1" : "0")) return false;
    settings->feed_reverse = enabled;
    return true;
}

bool device_settings_set_power_restore(device_settings_t *settings,
                                       device_power_restore_t power_restore)
{
    if (settings == NULL || power_restore > DEVICE_POWER_RESTORE_SLEEP) return false;
    if (settings->power_restore == power_restore) return true;
    static const char *const k_names[] = {"0", "1", "sleep"};
    if (!save_value(settings, "power_restore", k_names[power_restore])) return false;
    settings->power_restore = power_restore;
    return true;
}

bool device_settings_set_scroll(device_settings_t *settings, device_scroll_t scroll)
{
    if (settings == NULL || scroll > DEVICE_SCROLL_LEFT) return false;
    if (!save_value(settings, "scroll",
                    scroll == DEVICE_SCROLL_LEFT ? "left" : "bounce")) return false;
    settings->scroll = scroll;
    return true;
}

bool device_settings_set_buffer_view(device_settings_t *settings,
                                     device_buffer_view_t buffer_view)
{
    if (settings == NULL || buffer_view > DEVICE_BUFFER_VIEW_GRAPH) return false;
    if (!save_value(settings, "buffer_view",
                    buffer_view == DEVICE_BUFFER_VIEW_GRAPH ? "graph" : "text")) {
        return false;
    }
    settings->buffer_view = buffer_view;
    return true;
}

const char *device_settings_files_end_name(device_files_end_t files_end)
{
    switch (files_end) {
    case DEVICE_FILES_END_REPEAT: return "repeat";
    case DEVICE_FILES_END_NEXT_FOLDER: return "next_folder";
    case DEVICE_FILES_END_STOP:
    default: return "stop";
    }
}

bool device_settings_set_files_end(device_settings_t *settings, device_files_end_t files_end)
{
    if (settings == NULL || files_end > DEVICE_FILES_END_NEXT_FOLDER) return false;
    if (!save_value(settings, "files_end", device_settings_files_end_name(files_end))) {
        return false;
    }
    settings->files_end = files_end;
    return true;
}

bool device_settings_set_flip_vertical(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "display_flip_vertical", enabled ? "1" : "0")) return false;
    settings->flip_vertical = enabled;
    return true;
}

bool device_settings_set_flip_horizontal(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "display_flip_horizontal", enabled ? "1" : "0")) return false;
    settings->flip_horizontal = enabled;
    return true;
}

bool device_settings_set_invert_colors(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "display_invert_colors", enabled ? "1" : "0")) return false;
    settings->invert_colors = enabled;
    return true;
}

bool device_settings_set_invert_colors_value(device_settings_t *settings, int value)
{
    return value == 0 || value == 1 ? device_settings_set_invert_colors(settings, value != 0) : false;
}

bool device_settings_set_flip_vertical_value(device_settings_t *settings, int value)
{
    return value == 0 || value == 1 ? device_settings_set_flip_vertical(settings, value != 0) : false;
}

bool device_settings_set_flip_horizontal_value(device_settings_t *settings, int value)
{
    return value == 0 || value == 1 ? device_settings_set_flip_horizontal(settings, value != 0) : false;
}

bool device_settings_set_autoplay(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "autoplay", enabled ? "1" : "0")) return false;
    settings->autoplay = enabled;
    return true;
}

bool device_settings_set_yandex_music(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "yandex_music", enabled ? "1" : "0")) return false;
    settings->yandex_music = enabled;
    return true;
}

bool device_settings_set_dlna(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "dlna", enabled ? "1" : "0")) return false;
    settings->dlna = enabled;
    return true;
}

bool device_settings_set_bt_output(device_settings_t *settings, bool enabled)
{
    if (!save_value(settings, "bt_output", enabled ? "1" : "0")) return false;
    settings->bt_output = enabled;
    return true;
}

bool device_settings_bt_speaker_at(const device_settings_t *settings, size_t index,
                                   device_bt_speaker_t *out)
{
    if (settings == NULL || out == NULL) return false;
    const char *cursor = settings->bt_speakers;
    for (size_t i = 0; *cursor != '\0'; ++i) {
        const char *end = strchr(cursor, '|');
        const size_t entry = end != NULL ? (size_t)(end - cursor) : strlen(cursor);
        if (i == index) {
            const char *tab = memchr(cursor, '\t', entry);
            const size_t address = tab != NULL ? (size_t)(tab - cursor) : entry;
            if (address >= sizeof(out->address)) return false;
            memcpy(out->address, cursor, address);
            out->address[address] = '\0';
            const size_t name = tab != NULL ? entry - address - 1U : 0U;
            const size_t kept = name < sizeof(out->name) ? name : sizeof(out->name) - 1U;
            if (kept > 0U) memcpy(out->name, tab + 1, kept);
            out->name[kept] = '\0';
            return true;
        }
        if (end == NULL) break;
        cursor = end + 1;
    }
    return false;
}

/* The list rebuilt with `first` at the front and `without` left out, into
 * `packed`. The name's separators are turned into spaces: a speaker called
 * "A|B" is rare, a list that splits in the wrong place is not worth it. */
static void pack_bt_speakers(const device_settings_t *settings, const device_bt_speaker_t *first,
                             const char *without, char *packed, size_t size)
{
    size_t used = 0U;
    size_t count = 0U;
    packed[0] = '\0';
    for (size_t slot = 0; count < DEVICE_BT_SPEAKERS_MAX; ++slot) {
        device_bt_speaker_t entry;
        if (slot == 0U) {
            if (first == NULL) continue;
            entry = *first;
        } else if (!device_settings_bt_speaker_at(settings, slot - 1U, &entry)) {
            break;
        } else if ((first != NULL && strcmp(entry.address, first->address) == 0) ||
                   (without != NULL && strcmp(entry.address, without) == 0)) {
            continue;
        }
        for (char *c = entry.name; *c != '\0'; ++c) {
            if (*c == '|' || *c == '\t' || *c == ',' || (unsigned char)*c < ' ') *c = ' ';
        }
        const int n = snprintf(&packed[used], size - used, "%s%s\t%s", used > 0U ? "|" : "",
                               entry.address, entry.name);
        if (n < 0 || used + (size_t)n >= size) {
            packed[used] = '\0';
            break;
        }
        used += (size_t)n;
        ++count;
    }
}

static bool save_bt_speakers(device_settings_t *settings, const char *packed)
{
    if (strcmp(settings->bt_speakers, packed) == 0) return true;
    if (!save_value(settings, "bt_speakers", packed[0] != '\0' ? packed : "-")) return false;
    snprintf(settings->bt_speakers, sizeof(settings->bt_speakers), "%s", packed);
    return true;
}

bool device_settings_remember_bt_speaker(device_settings_t *settings, const char *address,
                                         const char *name)
{
    if (settings == NULL || address == NULL || address[0] == '\0' ||
        strlen(address) >= sizeof(settings->bt_speaker)) {
        return false;
    }
    device_bt_speaker_t first;
    snprintf(first.address, sizeof(first.address), "%s", address);
    first.name[0] = '\0';
    if (name != NULL && name[0] != '\0') {
        snprintf(first.name, sizeof(first.name), "%s", name);
    } else {
        /* No name given: the one on file, if this speaker is known. */
        device_bt_speaker_t known;
        for (size_t i = 0; device_settings_bt_speaker_at(settings, i, &known); ++i) {
            if (strcmp(known.address, address) == 0) {
                memcpy(first.name, known.name, sizeof(first.name));
                break;
            }
        }
    }
    char packed[DEVICE_BT_SPEAKERS_PACKED_MAX];
    pack_bt_speakers(settings, &first, NULL, packed, sizeof(packed));
    return save_bt_speakers(settings, packed);
}

bool device_settings_forget_bt_speaker(device_settings_t *settings, const char *address)
{
    if (settings == NULL || address == NULL || address[0] == '\0') return false;
    char packed[DEVICE_BT_SPEAKERS_PACKED_MAX];
    pack_bt_speakers(settings, NULL, address, packed, sizeof(packed));
    if (!save_bt_speakers(settings, packed)) return false;
    if (strcmp(settings->bt_speaker, address) == 0) {
        return device_settings_set_bt_speaker(settings, "", "");
    }
    return true;
}

bool device_settings_set_bt_speaker(device_settings_t *settings, const char *address,
                                    const char *name)
{
    if (settings == NULL) return false;
    const char *addr = address == NULL ? "" : address;
    const char *label = name == NULL ? "" : name;
    if (strlen(addr) >= sizeof(settings->bt_speaker) || strlen(label) >= sizeof(settings->bt_speaker_name)) {
        return false;
    }
    /* settings.csv cannot hold an empty value, so "-" stands for none. */
    if (!save_value(settings, "bt_speaker", addr[0] != '\0' ? addr : "-")) return false;
    if (!save_value(settings, "bt_speaker_name", label[0] != '\0' ? label : "-")) return false;
    snprintf(settings->bt_speaker, sizeof(settings->bt_speaker), "%s", addr);
    snprintf(settings->bt_speaker_name, sizeof(settings->bt_speaker_name), "%s", label);
    /* A speaker chosen is a speaker known: the list is what the page offers
     * next time, without a scan. */
    if (addr[0] != '\0') (void)device_settings_remember_bt_speaker(settings, addr, label);
    return true;
}

bool device_settings_set_volume(device_settings_t *settings, unsigned char volume)
{
    if (volume > 100U) return false;
    if (kept_in_nvs(settings) && settings_nvs_set_u8("volume", volume)) {
        settings->volume = volume;
        return true;
    }
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)volume);
    if (!save_value(settings, "volume", text)) return false;
    settings->volume = volume;
    return true;
}

/* The two the screen saves after a control settles: in the background, so
 * the screen does not stand still for the write. */
bool device_settings_save_volume_later(device_settings_t *settings, unsigned char volume)
{
    if (settings == NULL || settings->storage_path[0] == '\0' || volume > 100U) return false;
    /* In NVS it is cheap enough to write at once. */
    if (kept_in_nvs(settings) && settings_nvs_set_u8("volume", volume)) {
        settings->volume = volume;
        return true;
    }
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)volume);
    if (!settings_csv_set_later(settings->storage_path, "volume", text)) return false;
    settings->volume = volume;
    return true;
}

bool device_settings_save_brightness_later(device_settings_t *settings, unsigned char brightness)
{
    if (settings == NULL || settings->storage_path[0] == '\0' || brightness == 0U ||
        brightness > 100U) {
        return false;
    }
    if (kept_in_nvs(settings) && settings_nvs_set_u8("brightness", brightness)) {
        settings->brightness = brightness;
        return true;
    }
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)brightness);
    if (!settings_csv_set_later(settings->storage_path, "brightness", text)) return false;
    settings->brightness = brightness;
    return true;
}

bool device_settings_set_brightness(device_settings_t *settings, unsigned char brightness)
{
    /* Zero is refused along with over-100: a backlight at 0 is a dark panel,
     * and nothing on a dark panel can turn it back up. */
    if (brightness == 0U || brightness > 100U) return false;
    if (kept_in_nvs(settings) && settings_nvs_set_u8("brightness", brightness)) {
        settings->brightness = brightness;
        return true;
    }
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)brightness);
    if (!save_value(settings, "brightness", text)) return false;
    settings->brightness = brightness;
    return true;
}

bool device_settings_set_ws2812_enabled(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->ws2812_enabled == enabled) return true;
    if (!save_value(settings, "ws2812_enabled", enabled ? "1" : "0")) return false;
    settings->ws2812_enabled = enabled;
    return true;
}

bool device_settings_set_ws2812_brightness(device_settings_t *settings, unsigned char brightness)
{
    if (settings == NULL || brightness < 1U || brightness > 100U) return false;
    if (settings->ws2812_brightness == brightness) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)brightness);
    if (!save_value(settings, "ws2812_brightness", text)) return false;
    settings->ws2812_brightness = brightness;
    return true;
}

bool device_settings_set_volume_step(device_settings_t *settings, unsigned char step)
{
    if (settings == NULL || step < DEVICE_VOLUME_STEP_MIN || step > DEVICE_VOLUME_STEP_MAX) {
        return false;
    }
    if (settings->volume_step == step) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)step);
    if (!save_value(settings, "volume_step", text)) return false;
    settings->volume_step = step;
    return true;
}

static bool set_tone_db(device_settings_t *settings, const char *key, signed char *field, int db)
{
    if (settings == NULL || db < DEVICE_TONE_DB_MIN || db > DEVICE_TONE_DB_MAX) return false;
    if (*field == db) return true;
    char text[8];
    snprintf(text, sizeof(text), "%d", db);
    /* Later: the web's slider sends every step it is dragged through, and a
     * write to the card stalls the sound - the decoder's stack is in PSRAM,
     * which the flash write takes away. */
    if (!settings_csv_set_later(settings->storage_path, key, text)) return false;
    *field = (signed char)db;
    return true;
}

/* The screen's knob: heard at once, written once it settles - like the
 * brightness, and for the same reason. Unconditional, since the caller has
 * already moved the fields it is saving. */
bool device_settings_save_tone_later(device_settings_t *settings, int bass_db, int treble_db)
{
    if (settings == NULL || settings->storage_path[0] == '\0' ||
        bass_db < DEVICE_TONE_DB_MIN || bass_db > DEVICE_TONE_DB_MAX ||
        treble_db < DEVICE_TONE_DB_MIN || treble_db > DEVICE_TONE_DB_MAX) {
        return false;
    }
    char text[8];
    snprintf(text, sizeof(text), "%d", bass_db);
    if (!settings_csv_set_later(settings->storage_path, "tone_bass", text)) return false;
    snprintf(text, sizeof(text), "%d", treble_db);
    if (!settings_csv_set_later(settings->storage_path, "tone_treble", text)) return false;
    settings->tone_bass = (signed char)bass_db;
    settings->tone_treble = (signed char)treble_db;
    return true;
}

bool device_settings_set_tone_bass(device_settings_t *settings, int db)
{
    return settings != NULL && set_tone_db(settings, "tone_bass", &settings->tone_bass, db);
}

bool device_settings_set_tone_treble(device_settings_t *settings, int db)
{
    return settings != NULL && set_tone_db(settings, "tone_treble", &settings->tone_treble, db);
}

static const char *const k_loudness[] = {"off", "weak", "medium", "strong"};

bool device_settings_set_loudness(device_settings_t *settings, unsigned int loudness)
{
    if (settings == NULL || loudness > DEVICE_LOUDNESS_STRONG) return false;
    if (settings->loudness == loudness) return true;
    if (!save_value(settings, "loudness", k_loudness[loudness])) return false;
    settings->loudness = (unsigned char)loudness;
    return true;
}

bool device_settings_save_loudness_later(device_settings_t *settings, unsigned int loudness)
{
    if (settings == NULL || settings->storage_path[0] == '\0' ||
        loudness > DEVICE_LOUDNESS_STRONG) {
        return false;
    }
    if (settings->loudness == loudness) return true;
    if (!settings_csv_set_later(settings->storage_path, "loudness", k_loudness[loudness])) {
        return false;
    }
    settings->loudness = (unsigned char)loudness;
    return true;
}

bool device_settings_set_loudness_treble(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->loudness_treble == enabled) return true;
    if (!save_value(settings, "loudness_treble", enabled ? "1" : "0")) return false;
    settings->loudness_treble = enabled;
    return true;
}

bool device_settings_set_fm_gain(device_settings_t *settings, int db)
{
    if (settings == NULL || db < DEVICE_FM_GAIN_DB_MIN || db > DEVICE_FM_GAIN_DB_MAX) return false;
    if (settings->fm_gain == db) return true;
    char text[8];
    snprintf(text, sizeof(text), "%d", db);
    if (!save_value(settings, "fm_gain", text)) return false;
    settings->fm_gain = (signed char)db;
    return true;
}

bool device_settings_set_balance(device_settings_t *settings, int balance)
{
    if (settings == NULL || balance < DEVICE_BALANCE_MIN || balance > DEVICE_BALANCE_MAX) {
        return false;
    }
    if (settings->balance == balance) return true;
    char text[8];
    snprintf(text, sizeof(text), "%d", balance);
    // Later, like the tone above - see set_tone_db().
    if (!settings_csv_set_later(settings->storage_path, "balance", text)) return false;
    settings->balance = (signed char)balance;
    return true;
}

bool device_settings_set_level_normalize(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->level_normalize == enabled) return true;
    if (!save_value(settings, "level_normalize", enabled ? "1" : "0")) return false;
    settings->level_normalize = enabled;
    return true;
}

bool device_settings_set_spdif_output(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->spdif_output == enabled) return true;
    if (!save_value(settings, "spdif_output", enabled ? "1" : "0")) return false;
    settings->spdif_output = enabled;
    return true;
}

bool device_settings_set_auto_brightness(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->auto_brightness == enabled) return true;
    if (!save_value(settings, "auto_brightness", enabled ? "1" : "0")) return false;
    settings->auto_brightness = enabled;
    return true;
}

bool device_settings_set_radio_covers(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->radio_covers == enabled) return true;
    if (!save_value(settings, "radio_covers", enabled ? "1" : "0")) return false;
    settings->radio_covers = enabled;
    return true;
}

bool device_settings_set_song_id(device_settings_t *settings, device_song_id_t mode)
{
    if (settings == NULL || mode > DEVICE_SONG_ID_ALWAYS) return false;
    if (settings->song_id == mode) return true;
    static const char *const k_names[] = {"off", "remote", "always"};
    if (!save_value(settings, "song_id", k_names[mode])) return false;
    settings->song_id = mode;
    return true;
}

bool device_settings_set_soft_start(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->soft_start == enabled) return true;
    if (!save_value(settings, "soft_start", enabled ? "1" : "0")) return false;
    settings->soft_start = enabled;
    return true;
}

bool device_settings_set_timezone(device_settings_t *settings, const char *id)
{
    if (settings == NULL || device_timezone_find(id) == NULL) return false;
    if (strcmp(settings->timezone, id) == 0) return true;
    if (!save_value(settings, "timezone", id)) return false;
    memcpy(settings->timezone, id, strlen(id) + 1U);
    return true;
}

bool device_settings_set_ntp_server(device_settings_t *settings, const char *host)
{
    if (settings == NULL) return false;
    /* An empty field on the page means "whatever the device came with", not
     * "no time server": the clock is the one setting with no way to say it is
     * wrong from the device itself. */
    const char *value = host == NULL || host[0] == '\0' ? DEVICE_NTP_SERVER_DEFAULT : host;
    if (strlen(value) >= sizeof(settings->ntp_server)) return false;
    for (const char *cursor = value; *cursor != '\0'; ++cursor) {
        const unsigned char character = (unsigned char)*cursor;
        /* Printable ASCII without a space or a comma. A space is not part of
         * any host name and would only be a typo; a comma would cut the
         * settings.csv line in two. */
        if (character <= ' ' || character >= 0x7FU || character == ',') return false;
    }
    if (strcmp(settings->ntp_server, value) == 0) return true;
    if (!save_value(settings, "ntp_server", value)) return false;
    memcpy(settings->ntp_server, value, strlen(value) + 1U);
    return true;
}

bool device_settings_set_device_name(device_settings_t *settings, const char *name)
{
    if (settings == NULL) return false;
    const char *start = name == NULL ? "" : name;
    while (*start == ' ') ++start;
    size_t length = strlen(start);
    while (length > 0U && start[length - 1U] == ' ') --length;
    if (length >= sizeof(settings->device_name)) return false;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char character = (unsigned char)start[i];
        if (character < ' ' || character == 0x7FU || character == ',') return false;
    }
    char value[DEVICE_NAME_MAX];
    memcpy(value, start, length);
    value[length] = '\0';
    if (strcmp(settings->device_name, value) == 0) return true;
    if (!save_value(settings, "device_name", length > 0U ? value : "-")) return false;
    memcpy(settings->device_name, value, length + 1U);
    return true;
}

void device_settings_default_name(const unsigned char mac[6], char *out, size_t size)
{
    if (out == NULL || size == 0U) return;
    snprintf(out, size, "jradio-%02X%02X", mac == NULL ? 0U : mac[4], mac == NULL ? 0U : mac[5]);
}

/* а..я in code-point order, then ё. Without this the router shows the
 * vendor's "espressif" for every board, because a host name of Cyrillic
 * letters is no host name at all. */
static const char *const s_cyrillic_latin[33] = {
    "a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p", "r",
    "s", "t", "u", "f", "kh", "ts", "ch", "sh", "shch", "", "y", "", "e", "yu", "ya", "e",
};

bool device_settings_host_name(const char *name, char *out, size_t size)
{
    if (out == NULL || size == 0U) return false;
    out[0] = '\0';
    if (name == NULL) return false;
    size_t length = 0U;
    bool hyphen_due = false;
    const unsigned char *at = (const unsigned char *)name;
    while (*at != '\0') {
        const char *piece = NULL;
        bool capital = false;
        char ascii[2] = {0};
        if (isalnum(*at)) {
            ascii[0] = (char)*at;
            piece = ascii;
            ++at;
        } else if ((at[0] == 0xD0U || at[0] == 0xD1U) && at[1] != '\0') {
            /* Two-byte UTF-8: U+0400..U+047F. */
            const unsigned code = ((unsigned)(at[0] & 0x1FU) << 6) | (at[1] & 0x3FU);
            at += 2;
            if (code >= 0x0410U && code <= 0x042FU) {
                piece = s_cyrillic_latin[code - 0x0410U];
                capital = true;
            } else if (code >= 0x0430U && code <= 0x044FU) {
                piece = s_cyrillic_latin[code - 0x0430U];
            } else if (code == 0x0401U || code == 0x0451U) {
                piece = s_cyrillic_latin[32];
                capital = code == 0x0401U;
            }
        } else {
            ++at;
            /* The rest of a multi-byte character goes with its lead byte. */
            while ((*at & 0xC0U) == 0x80U) ++at;
        }
        if (piece == NULL) {
            hyphen_due = length > 0U;
            continue;
        }
        if (piece[0] == '\0') continue;
        const size_t piece_length = strlen(piece);
        if (length + (hyphen_due ? 1U : 0U) + piece_length >= size) break;
        if (hyphen_due) out[length++] = '-';
        hyphen_due = false;
        memcpy(out + length, piece, piece_length);
        if (capital) out[length] = (char)toupper((unsigned char)out[length]);
        length += piece_length;
        out[length] = '\0';
    }
    return length > 0U;
}

bool device_settings_set_weather_provider(device_settings_t *settings,
                                          device_weather_provider_t provider)
{
    if (settings == NULL || provider > DEVICE_WEATHER_OPENWEATHERMAP) return false;
    if (settings->weather_provider == provider) return true;
    /* The weather screen has nothing to show without a service, so it goes
     * with it - to the clock, the same screen less the weather. */
    if (provider == DEVICE_WEATHER_OFF && settings->screensaver == DEVICE_SCREENSAVER_WEATHER) {
        if (!save_value(settings, "screensaver", screensaver_text(DEVICE_SCREENSAVER_CLOCK))) {
            return false;
        }
        settings->screensaver = DEVICE_SCREENSAVER_CLOCK;
    }
    if (!save_value(settings, "weather", weather_provider_text(provider))) return false;
    settings->weather_provider = provider;
    /* Remembered on the way in, not on the way out: the switch on the panel
     * that turns the weather off has to know what to turn it back on to. */
    if (provider != DEVICE_WEATHER_OFF && settings->weather_service != provider) {
        if (!save_value(settings, "weather_service", weather_provider_text(provider))) {
            return false;
        }
        settings->weather_service = provider;
    }
    return true;
}

bool device_settings_set_weather_enabled(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    return device_settings_set_weather_provider(
        settings, enabled ? settings->weather_service : DEVICE_WEATHER_OFF);
}

bool device_settings_screensaver_available(const device_settings_t *settings,
                                          device_screensaver_t mode)
{
    if (settings == NULL || mode > DEVICE_SCREENSAVER_WEATHER) return false;
    return mode != DEVICE_SCREENSAVER_WEATHER || settings->weather_provider != DEVICE_WEATHER_OFF;
}

device_screensaver_t device_settings_next_screensaver(const device_settings_t *settings)
{
    if (settings == NULL) return DEVICE_SCREENSAVER_OFF;
    device_screensaver_t mode = settings->screensaver;
    do {
        mode = (device_screensaver_t)((mode + 1) % (DEVICE_SCREENSAVER_WEATHER + 1));
    } while (!device_settings_screensaver_available(settings, mode));
    return mode;
}

bool device_settings_set_screensaver(device_settings_t *settings, device_screensaver_t mode)
{
    if (!device_settings_screensaver_available(settings, mode)) return false;
    if (settings->screensaver == mode) return true;
    if (!save_value(settings, "screensaver", screensaver_text(mode))) return false;
    settings->screensaver = mode;
    return true;
}

bool device_settings_set_theme(device_settings_t *settings, device_theme_t theme)
{
    if (settings == NULL || theme > DEVICE_THEME_CUSTOM) return false;
    if (settings->theme == theme) return true;
    if (!save_value(settings, "theme", theme == DEVICE_THEME_CONTRAST ? "contrast"
                                       : theme == DEVICE_THEME_CUSTOM ? "custom"
                                                                      : "standard")) {
        return false;
    }
    settings->theme = theme;
    return true;
}

bool device_settings_set_style(device_settings_t *settings, device_style_t style)
{
    if (settings == NULL || style > DEVICE_STYLE_MINIMAL) return false;
    if (settings->style == style) return true;
    if (!save_value(settings, "style", style == DEVICE_STYLE_MINIMAL ? "minimal" : "standard")) {
        return false;
    }
    settings->style = style;
    return true;
}

bool device_settings_set_theme_colors(device_settings_t *settings,
                                      const uint32_t colors[DEVICE_THEME_COLORS])
{
    if (settings == NULL || colors == NULL) return false;
    for (size_t index = 0U; index < DEVICE_THEME_COLORS; ++index) {
        if (colors[index] > 0xFFFFFFU) return false;
    }
    if (memcmp(settings->theme_colors, colors, sizeof(settings->theme_colors)) == 0) return true;
    char text[DEVICE_THEME_COLORS * 7U];
    color_list_to_text(colors, DEVICE_THEME_COLORS, text, sizeof(text));
    if (!save_value(settings, "theme_custom", text)) return false;
    memcpy(settings->theme_colors, colors, sizeof(settings->theme_colors));
    return true;
}

bool device_settings_set_theme_color(device_settings_t *settings, size_t index, uint32_t rgb)
{
    if (settings == NULL || index >= DEVICE_THEME_COLORS || rgb > 0xFFFFFFU) return false;
    uint32_t colors[DEVICE_THEME_COLORS];
    memcpy(colors, settings->theme_colors, sizeof(colors));
    colors[index] = rgb;
    return device_settings_set_theme_colors(settings, colors);
}

/* Standard or custom: the minimal style has no contrast preset. */
bool device_settings_set_min_theme(device_settings_t *settings, device_theme_t theme)
{
    if (settings == NULL || (theme != DEVICE_THEME_STANDARD && theme != DEVICE_THEME_CUSTOM)) {
        return false;
    }
    if (settings->min_theme == theme) return true;
    if (!save_value(settings, "min_theme", theme == DEVICE_THEME_CUSTOM ? "custom" : "standard")) {
        return false;
    }
    settings->min_theme = theme;
    return true;
}

bool device_settings_set_min_theme_colors(device_settings_t *settings,
                                          const uint32_t colors[DEVICE_MIN_THEME_COLORS])
{
    if (settings == NULL || colors == NULL) return false;
    for (size_t index = 0U; index < DEVICE_MIN_THEME_COLORS; ++index) {
        if (colors[index] > 0xFFFFFFU) return false;
    }
    if (memcmp(settings->min_theme_colors, colors, sizeof(settings->min_theme_colors)) == 0) {
        return true;
    }
    char text[DEVICE_MIN_THEME_COLORS * 7U];
    color_list_to_text(colors, DEVICE_MIN_THEME_COLORS, text, sizeof(text));
    if (!save_value(settings, "min_theme_custom", text)) return false;
    memcpy(settings->min_theme_colors, colors, sizeof(settings->min_theme_colors));
    return true;
}

bool device_settings_set_min_theme_color(device_settings_t *settings, size_t index, uint32_t rgb)
{
    if (settings == NULL || index >= DEVICE_MIN_THEME_COLORS || rgb > 0xFFFFFFU) return false;
    uint32_t colors[DEVICE_MIN_THEME_COLORS];
    memcpy(colors, settings->min_theme_colors, sizeof(colors));
    colors[index] = rgb;
    return device_settings_set_min_theme_colors(settings, colors);
}

bool device_settings_set_screensaver_seconds(device_settings_t *settings, unsigned int seconds)
{
    if (settings == NULL || !device_settings_screensaver_seconds_valid(seconds)) return false;
    if (settings->screensaver_seconds == seconds) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", seconds);
    if (!save_value(settings, "screensaver_seconds", text)) return false;
    settings->screensaver_seconds = (unsigned short)seconds;
    return true;
}

bool device_settings_set_screensaver_when(device_settings_t *settings,
                                          device_screensaver_when_t when)
{
    if (settings == NULL || when > DEVICE_SCREENSAVER_WHEN_IDLE) return false;
    if (settings->screensaver_when == when) return true;
    if (!save_value(settings, "screensaver_when",
                    when == DEVICE_SCREENSAVER_WHEN_IDLE ? "idle" : "always")) {
        return false;
    }
    settings->screensaver_when = when;
    return true;
}

bool device_settings_set_timer_off(device_settings_t *settings, device_timer_off_t mode)
{
    if (settings == NULL || mode > DEVICE_TIMER_OFF_PAUSE) return false;
    if (settings->timer_off == mode) return true;
    if (!save_value(settings, "timer_off", mode == DEVICE_TIMER_OFF_PAUSE ? "pause" : "sleep")) {
        return false;
    }
    settings->timer_off = mode;
    return true;
}

bool device_settings_set_screensaver_brightness(device_settings_t *settings,
                                                unsigned char brightness)
{
    if (settings == NULL || brightness == 0U || brightness > 100U) return false;
    if (settings->screensaver_brightness == brightness) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)brightness);
    if (!save_value(settings, "screensaver_brightness", text)) return false;
    settings->screensaver_brightness = brightness;
    return true;
}

bool device_settings_set_alarm_enabled(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->alarm.enabled == enabled) return true;
    if (!save_value(settings, "alarm_enabled", enabled ? "1" : "0")) return false;
    settings->alarm.enabled = enabled;
    return true;
}

bool device_settings_set_alarm_time(device_settings_t *settings, unsigned int hour,
                                    unsigned int minute)
{
    if (settings == NULL || hour > 23U || minute > 59U) return false;
    if (settings->alarm.hour == hour && settings->alarm.minute == minute) return true;
    char text[6];
    alarm_time_format(text, sizeof(text), (uint8_t)hour, (uint8_t)minute);
    if (!save_value(settings, "alarm_time", text)) return false;
    settings->alarm.hour = (uint8_t)hour;
    settings->alarm.minute = (uint8_t)minute;
    return true;
}

bool device_settings_set_alarm_days(device_settings_t *settings, unsigned int days)
{
    if (settings == NULL || days == 0U || days > ALARM_DAYS_ALL) return false;
    if (settings->alarm.days == days) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", days);
    if (!save_value(settings, "alarm_days", text)) return false;
    settings->alarm.days = (uint8_t)days;
    return true;
}

bool device_settings_set_alarm_station(device_settings_t *settings, unsigned int number)
{
    if (settings == NULL || number > DEVICE_ALARM_STATION_MAX) return false;
    if (settings->alarm.station == number) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", number);
    if (!save_value(settings, "alarm_station", text)) return false;
    settings->alarm.station = (uint8_t)number;
    return true;
}

bool device_settings_set_alarm_volume(device_settings_t *settings, unsigned char volume)
{
    if (settings == NULL || volume > 100U) return false;
    if (settings->alarm.volume == volume) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)volume);
    if (!save_value(settings, "alarm_volume", text)) return false;
    settings->alarm.volume = volume;
    return true;
}

bool device_settings_set_alarm_source(device_settings_t *settings, unsigned int source)
{
    if (settings == NULL || source > ALARM_SOURCE_LAST) return false;
    if (settings->alarm.source == source) return true;
    if (!save_value(settings, "alarm_source", alarm_source_name((alarm_source_t)source))) {
        return false;
    }
    settings->alarm.source = (uint8_t)source;
    return true;
}

bool device_settings_set_alarm_fm_station(device_settings_t *settings, unsigned int number)
{
    if (settings == NULL || number > DEVICE_ALARM_FM_STATION_MAX) return false;
    if (settings->alarm.fm_station == number) return true;
    char text[8];
    snprintf(text, sizeof(text), "%u", number);
    if (!save_value(settings, "alarm_fm_station", text)) return false;
    settings->alarm.fm_station = (uint8_t)number;
    return true;
}

bool device_settings_set_alarm_off_enabled(device_settings_t *settings, bool enabled)
{
    if (settings == NULL) return false;
    if (settings->alarm_off.enabled == enabled) return true;
    if (!save_value(settings, "alarm_off_enabled", enabled ? "1" : "0")) return false;
    settings->alarm_off.enabled = enabled;
    return true;
}

bool device_settings_set_alarm_off_time(device_settings_t *settings, unsigned int hour,
                                        unsigned int minute)
{
    if (settings == NULL || hour > 23U || minute > 59U) return false;
    if (settings->alarm_off.hour == hour && settings->alarm_off.minute == minute) return true;
    char text[6];
    alarm_time_format(text, sizeof(text), (uint8_t)hour, (uint8_t)minute);
    if (!save_value(settings, "alarm_off_time", text)) return false;
    settings->alarm_off.hour = (uint8_t)hour;
    settings->alarm_off.minute = (uint8_t)minute;
    return true;
}

bool device_settings_set_alarm_off_days(device_settings_t *settings, unsigned int days)
{
    if (settings == NULL || days == 0U || days > ALARM_DAYS_ALL) return false;
    if (settings->alarm_off.days == days) return true;
    char text[4];
    snprintf(text, sizeof(text), "%u", days);
    if (!save_value(settings, "alarm_off_days", text)) return false;
    settings->alarm_off.days = (uint8_t)days;
    return true;
}

static bool set_coordinate(device_settings_t *settings, const char *key, char *field,
                           const char *text, const char *fallback, int limit)
{
    if (settings == NULL) return false;
    /* An empty field on the page puts the default back, the way the time
     * server's does: there is no such thing as a device with no latitude. */
    const char *value = text == NULL || text[0] == '\0' ? fallback : text;
    if (!device_settings_coordinate_valid(value, limit)) return false;
    if (strcmp(field, value) == 0) return true;
    if (!save_value(settings, key, value)) return false;
    memcpy(field, value, strlen(value) + 1U);
    return true;
}

bool device_settings_set_weather_latitude(device_settings_t *settings, const char *text)
{
    return settings != NULL &&
           set_coordinate(settings, "weather_latitude", settings->weather_latitude, text,
                          DEVICE_WEATHER_LATITUDE_DEFAULT, 90);
}

bool device_settings_set_weather_longitude(device_settings_t *settings, const char *text)
{
    return settings != NULL &&
           set_coordinate(settings, "weather_longitude", settings->weather_longitude, text,
                          DEVICE_WEATHER_LONGITUDE_DEFAULT, 180);
}

bool device_settings_set_last_source(device_settings_t *settings,
                                     device_last_source_t source)
{
    const char *text = source == DEVICE_LAST_SOURCE_INTERNET_RADIO ? "internet_radio"
                     : source == DEVICE_LAST_SOURCE_USB           ? "usb"
                     : source == DEVICE_LAST_SOURCE_SD            ? "sd"
                     : source == DEVICE_LAST_SOURCE_YANDEX        ? "yandex"
                     : source == DEVICE_LAST_SOURCE_DLNA          ? "dlna"
                     : source == DEVICE_LAST_SOURCE_BLUETOOTH     ? "bluetooth"
                     : source == DEVICE_LAST_SOURCE_FM            ? "fm"
                                                                   : "none";
    if (settings == NULL || source > DEVICE_LAST_SOURCE_FM) return false;
    /* Skip the write when nothing changed: this is called as playback starts,
     * and settings.csv lives on flash with a finite erase budget. */
    if (settings->last_source == source) return true;
    if (!save_value(settings, "last_source", text)) return false;
    settings->last_source = source;
    return true;
}

bool device_settings_set_fm_frequency(device_settings_t *settings, unsigned long khz)
{
    if (settings == NULL || !device_settings_fm_frequency_valid(khz)) return false;
    // Called whenever the tuner settles, and a seek settles often.
    if (settings->fm_frequency_khz == khz) return true;
    char text[12];
    snprintf(text, sizeof(text), "%lu", khz);
    if (!save_value(settings, "fm_frequency", text)) return false;
    settings->fm_frequency_khz = khz;
    return true;
}

/* Whether `path` lies under `root`, a mount point such as "/sd0". */
static bool path_on_root(const char *path, const char *root)
{
    const size_t length = strlen(root);
    return length > 0U && strncmp(path, root, length) == 0 &&
           (path[length] == '/' || path[length] == '\0');
}

/* Two paths on the same volume: the same first component. */
static bool same_volume(const char *a, const char *b)
{
    const char *end = a[0] == '/' ? strchr(a + 1, '/') : NULL;
    const size_t length = end == NULL ? strlen(a) : (size_t)(end - a);
    return strncmp(a, b, length) == 0 && (b[length] == '/' || b[length] == '\0');
}

bool device_settings_set_last_file(device_settings_t *settings, const char *path)
{
    if (settings == NULL || path == NULL ||
        strlen(path) >= sizeof(settings->last_file)) return false;
    if (strcmp(settings->last_file, path) == 0) return true;
    /* One resume point for the two volumes sent the remote's USB key to the
     * card's file: switch between them and each had forgotten its own
     * (reported on the forum 2026-10-31). Kept only on a change of volume,
     * so a track change still costs the one write it always did. Not fatal
     * if it fails: the volume opens on its browser, as it used to. */
    if (settings->last_file[0] != '\0' && !same_volume(settings->last_file, path)) {
        (void)save_value(settings, "other_volume_file", settings->last_file);
    }
    if (!save_value(settings, "last_usb_file", path)) return false;
    memcpy(settings->last_file, path, strlen(path) + 1U);
    return true;
}

bool device_settings_volume_file(const device_settings_t *settings, const char *volume_root,
                                 char *out, size_t size)
{
    if (out == NULL || size == 0U) return false;
    out[0] = '\0';
    if (settings == NULL || volume_root == NULL) return false;
    if (path_on_root(settings->last_file, volume_root)) {
        if (strlen(settings->last_file) >= size) return false;
        memcpy(out, settings->last_file, strlen(settings->last_file) + 1U);
        return true;
    }
    if (settings->storage_path[0] == '\0' ||
        !settings_csv_get(settings->storage_path, "other_volume_file", out, size) ||
        !path_on_root(out, volume_root)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool device_settings_set_last_yandex(device_settings_t *settings, const char *id,
                                     const char *name, const char *from)
{
    if (settings == NULL) return false;
    const char *station = id == NULL ? "" : id;
    const char *title = name == NULL ? "" : name;
    const char *origin = from == NULL ? "" : from;
    // Refused rather than truncated: half an id names no station.
    if (strlen(station) >= sizeof(settings->last_yandex_id) ||
        strlen(title) >= sizeof(settings->last_yandex_name) ||
        strlen(origin) >= sizeof(settings->last_yandex_from)) {
        return false;
    }
    char packed_id[DEVICE_LAST_YANDEX_ID_MAX];
    char packed_name[DEVICE_LAST_YANDEX_NAME_MAX];
    char packed_from[DEVICE_LAST_YANDEX_FROM_MAX];
    pack_field(packed_id, sizeof(packed_id), station);
    pack_field(packed_name, sizeof(packed_name), title);
    pack_field(packed_from, sizeof(packed_from), origin);
    // Same reason last_source skips a write: this is called as playback
    // starts, over and over, onto flash with a finite erase budget.
    if (strcmp(settings->last_yandex_id, packed_id) == 0 &&
        strcmp(settings->last_yandex_name, packed_name) == 0 &&
        strcmp(settings->last_yandex_from, packed_from) == 0) {
        return true;
    }
    /* One write for the three, so there is no moment where an id names a
     * station and the name beside it belongs to the previous one. An id that
     * is empty clears the point, and the value is still not - the two tabs
     * remain, which is what settings.csv needs. */
    char packed[DEVICE_LAST_YANDEX_PACKED_MAX];
    const int written = snprintf(packed, sizeof(packed), "%s\t%s\t%s", packed_id, packed_name,
                                 packed_from);
    if (written < 0 || (size_t)written >= sizeof(packed)) return false;
    if (!save_value(settings, "last_yandex", packed)) return false;
    memcpy(settings->last_yandex_id, packed_id, strlen(packed_id) + 1U);
    memcpy(settings->last_yandex_name, packed_name, strlen(packed_name) + 1U);
    memcpy(settings->last_yandex_from, packed_from, strlen(packed_from) + 1U);
    return true;
}

bool device_settings_set_last_dlna(device_settings_t *settings, const char *server,
                                   const char *container, const char *track,
                                   const char *title)
{
    if (settings == NULL) return false;
    const char *udn = server == NULL ? "" : server;
    const char *parent = container == NULL ? "" : container;
    const char *item = track == NULL ? "" : track;
    const char *heading = title == NULL ? "" : title;
    // Refused rather than truncated: half an object id names nothing, and the
    // server would answer "no such object" to it.
    if (strlen(udn) >= sizeof(settings->last_dlna_server) ||
        strlen(parent) >= sizeof(settings->last_dlna_container) ||
        strlen(item) >= sizeof(settings->last_dlna_track) ||
        strlen(heading) >= sizeof(settings->last_dlna_title)) {
        return false;
    }
    char packed_server[DEVICE_LAST_DLNA_SERVER_MAX];
    char packed_container[DEVICE_LAST_DLNA_ID_MAX];
    char packed_track[DEVICE_LAST_DLNA_ID_MAX];
    char packed_title[DEVICE_LAST_DLNA_TITLE_MAX];
    pack_field(packed_server, sizeof(packed_server), udn);
    pack_field(packed_container, sizeof(packed_container), parent);
    pack_field(packed_track, sizeof(packed_track), item);
    pack_field(packed_title, sizeof(packed_title), heading);

    // Same reason last_source skips a write: this is called as each track
    // starts, onto flash with a finite erase budget.
    const bool place_unchanged = strcmp(settings->last_dlna_server, packed_server) == 0 &&
                                 strcmp(settings->last_dlna_container, packed_container) == 0 &&
                                 strcmp(settings->last_dlna_track, packed_track) == 0;
    if (!place_unchanged) {
        /* One write for the three, so no power cut can leave a track id beside
         * the previous container's. An empty server clears the point, and the
         * value is still not empty - the two tabs remain, which is what
         * settings.csv needs. */
        char packed[DEVICE_LAST_DLNA_PACKED_MAX];
        const int written = snprintf(packed, sizeof(packed), "%s\t%s\t%s", packed_server,
                                     packed_container, packed_track);
        if (written < 0 || (size_t)written >= sizeof(packed)) return false;
        if (!save_value(settings, "last_dlna", packed)) return false;
        memcpy(settings->last_dlna_server, packed_server, strlen(packed_server) + 1U);
        memcpy(settings->last_dlna_container, packed_container, strlen(packed_container) + 1U);
        memcpy(settings->last_dlna_track, packed_track, strlen(packed_track) + 1U);
    }
    /* An empty heading is not written: settings.csv has no way to store an
     * empty value, and this is the one field where that costs nothing. A
     * container always has a title - the server's own name stands in at the
     * root - so the empty case is a server that announced no name at all, and
     * what stays behind then is the previous heading over the right
     * container. */
    if (packed_title[0] != '\0' && strcmp(settings->last_dlna_title, packed_title) != 0) {
        if (!save_value(settings, "last_dlna_title", packed_title)) return false;
        memcpy(settings->last_dlna_title, packed_title, strlen(packed_title) + 1U);
    }
    return true;
}

bool device_settings_get(const device_settings_t *settings, device_settings_t *copy)
{
    if (settings == NULL || copy == NULL) return false;
    *copy = *settings;
    return true;
}

/* Atomic rather than a plain flag: the web server's task sets it while the UI
 * task is reading, and an exchange is what keeps a change made in that window
 * from being cleared without ever being acted on. */
static atomic_bool s_changed;

void device_settings_mark_changed(void)
{
    atomic_store(&s_changed, true);
}

bool device_settings_take_changed(void)
{
    return atomic_exchange(&s_changed, false);
}

/* The published copy, and the lock that keeps a reader from seeing half of it.
 *
 * A spinlock rather than a mutex: the copy is a few hundred bytes and both
 * sides are only ever copying, so the section is over in about the time taking
 * a mutex would cost. It is the same thing the WebSocket broadcaster does with
 * the player snapshot it publishes. */
#ifdef ESP_PLATFORM
static portMUX_TYPE s_publish_lock = portMUX_INITIALIZER_UNLOCKED;
#define PUBLISH_LOCK() taskENTER_CRITICAL(&s_publish_lock)
#define PUBLISH_UNLOCK() taskEXIT_CRITICAL(&s_publish_lock)
#else
/* The host tests are single-threaded, as they are for settings_csv. */
#define PUBLISH_LOCK() ((void)0)
#define PUBLISH_UNLOCK() ((void)0)
#endif

static device_settings_t s_published;
static bool s_have_published;

void device_settings_publish(const device_settings_t *settings)
{
    if (settings == NULL) return;
    PUBLISH_LOCK();
    s_published = *settings;
    s_have_published = true;
    PUBLISH_UNLOCK();
}

bool device_settings_read_published(device_settings_t *copy)
{
    if (copy == NULL) return false;
    PUBLISH_LOCK();
    const bool published = s_have_published;
    if (published) *copy = s_published;
    PUBLISH_UNLOCK();
    return published;
}

device_language_t device_settings_published_language(void)
{
    PUBLISH_LOCK();
    const device_language_t language = s_have_published ? s_published.language
                                                        : DEVICE_LANGUAGE_RU;
    PUBLISH_UNLOCK();
    return language;
}

bool device_settings_published_radio_covers(void)
{
    PUBLISH_LOCK();
    const bool enabled = s_have_published && s_published.radio_covers;
    PUBLISH_UNLOCK();
    return enabled;
}

device_song_id_t device_settings_published_song_id(void)
{
    PUBLISH_LOCK();
    const device_song_id_t mode = s_have_published ? s_published.song_id : DEVICE_SONG_ID_OFF;
    PUBLISH_UNLOCK();
    return mode;
}

bool device_settings_published_name(char *out, size_t size)
{
    if (out == NULL || size == 0U) return false;
    PUBLISH_LOCK();
    const bool published = s_have_published;
    snprintf(out, size, "%s", published ? s_published.device_name : "");
    PUBLISH_UNLOCK();
    return published;
}

#ifdef ESP_PLATFORM
void device_settings_device_name(char *out, size_t size)
{
    if (out == NULL || size == 0U) return;
    if (device_settings_published_name(out, size) && out[0] != '\0') return;
    unsigned char mac[6] = {0};
    (void)esp_read_mac(mac, ESP_MAC_WIFI_STA);
    device_settings_default_name(mac, out, size);
}
#endif

bool device_settings_published_switches(bool *yandex_music, bool *dlna)
{
    PUBLISH_LOCK();
    const bool published = s_have_published;
    if (published) {
        if (yandex_music != NULL) *yandex_music = s_published.yandex_music;
        if (dlna != NULL) *dlna = s_published.dlna;
    }
    PUBLISH_UNLOCK();
    return published;
}

bool device_settings_published_bt_output(bool *enabled, char *address, size_t address_size)
{
    bool known = false;
    PUBLISH_LOCK();
    known = s_have_published;
    if (known) {
        if (enabled != NULL) *enabled = s_published.bt_output;
        if (address != NULL && address_size > 0U) {
            snprintf(address, address_size, "%s", s_published.bt_speaker);
        }
    }
    PUBLISH_UNLOCK();
    return known;
}
