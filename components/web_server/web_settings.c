#include "web_settings.h"

#include <stdio.h>
#include <string.h>

#include "alarm_schedule.h"
#include "cJSON.h"
#include "device_timezone.h"
#include "web_json.h"
#include "board_options.h"

/* Long enough for the largest request this accepts - two members, the wider of
 * which is a host name - with room to notice one that is too long rather than
 * silently truncating it into something that parses. */
#define WEB_SETTINGS_BODY_MAX 192U

/* The named values of a choice field, in enum order. Six is the widest
 * choice on the page - the screensaver, since it gained the weather and the
 * still clock - and the rest leave the tail NULL. */
#define WEB_SETTINGS_CHOICE_MAX 6

typedef struct {
    const char *name;
    web_settings_field_t field;
    /* Empty for a switch, for a number and for text. */
    const char *choices[WEB_SETTINGS_CHOICE_MAX];
    bool number;
    bool text;
} field_descriptor_t;

/* The service names are the ones settings.csv stores, so a page and a card
 * written a year apart still mean the same thing by "wttr". In enum order. */
#define WEB_SETTINGS_WEATHER_NAMES "off", "open_meteo", "wttr", "openweathermap"
static const char *const k_weather_names[] = {WEB_SETTINGS_WEATHER_NAMES};
#define WEB_SETTINGS_SCREENSAVER_NAMES "off", "dim", "blank", "clock", "clock_still", "weather"
static const char *const k_screensaver_names[] = {WEB_SETTINGS_SCREENSAVER_NAMES};
/* device_theme_t's order, and the names settings.csv stores. */
#define WEB_SETTINGS_THEME_NAMES "standard", "contrast", "custom"
static const char *const k_theme_names[] = {WEB_SETTINGS_THEME_NAMES};
/* device_loudness_t's order, and the names settings.csv stores. */
#define WEB_SETTINGS_LOUDNESS_NAMES "off", "weak", "medium", "strong"
static const char *const k_loudness_names[] = {WEB_SETTINGS_LOUDNESS_NAMES};
/* The custom colours' names on the page, in the order they are stored. */
static const char *const k_theme_color_names[DEVICE_THEME_COLORS] = {
    "theme_ground", "theme_text",   "theme_artist", "theme_secondary",
    "theme_dim",    "theme_accent", "theme_saver",     "theme_source",
};
static const char *const k_min_theme_color_names[DEVICE_MIN_THEME_COLORS] = {
    "min_theme_ground",  "min_theme_text", "min_theme_artist",
    "min_theme_station", "min_theme_dim",  "min_theme_accent",
    "min_theme_spectrum",
};

static const field_descriptor_t k_fields[] = {
    {"language", WEB_SETTINGS_FIELD_LANGUAGE, {"ru", "en"}, false, false},
    {"home_screen", WEB_SETTINGS_FIELD_HOME_SCREEN, {"text", "feed"}, false, false},
    {"feed_reverse", WEB_SETTINGS_FIELD_FEED_REVERSE, {NULL}, false, false},
    {"power_restore", WEB_SETTINGS_FIELD_POWER_RESTORE, {"off", "smart", "sleep"}, false, false},
    {"scroll", WEB_SETTINGS_FIELD_SCROLL, {"bounce", "left"}, false, false},
    {"buffer_view", WEB_SETTINGS_FIELD_BUFFER_VIEW, {"text", "graph"}, false, false},
    {"autoplay", WEB_SETTINGS_FIELD_AUTOPLAY, {NULL}, false, false},
    {"files_end", WEB_SETTINGS_FIELD_FILES_END, {"stop", "repeat", "next_folder"}, false, false},
    {"yandex_music", WEB_SETTINGS_FIELD_YANDEX_MUSIC, {NULL}, false, false},
    {"dlna", WEB_SETTINGS_FIELD_DLNA, {NULL}, false, false},
    {"bt_output", WEB_SETTINGS_FIELD_BT_OUTPUT, {NULL}, false, false},
    {"flip_vertical", WEB_SETTINGS_FIELD_FLIP_VERTICAL, {NULL}, false, false},
    {"flip_horizontal", WEB_SETTINGS_FIELD_FLIP_HORIZONTAL, {NULL}, false, false},
    {"invert_colors", WEB_SETTINGS_FIELD_INVERT_COLORS, {NULL}, false, false},
    {"brightness", WEB_SETTINGS_FIELD_BRIGHTNESS, {NULL}, true, false},
    {"ws2812_enabled", WEB_SETTINGS_FIELD_WS2812_ENABLED, {NULL}, false, false},
    {"ws2812_brightness", WEB_SETTINGS_FIELD_WS2812_BRIGHTNESS, {NULL}, true, false},
    {"volume", WEB_SETTINGS_FIELD_VOLUME, {NULL}, true, false},
    {"timezone", WEB_SETTINGS_FIELD_TIMEZONE, {NULL}, false, true},
    {"ntp_server", WEB_SETTINGS_FIELD_NTP_SERVER, {NULL}, false, true},
    {"device_name", WEB_SETTINGS_FIELD_DEVICE_NAME, {NULL}, false, true},
    {"weather", WEB_SETTINGS_FIELD_WEATHER, {WEB_SETTINGS_WEATHER_NAMES}, false, false},
    {"weather_latitude", WEB_SETTINGS_FIELD_WEATHER_LATITUDE, {NULL}, false, true},
    {"weather_longitude", WEB_SETTINGS_FIELD_WEATHER_LONGITUDE, {NULL}, false, true},
    {"openweathermap_key", WEB_SETTINGS_FIELD_OPENWEATHERMAP_KEY, {NULL}, false, true},
    {"screensaver", WEB_SETTINGS_FIELD_SCREENSAVER, {WEB_SETTINGS_SCREENSAVER_NAMES}, false, false},
    {"screensaver_seconds", WEB_SETTINGS_FIELD_SCREENSAVER_SECONDS, {NULL}, true, false},
    {"screensaver_brightness", WEB_SETTINGS_FIELD_SCREENSAVER_BRIGHTNESS, {NULL}, true, false},
    {"volume_step", WEB_SETTINGS_FIELD_VOLUME_STEP, {NULL}, true, false},
    {"fm_gain", WEB_SETTINGS_FIELD_FM_GAIN, {NULL}, true, false},
    {"balance", WEB_SETTINGS_FIELD_BALANCE, {NULL}, true, false},
    {"style", WEB_SETTINGS_FIELD_STYLE, {"standard", "minimal"}, false, false},
    {"theme", WEB_SETTINGS_FIELD_THEME, {WEB_SETTINGS_THEME_NAMES}, false, false},
    {"theme_ground", WEB_SETTINGS_FIELD_THEME_GROUND, {NULL}, false, true},
    {"theme_text", WEB_SETTINGS_FIELD_THEME_TEXT, {NULL}, false, true},
    {"theme_artist", WEB_SETTINGS_FIELD_THEME_ARTIST, {NULL}, false, true},
    {"theme_secondary", WEB_SETTINGS_FIELD_THEME_SECONDARY, {NULL}, false, true},
    {"theme_dim", WEB_SETTINGS_FIELD_THEME_DIM, {NULL}, false, true},
    {"theme_accent", WEB_SETTINGS_FIELD_THEME_ACCENT, {NULL}, false, true},
    {"theme_saver", WEB_SETTINGS_FIELD_THEME_SAVER, {NULL}, false, true},
    {"theme_source", WEB_SETTINGS_FIELD_THEME_SOURCE, {NULL}, false, true},
    {"theme_reset", WEB_SETTINGS_FIELD_THEME_RESET, {NULL}, false, false},
    {"min_theme", WEB_SETTINGS_FIELD_MIN_THEME, {"standard", "custom"}, false, false},
    {"min_theme_ground", WEB_SETTINGS_FIELD_MIN_THEME_GROUND, {NULL}, false, true},
    {"min_theme_text", WEB_SETTINGS_FIELD_MIN_THEME_TEXT, {NULL}, false, true},
    {"min_theme_artist", WEB_SETTINGS_FIELD_MIN_THEME_ARTIST, {NULL}, false, true},
    {"min_theme_station", WEB_SETTINGS_FIELD_MIN_THEME_STATION, {NULL}, false, true},
    {"min_theme_dim", WEB_SETTINGS_FIELD_MIN_THEME_DIM, {NULL}, false, true},
    {"min_theme_accent", WEB_SETTINGS_FIELD_MIN_THEME_ACCENT, {NULL}, false, true},
    {"min_theme_spectrum", WEB_SETTINGS_FIELD_MIN_THEME_SPECTRUM, {NULL}, false, true},
    {"min_theme_reset", WEB_SETTINGS_FIELD_MIN_THEME_RESET, {NULL}, false, false},
    {"alarm_enabled", WEB_SETTINGS_FIELD_ALARM_ENABLED, {NULL}, false, false},
    {"alarm_time", WEB_SETTINGS_FIELD_ALARM_TIME, {NULL}, false, true},
    {"alarm_days", WEB_SETTINGS_FIELD_ALARM_DAYS, {NULL}, true, false},
    {"alarm_station", WEB_SETTINGS_FIELD_ALARM_STATION, {NULL}, true, false},
    {"alarm_volume", WEB_SETTINGS_FIELD_ALARM_VOLUME, {NULL}, true, false},
    {"alarm_source", WEB_SETTINGS_FIELD_ALARM_SOURCE, {"radio", "fm", "last"}, false, false},
    {"alarm_fm_station", WEB_SETTINGS_FIELD_ALARM_FM_STATION, {NULL}, true, false},
    {"alarm_off_enabled", WEB_SETTINGS_FIELD_ALARM_OFF_ENABLED, {NULL}, false, false},
    {"alarm_off_time", WEB_SETTINGS_FIELD_ALARM_OFF_TIME, {NULL}, false, true},
    {"alarm_off_days", WEB_SETTINGS_FIELD_ALARM_OFF_DAYS, {NULL}, true, false},
    {"tone_bass", WEB_SETTINGS_FIELD_TONE_BASS, {NULL}, true, false},
    {"tone_treble", WEB_SETTINGS_FIELD_TONE_TREBLE, {NULL}, true, false},
    {"loudness", WEB_SETTINGS_FIELD_LOUDNESS, {WEB_SETTINGS_LOUDNESS_NAMES}, false, false},
    {"loudness_treble", WEB_SETTINGS_FIELD_LOUDNESS_TREBLE, {NULL}, false, false},
    {"level_normalize", WEB_SETTINGS_FIELD_LEVEL_NORMALIZE, {NULL}, false, false},
    {"spdif_output", WEB_SETTINGS_FIELD_SPDIF_OUTPUT, {NULL}, false, false},
    {"soft_start", WEB_SETTINGS_FIELD_SOFT_START, {NULL}, false, false},
    {"radio_covers", WEB_SETTINGS_FIELD_RADIO_COVERS, {NULL}, false, false},
    {"song_id", WEB_SETTINGS_FIELD_SONG_ID, {"off", "remote", "always"}, false, false},
    {"auto_brightness", WEB_SETTINGS_FIELD_AUTO_BRIGHTNESS, {NULL}, false, false},
    {"screensaver_when", WEB_SETTINGS_FIELD_SCREENSAVER_WHEN, {"always", "idle"}, false, false},
    {"timer_off", WEB_SETTINGS_FIELD_TIMER_OFF, {"sleep", "pause"}, false, false},
};

/* A provider the page has no name for - a newer card - reads as off, which is
 * what the device does with it too. */
static const char *weather_name(uint8_t provider)
{
    const size_t count = sizeof(k_weather_names) / sizeof(k_weather_names[0]);
    return provider < count ? k_weather_names[provider] : k_weather_names[0];
}

static const char *screensaver_name(uint8_t mode)
{
    const size_t count = sizeof(k_screensaver_names) / sizeof(k_screensaver_names[0]);
    return mode < count ? k_screensaver_names[mode] : k_screensaver_names[0];
}

static const field_descriptor_t *descriptor_by_name(const char *name)
{
    for (size_t index = 0U; index < sizeof(k_fields) / sizeof(k_fields[0]); ++index) {
        if (strcmp(k_fields[index].name, name) == 0) return &k_fields[index];
    }
    return NULL;
}

static bool parse_value(const field_descriptor_t *descriptor, const cJSON *value,
                        web_settings_change_t *change)
{
    int *const result = &change->value;
    if (descriptor->text) {
        if (!cJSON_IsString(value) || value->valuestring == NULL) return false;
        if (strlen(value->valuestring) >= sizeof(change->text)) return false;
        /* Whether the text means anything is the setter's question: a zone id
         * is checked against the firmware's table and a host name against what
         * a host name may contain, and neither belongs here. */
        strcpy(change->text, value->valuestring);
        /* A colour is the one text this layer can judge on its own: there is
         * no table to look it up in, only whether it is one. */
        if (descriptor->field >= WEB_SETTINGS_FIELD_THEME_GROUND &&
            descriptor->field <= WEB_SETTINGS_FIELD_THEME_SOURCE) {
            uint32_t rgb = 0U;
            return device_settings_parse_color(change->text, &rgb);
        }
        return true;
    }
    if (descriptor->choices[0] != NULL) {
        if (!cJSON_IsString(value) || value->valuestring == NULL) return false;
        for (int index = 0; index < WEB_SETTINGS_CHOICE_MAX; ++index) {
            if (descriptor->choices[index] == NULL) break;
            if (strcmp(value->valuestring, descriptor->choices[index]) == 0) {
                *result = index;
                return true;
            }
        }
        return false;
    }
    if (!descriptor->number) {
        if (!cJSON_IsBool(value)) return false;
        *result = cJSON_IsTrue(value) ? 1 : 0;
        // A reset is asked for, never un-asked.
        return (descriptor->field != WEB_SETTINGS_FIELD_THEME_RESET &&
                descriptor->field != WEB_SETTINGS_FIELD_MIN_THEME_RESET) ||
               *result == 1;
    }
    if (!cJSON_IsNumber(value)) return false;
    const double raw = value->valuedouble;
    /* Whole percentages only. A fractional slider position would be stored as
     * an integer anyway, and rounding one behind the user's back is how a page
     * ends up showing a value the device never took. */
    if (raw != (double)(int)raw) return false;
    const int number = (int)raw;
    if (descriptor->field == WEB_SETTINGS_FIELD_BRIGHTNESS) {
        if (number < WEB_SETTINGS_BRIGHTNESS_MIN ||
            number > WEB_SETTINGS_BRIGHTNESS_MAX) {
            return false;
        }
    } else if (descriptor->field == WEB_SETTINGS_FIELD_SCREENSAVER_BRIGHTNESS) {
        if (number < WEB_SETTINGS_IDLE_BRIGHTNESS_MIN ||
            number > WEB_SETTINGS_IDLE_BRIGHTNESS_MAX) {
            return false;
        }
    } else if (descriptor->field == WEB_SETTINGS_FIELD_WS2812_BRIGHTNESS) {
        if (number < 1 || number > 100) return false;
    } else if (descriptor->field == WEB_SETTINGS_FIELD_SCREENSAVER_SECONDS) {
        /* Off the device's own list or nothing: a page offering 45 would be
         * offering a value the knob could never land on again. */
        if (number <= 0 || !device_settings_screensaver_seconds_valid((unsigned int)number)) {
            return false;
        }
    } else if (descriptor->field == WEB_SETTINGS_FIELD_ALARM_DAYS ||
               descriptor->field == WEB_SETTINGS_FIELD_ALARM_OFF_DAYS) {
        /* Never empty, which is the state the whole feature is arranged to
         * make unreachable, and never a bit the week does not have. */
        if (number <= 0 || number > (int)ALARM_DAYS_ALL) return false;
    } else if (descriptor->field == WEB_SETTINGS_FIELD_VOLUME_STEP) {
        if (number < DEVICE_VOLUME_STEP_MIN || number > DEVICE_VOLUME_STEP_MAX) return false;
    } else if (descriptor->field == WEB_SETTINGS_FIELD_FM_GAIN) {
        if (number < DEVICE_FM_GAIN_DB_MIN || number > DEVICE_FM_GAIN_DB_MAX) return false;
    } else if (descriptor->field == WEB_SETTINGS_FIELD_BALANCE) {
        if (number < DEVICE_BALANCE_MIN || number > DEVICE_BALANCE_MAX) return false;
    } else if (descriptor->field == WEB_SETTINGS_FIELD_TONE_BASS ||
               descriptor->field == WEB_SETTINGS_FIELD_TONE_TREBLE) {
        // The one signed number here: a cut is as much a setting as a lift.
        if (number < DEVICE_TONE_DB_MIN || number > DEVICE_TONE_DB_MAX) return false;
    } else if (descriptor->field == WEB_SETTINGS_FIELD_ALARM_STATION) {
        if (number < 0 || number > DEVICE_ALARM_STATION_MAX) return false;
    } else if (number < 0 || number > 100) {
        return false;
    }
    *result = number;
    return true;
}

bool web_settings_parse(const char *body, size_t length,
                        web_settings_change_t *change)
{
    if (body == NULL || change == NULL || length == 0U ||
        length >= WEB_SETTINGS_BODY_MAX ||
        memchr(body, '\0', length) != NULL) {
        return false;
    }
    char raw[WEB_SETTINGS_BODY_MAX];
    memcpy(raw, body, length);
    raw[length] = '\0';

    cJSON *root = cJSON_Parse(raw);
    if (root == NULL) return false;
    bool ok = false;
    if (cJSON_IsObject(root)) {
        const cJSON *field = cJSON_GetObjectItemCaseSensitive(root, "field");
        const cJSON *value = cJSON_GetObjectItemCaseSensitive(root, "value");
        /* Exactly the two members, so a request carrying a third - a stale
         * field name from an older page, say - is refused instead of having
         * the part this build understands applied. */
        if (cJSON_GetArraySize(root) == 2 && cJSON_IsString(field) &&
            field->valuestring != NULL && value != NULL) {
            const field_descriptor_t *descriptor = descriptor_by_name(field->valuestring);
            if (descriptor != NULL) {
                *change = (web_settings_change_t){.field = descriptor->field};
                ok = parse_value(descriptor, value, change);
            }
        }
    }
    cJSON_Delete(root);
    return ok;
}

bool web_settings_apply(device_settings_t *settings,
                        const web_settings_change_t *change)
{
    if (settings == NULL || change == NULL) return false;
    switch (change->field) {
    case WEB_SETTINGS_FIELD_LANGUAGE:
        return device_settings_set_language(settings, (device_language_t)change->value);
    case WEB_SETTINGS_FIELD_HOME_SCREEN:
        return device_settings_set_home_screen(settings,
                                               (device_home_screen_t)change->value);
    case WEB_SETTINGS_FIELD_FEED_REVERSE:
        return device_settings_set_feed_reverse(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_POWER_RESTORE:
        return device_settings_set_power_restore(settings,
                                                 (device_power_restore_t)change->value);
    case WEB_SETTINGS_FIELD_SCROLL:
        return device_settings_set_scroll(settings, (device_scroll_t)change->value);
    case WEB_SETTINGS_FIELD_BUFFER_VIEW:
        return device_settings_set_buffer_view(settings,
                                               (device_buffer_view_t)change->value);
    case WEB_SETTINGS_FIELD_AUTOPLAY:
        return device_settings_set_autoplay(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_FILES_END:
        return device_settings_set_files_end(settings, (device_files_end_t)change->value);
    case WEB_SETTINGS_FIELD_YANDEX_MUSIC:
        return device_settings_set_yandex_music(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_DLNA:
        return device_settings_set_dlna(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_BT_OUTPUT:
        return device_settings_set_bt_output(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_FLIP_VERTICAL:
        return device_settings_set_flip_vertical(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_FLIP_HORIZONTAL:
        return device_settings_set_flip_horizontal(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_INVERT_COLORS:
        return device_settings_set_invert_colors(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_BRIGHTNESS:
        // The sensor's while it leads: the slider only shows its level then.
        if (settings->auto_brightness) return false;
        return device_settings_set_brightness(settings, (unsigned char)change->value);
    case WEB_SETTINGS_FIELD_WS2812_ENABLED:
        return device_settings_set_ws2812_enabled(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_WS2812_BRIGHTNESS:
        return device_settings_set_ws2812_brightness(settings, (unsigned char)change->value);
    case WEB_SETTINGS_FIELD_VOLUME:
        return device_settings_set_volume(settings, (unsigned char)change->value);
    case WEB_SETTINGS_FIELD_TIMEZONE:
        return device_settings_set_timezone(settings, change->text);
    case WEB_SETTINGS_FIELD_NTP_SERVER:
        return device_settings_set_ntp_server(settings, change->text);
    case WEB_SETTINGS_FIELD_DEVICE_NAME:
        return device_settings_set_device_name(settings, change->text);
    case WEB_SETTINGS_FIELD_WEATHER:
        return device_settings_set_weather_provider(settings,
                                                    (device_weather_provider_t)change->value);
    case WEB_SETTINGS_FIELD_WEATHER_LATITUDE:
        return device_settings_set_weather_latitude(settings, change->text);
    case WEB_SETTINGS_FIELD_WEATHER_LONGITUDE:
        return device_settings_set_weather_longitude(settings, change->text);
    case WEB_SETTINGS_FIELD_SCREENSAVER:
        return device_settings_set_screensaver(settings, (device_screensaver_t)change->value);
    case WEB_SETTINGS_FIELD_SCREENSAVER_SECONDS:
        return device_settings_set_screensaver_seconds(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_SCREENSAVER_BRIGHTNESS:
        return device_settings_set_screensaver_brightness(settings,
                                                          (unsigned char)change->value);
    case WEB_SETTINGS_FIELD_VOLUME_STEP:
        return device_settings_set_volume_step(settings, (unsigned char)change->value);
    case WEB_SETTINGS_FIELD_FM_GAIN:
        return device_settings_set_fm_gain(settings, change->value);
    case WEB_SETTINGS_FIELD_BALANCE:
        return device_settings_set_balance(settings, change->value);
    case WEB_SETTINGS_FIELD_STYLE:
        return device_settings_set_style(settings, (device_style_t)change->value);
    case WEB_SETTINGS_FIELD_THEME:
        return device_settings_set_theme(settings, (device_theme_t)change->value);
    case WEB_SETTINGS_FIELD_THEME_GROUND:
    case WEB_SETTINGS_FIELD_THEME_TEXT:
    case WEB_SETTINGS_FIELD_THEME_ARTIST:
    case WEB_SETTINGS_FIELD_THEME_SECONDARY:
    case WEB_SETTINGS_FIELD_THEME_DIM:
    case WEB_SETTINGS_FIELD_THEME_ACCENT:
    case WEB_SETTINGS_FIELD_THEME_SAVER:
    case WEB_SETTINGS_FIELD_THEME_SOURCE: {
        uint32_t rgb = 0U;
        if (!device_settings_parse_color(change->text, &rgb)) return false;
        return device_settings_set_theme_color(
            settings, (size_t)(change->field - WEB_SETTINGS_FIELD_THEME_GROUND), rgb);
    }
    case WEB_SETTINGS_FIELD_THEME_RESET:
        return change->value == 1 &&
               device_settings_set_theme_colors(settings, device_theme_default_colors);
    case WEB_SETTINGS_FIELD_MIN_THEME:
        return device_settings_set_min_theme(
            settings, change->value == 1 ? DEVICE_THEME_CUSTOM : DEVICE_THEME_STANDARD);
    case WEB_SETTINGS_FIELD_MIN_THEME_GROUND:
    case WEB_SETTINGS_FIELD_MIN_THEME_TEXT:
    case WEB_SETTINGS_FIELD_MIN_THEME_ARTIST:
    case WEB_SETTINGS_FIELD_MIN_THEME_STATION:
    case WEB_SETTINGS_FIELD_MIN_THEME_DIM:
    case WEB_SETTINGS_FIELD_MIN_THEME_ACCENT:
    case WEB_SETTINGS_FIELD_MIN_THEME_SPECTRUM: {
        uint32_t rgb = 0U;
        if (!device_settings_parse_color(change->text, &rgb)) return false;
        return device_settings_set_min_theme_color(
            settings, (size_t)(change->field - WEB_SETTINGS_FIELD_MIN_THEME_GROUND), rgb);
    }
    case WEB_SETTINGS_FIELD_MIN_THEME_RESET:
        return change->value == 1 &&
               device_settings_set_min_theme_colors(settings, device_min_theme_default_colors);
    case WEB_SETTINGS_FIELD_ALARM_ENABLED:
        return device_settings_set_alarm_enabled(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_ALARM_TIME: {
        uint8_t hour = 0U;
        uint8_t minute = 0U;
        if (!alarm_time_parse(change->text, &hour, &minute)) return false;
        return device_settings_set_alarm_time(settings, hour, minute);
    }
    case WEB_SETTINGS_FIELD_ALARM_DAYS:
        return device_settings_set_alarm_days(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_ALARM_STATION:
        return device_settings_set_alarm_station(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_ALARM_VOLUME:
        return device_settings_set_alarm_volume(settings, (unsigned char)change->value);
    case WEB_SETTINGS_FIELD_ALARM_SOURCE:
        // The choice's index: 0 "radio", 1 "fm", 2 "last", as alarm_source_t counts.
        return device_settings_set_alarm_source(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_ALARM_FM_STATION:
        return device_settings_set_alarm_fm_station(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_ALARM_OFF_ENABLED:
        return device_settings_set_alarm_off_enabled(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_ALARM_OFF_TIME: {
        uint8_t hour = 0U;
        uint8_t minute = 0U;
        if (!alarm_time_parse(change->text, &hour, &minute)) return false;
        return device_settings_set_alarm_off_time(settings, hour, minute);
    }
    case WEB_SETTINGS_FIELD_ALARM_OFF_DAYS:
        return device_settings_set_alarm_off_days(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_TONE_BASS:
        return device_settings_set_tone_bass(settings, change->value);
    case WEB_SETTINGS_FIELD_TONE_TREBLE:
        return device_settings_set_tone_treble(settings, change->value);
    case WEB_SETTINGS_FIELD_LOUDNESS:
        return device_settings_set_loudness(settings, (unsigned int)change->value);
    case WEB_SETTINGS_FIELD_LOUDNESS_TREBLE:
        return device_settings_set_loudness_treble(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_LEVEL_NORMALIZE:
        return device_settings_set_level_normalize(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_SPDIF_OUTPUT:
        return device_settings_set_spdif_output(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_SOFT_START:
        return device_settings_set_soft_start(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_RADIO_COVERS:
        return device_settings_set_radio_covers(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_SONG_ID:
        // The choice's index, as device_song_id_t counts.
        return device_settings_set_song_id(settings, (device_song_id_t)change->value);
    case WEB_SETTINGS_FIELD_AUTO_BRIGHTNESS:
        return device_settings_set_auto_brightness(settings, change->value != 0);
    case WEB_SETTINGS_FIELD_SCREENSAVER_WHEN:
        // The choice's index: 0 "always", 1 "idle", as device_screensaver_when_t counts.
        return device_settings_set_screensaver_when(settings,
                                                    (device_screensaver_when_t)change->value);
    case WEB_SETTINGS_FIELD_TIMER_OFF:
        // 0 "sleep", 1 "pause", as device_timer_off_t counts.
        return device_settings_set_timer_off(settings, (device_timer_off_t)change->value);
    case WEB_SETTINGS_FIELD_OPENWEATHERMAP_KEY:
        /* Not the card's: the handler routes it to the key file. */
        return false;
    default:
        return false;
    }
}

void web_settings_make_view(web_settings_view_t *view,
                            const device_settings_t *settings,
                            bool home_screen_available, bool yandex_available,
                            bool dlna_available, bool bt_available)
{
    if (view == NULL) return;
    if (settings == NULL) {
        *view = (web_settings_view_t){0};
        return;
    }
    *view = (web_settings_view_t){
        .language = (uint8_t)settings->language,
        .home_screen = (uint8_t)settings->home_screen,
        .feed_reverse = settings->feed_reverse,
        .power_restore = (uint8_t)settings->power_restore,
        .scroll = (uint8_t)settings->scroll,
        .buffer_view = (uint8_t)settings->buffer_view,
        .files_end = (uint8_t)settings->files_end,
        .volume = settings->volume,
        .brightness = settings->brightness,
        .ws2812_enabled = settings->ws2812_enabled,
        .ws2812_brightness = settings->ws2812_brightness,
        .autoplay = settings->autoplay,
        .yandex_music = settings->yandex_music,
        .dlna = settings->dlna,
        .bt_output = settings->bt_output,
        .flip_vertical = settings->flip_vertical,
        .flip_horizontal = settings->flip_horizontal,
        .invert_colors = settings->invert_colors,
        .volume_step = settings->volume_step,
        .fm_gain = (int8_t)settings->fm_gain,
        .balance = (int8_t)settings->balance,
        .theme = (uint8_t)settings->theme,
        .min_theme = (uint8_t)settings->min_theme,
        .style = (uint8_t)settings->style,
        .timezone = (uint8_t)device_timezone_index_of(settings->timezone),
        .weather = (uint8_t)settings->weather_provider,
        .screensaver = (uint8_t)settings->screensaver,
        .screensaver_seconds = settings->screensaver_seconds,
        .screensaver_brightness = settings->screensaver_brightness,
        .screensaver_when = (uint8_t)settings->screensaver_when,
        .alarm = settings->alarm,
        .alarm_off = settings->alarm_off,
        .timer_off = (uint8_t)settings->timer_off,
        .tone_bass = (int8_t)settings->tone_bass,
        .tone_treble = (int8_t)settings->tone_treble,
        .loudness = settings->loudness,
        .loudness_treble = settings->loudness_treble,
        .level_normalize = settings->level_normalize,
        .spdif_output = settings->spdif_output,
        .soft_start = settings->soft_start,
        .radio_covers = settings->radio_covers,
        .song_id = (uint8_t)settings->song_id,
        .auto_brightness = settings->auto_brightness,
        .home_screen_available = home_screen_available,
        .yandex_available = yandex_available,
        .dlna_available = dlna_available,
        .bt_available = bt_available,
        /* Nothing armed until the caller says otherwise: zero would be the
         * first function. */
        .remote_available = false,
        .fm_available = false,
        .spdif_available = false,
        .light_available = false,
#if defined(WS2812_COUNT) && WS2812_COUNT > 0
        .ws2812_available = true,
#else
        .ws2812_available = false,
#endif
        .sleep_available = false,
        .remote_learning = -1,
        .remote_revision = 0U,
    };
}

bool web_settings_view_equal(const web_settings_view_t *left,
                             const web_settings_view_t *right)
{
    if (left == right) return true;
    if (left == NULL || right == NULL) return false;
    /* Field by field rather than memcmp: every member happens to be one byte
     * today, and a field added later that is not would make a padding byte
     * decide whether the browser gets told. */
    return left->language == right->language &&
           left->home_screen == right->home_screen &&
           left->feed_reverse == right->feed_reverse &&
           left->power_restore == right->power_restore &&
           left->scroll == right->scroll &&
           left->buffer_view == right->buffer_view && left->files_end == right->files_end &&
           left->volume == right->volume &&
           left->brightness == right->brightness &&
           left->ws2812_enabled == right->ws2812_enabled &&
           left->ws2812_brightness == right->ws2812_brightness &&
           left->autoplay == right->autoplay &&
           left->yandex_music == right->yandex_music &&
           left->dlna == right->dlna && left->bt_output == right->bt_output &&
           left->flip_vertical == right->flip_vertical &&
           left->flip_horizontal == right->flip_horizontal &&
           left->invert_colors == right->invert_colors &&
           left->volume_step == right->volume_step && left->fm_gain == right->fm_gain &&
           left->balance == right->balance &&
           left->theme == right->theme && left->min_theme == right->min_theme &&
           left->style == right->style &&
           left->timezone == right->timezone && left->weather == right->weather &&
           left->screensaver == right->screensaver &&
           left->screensaver_seconds == right->screensaver_seconds &&
           left->screensaver_brightness == right->screensaver_brightness &&
           left->screensaver_when == right->screensaver_when &&
           left->timer_off == right->timer_off &&
           left->alarm.enabled == right->alarm.enabled &&
           left->alarm.hour == right->alarm.hour &&
           left->alarm.minute == right->alarm.minute &&
           left->alarm.days == right->alarm.days &&
           left->alarm.station == right->alarm.station &&
           left->alarm.volume == right->alarm.volume &&
           left->alarm.source == right->alarm.source &&
           left->alarm.fm_station == right->alarm.fm_station &&
           left->alarm_off.enabled == right->alarm_off.enabled &&
           left->alarm_off.hour == right->alarm_off.hour &&
           left->alarm_off.minute == right->alarm_off.minute &&
           left->alarm_off.days == right->alarm_off.days &&
           left->tone_bass == right->tone_bass && left->tone_treble == right->tone_treble &&
           left->loudness == right->loudness &&
           left->loudness_treble == right->loudness_treble &&
           left->level_normalize == right->level_normalize &&
           left->spdif_output == right->spdif_output &&
           left->soft_start == right->soft_start &&
           left->radio_covers == right->radio_covers &&
           left->song_id == right->song_id &&
           left->auto_brightness == right->auto_brightness &&
           left->home_screen_available == right->home_screen_available &&
           left->yandex_available == right->yandex_available &&
           left->dlna_available == right->dlna_available &&
           left->bt_available == right->bt_available &&
           left->remote_available == right->remote_available &&
           left->fm_available == right->fm_available &&
           left->spdif_available == right->spdif_available &&
           left->light_available == right->light_available &&
           left->ws2812_available == right->ws2812_available &&
           left->sleep_available == right->sleep_available &&
           left->sleep_at_power_on_available == right->sleep_at_power_on_available &&
           left->remote_learning == right->remote_learning &&
           left->remote_revision == right->remote_revision;
}

/* The id of the zone a view carries, or the default's when the card names one
 * this build does not have - the browser has to show a row that exists in the
 * list beside it, and "nothing selected" is not a time zone. */
static const char *view_timezone_id(const web_settings_view_t *view)
{
    const device_timezone_t *zone = device_timezone_at(view->timezone);
    return zone != NULL ? zone->id : DEVICE_TIMEZONE_DEFAULT_ID;
}

static void write_body(web_json_writer_t *writer, const web_settings_view_t *view)
{
    web_json_literal(writer, "\"language\":");
    web_json_string(writer, view->language == DEVICE_LANGUAGE_EN ? "en" : "ru");
    web_json_literal(writer, ",\"home_screen\":");
    web_json_string(writer,
                    view->home_screen == DEVICE_HOME_SCREEN_FEED ? "feed" : "text");
    web_json_literal(writer, ",\"feed_reverse\":");
    web_json_literal(writer, view->feed_reverse ? "true" : "false");
    static const char *const k_power_restore_names[] = {"off", "smart", "sleep"};
    web_json_literal(writer, ",\"power_restore\":");
    web_json_string(writer, k_power_restore_names[view->power_restore <= 2U ? view->power_restore
                                                                            : 0U]);
    web_json_literal(writer, ",\"scroll\":");
    web_json_string(writer, view->scroll == DEVICE_SCROLL_LEFT ? "left" : "bounce");
    web_json_literal(writer, ",\"buffer_view\":");
    web_json_string(writer,
                    view->buffer_view == DEVICE_BUFFER_VIEW_GRAPH ? "graph" : "text");
    web_json_literal(writer, ",\"autoplay\":");
    web_json_literal(writer, view->autoplay ? "true" : "false");
    web_json_literal(writer, ",\"files_end\":");
    web_json_string(writer, device_settings_files_end_name((device_files_end_t)view->files_end));
    web_json_literal(writer, ",\"yandex_music\":");
    web_json_literal(writer, view->yandex_music ? "true" : "false");
    web_json_literal(writer, ",\"dlna\":");
    web_json_literal(writer, view->dlna ? "true" : "false");
    web_json_literal(writer, ",\"bt_output\":");
    web_json_literal(writer, view->bt_output ? "true" : "false");
    web_json_literal(writer, ",\"flip_vertical\":");
    web_json_literal(writer, view->flip_vertical ? "true" : "false");
    web_json_literal(writer, ",\"flip_horizontal\":");
    web_json_literal(writer, view->flip_horizontal ? "true" : "false");
    web_json_literal(writer, ",\"invert_colors\":");
    web_json_literal(writer, view->invert_colors ? "true" : "false");
    web_json_literal(writer, ",\"brightness\":");
    web_json_format(writer, "%u", (unsigned)view->brightness);
    web_json_literal(writer, ",\"ws2812_enabled\":");
    web_json_literal(writer, view->ws2812_enabled ? "true" : "false");
    web_json_literal(writer, ",\"ws2812_brightness\":");
    web_json_format(writer, "%u", (unsigned)view->ws2812_brightness);
    web_json_literal(writer, ",\"volume_step\":");
    web_json_format(writer, "%u", (unsigned)view->volume_step);
    web_json_literal(writer, ",\"fm_gain\":");
    web_json_format(writer, "%d", (int)view->fm_gain);
    web_json_literal(writer, ",\"balance\":");
    web_json_format(writer, "%d", (int)view->balance);
    web_json_literal(writer, ",\"style\":");
    web_json_string(writer, view->style == DEVICE_STYLE_MINIMAL ? "minimal" : "standard");
    web_json_literal(writer, ",\"theme\":");
    web_json_string(writer, view->theme < sizeof(k_theme_names) / sizeof(k_theme_names[0])
                                ? k_theme_names[view->theme]
                                : k_theme_names[0]);
    web_json_literal(writer, ",\"min_theme\":");
    web_json_string(writer, view->min_theme == DEVICE_THEME_CUSTOM ? "custom" : "standard");
    web_json_literal(writer, ",\"volume\":");
    web_json_format(writer, "%u", (unsigned)view->volume);
    web_json_literal(writer, ",\"timezone\":");
    web_json_string(writer, view_timezone_id(view));
    web_json_literal(writer, ",\"weather\":");
    web_json_string(writer, weather_name(view->weather));
    web_json_literal(writer, ",\"screensaver\":");
    web_json_string(writer, screensaver_name(view->screensaver));
    web_json_literal(writer, ",\"screensaver_seconds\":");
    web_json_format(writer, "%u", (unsigned)view->screensaver_seconds);
    web_json_literal(writer, ",\"screensaver_brightness\":");
    web_json_format(writer, "%u", (unsigned)view->screensaver_brightness);
    web_json_literal(writer, ",\"screensaver_when\":");
    web_json_string(writer, view->screensaver_when == DEVICE_SCREENSAVER_WHEN_IDLE ? "idle"
                                                                                  : "always");
    web_json_literal(writer, ",\"timer_off\":");
    web_json_string(writer, view->timer_off == DEVICE_TIMER_OFF_PAUSE ? "pause" : "sleep");
    /* Flat members under the names the page posts back, the way every
     * other setting here reads: the page's field table is then one line per
     * row and needs no special case, and the player's indicator reads the two
     * it cares about straight out of the frame. */
    web_json_literal(writer, ",\"alarm_enabled\":");
    web_json_literal(writer, view->alarm.enabled ? "true" : "false");
    web_json_literal(writer, ",\"alarm_time\":");
    char alarm_time[6];
    alarm_time_format(alarm_time, sizeof(alarm_time), view->alarm.hour, view->alarm.minute);
    web_json_string(writer, alarm_time);
    web_json_literal(writer, ",\"alarm_days\":");
    web_json_format(writer, "%u", (unsigned)view->alarm.days);
    web_json_literal(writer, ",\"alarm_station\":");
    web_json_format(writer, "%u", (unsigned)view->alarm.station);
    web_json_literal(writer, ",\"alarm_volume\":");
    web_json_format(writer, "%u", (unsigned)view->alarm.volume);
    web_json_literal(writer, ",\"alarm_source\":");
    web_json_string(writer, alarm_source_name((alarm_source_t)view->alarm.source));
    web_json_literal(writer, ",\"alarm_fm_station\":");
    web_json_format(writer, "%u", (unsigned)view->alarm.fm_station);
    web_json_literal(writer, ",\"alarm_off_enabled\":");
    web_json_literal(writer, view->alarm_off.enabled ? "true" : "false");
    web_json_literal(writer, ",\"alarm_off_time\":");
    char off_time[6];
    alarm_time_format(off_time, sizeof(off_time), view->alarm_off.hour, view->alarm_off.minute);
    web_json_string(writer, off_time);
    web_json_literal(writer, ",\"alarm_off_days\":");
    web_json_format(writer, "%u", (unsigned)view->alarm_off.days);
    web_json_literal(writer, ",\"tone_bass\":");
    web_json_format(writer, "%d", (int)view->tone_bass);
    web_json_literal(writer, ",\"tone_treble\":");
    web_json_format(writer, "%d", (int)view->tone_treble);
    web_json_literal(writer, ",\"loudness\":");
    web_json_string(writer, view->loudness < sizeof(k_loudness_names) / sizeof(k_loudness_names[0])
                                ? k_loudness_names[view->loudness]
                                : k_loudness_names[0]);
    web_json_literal(writer, ",\"loudness_treble\":");
    web_json_literal(writer, view->loudness_treble ? "true" : "false");
    web_json_literal(writer, ",\"level_normalize\":");
    web_json_literal(writer, view->level_normalize ? "true" : "false");
    web_json_literal(writer, ",\"spdif_output\":");
    web_json_literal(writer, view->spdif_output ? "true" : "false");
    web_json_literal(writer, ",\"soft_start\":");
    web_json_literal(writer, view->soft_start ? "true" : "false");
    web_json_literal(writer, ",\"radio_covers\":");
    web_json_literal(writer, view->radio_covers ? "true" : "false");
    web_json_literal(writer, ",\"song_id\":");
    web_json_string(writer, view->song_id == DEVICE_SONG_ID_ALWAYS   ? "always"
                            : view->song_id == DEVICE_SONG_ID_REMOTE ? "remote"
                                                                     : "off");
    web_json_literal(writer, ",\"auto_brightness\":");
    web_json_literal(writer, view->auto_brightness ? "true" : "false");
    /* What this build has, not what it is set to: a switch for a source the
     * firmware was compiled without would change a value nothing reads. */
    web_json_literal(writer, ",\"available\":{\"home_screen\":");
    web_json_literal(writer, view->home_screen_available ? "true" : "false");
    web_json_literal(writer, ",\"yandex_music\":");
    web_json_literal(writer, view->yandex_available ? "true" : "false");
    web_json_literal(writer, ",\"dlna\":");
    web_json_literal(writer, view->dlna_available ? "true" : "false");
    web_json_literal(writer, ",\"bt_output\":");
    web_json_literal(writer, view->bt_available ? "true" : "false");
    web_json_literal(writer, ",\"remote\":");
    web_json_literal(writer, view->remote_available ? "true" : "false");
    web_json_literal(writer, ",\"fm\":");
    web_json_literal(writer, view->fm_available ? "true" : "false");
    web_json_literal(writer, ",\"spdif\":");
    web_json_literal(writer, view->spdif_available ? "true" : "false");
    web_json_literal(writer, ",\"light\":");
    web_json_literal(writer, view->light_available ? "true" : "false");
    web_json_literal(writer, ",\"ws2812\":");
    web_json_literal(writer, view->ws2812_available ? "true" : "false");
    web_json_literal(writer, ",\"sleep\":");
    web_json_literal(writer, view->sleep_available ? "true" : "false");
    web_json_literal(writer, ",\"sleep_at_power_on\":");
    web_json_literal(writer, view->sleep_at_power_on_available ? "true" : "false");
    web_json_literal(writer, "},\"remote_learning\":");
    if (view->remote_learning < 0) {
        web_json_literal(writer, "null");
    } else {
        web_json_format(writer, "%d", view->remote_learning);
    }
    web_json_literal(writer, ",\"remote_revision\":");
    web_json_format(writer, "%u", (unsigned)view->remote_revision);
    web_json_literal(writer, ",\"brightness_min\":");
    web_json_format(writer, "%d", WEB_SETTINGS_BRIGHTNESS_MIN);
    web_json_literal(writer, ",\"brightness_max\":");
    web_json_format(writer, "%d", WEB_SETTINGS_BRIGHTNESS_MAX);
    web_json_literal(writer, ",\"idle_brightness_min\":");
    web_json_format(writer, "%d", WEB_SETTINGS_IDLE_BRIGHTNESS_MIN);
    web_json_literal(writer, ",\"idle_brightness_max\":");
    web_json_format(writer, "%d", WEB_SETTINGS_IDLE_BRIGHTNESS_MAX);
    web_json_literal(writer, ",\"volume_step_min\":");
    web_json_format(writer, "%d", DEVICE_VOLUME_STEP_MIN);
    web_json_literal(writer, ",\"volume_step_max\":");
    web_json_format(writer, "%d", DEVICE_VOLUME_STEP_MAX);
    web_json_literal(writer, ",\"fm_gain_min\":");
    web_json_format(writer, "%d", DEVICE_FM_GAIN_DB_MIN);
    web_json_literal(writer, ",\"fm_gain_max\":");
    web_json_format(writer, "%d", DEVICE_FM_GAIN_DB_MAX);
    web_json_literal(writer, ",\"tone_min\":");
    web_json_format(writer, "%d", DEVICE_TONE_DB_MIN);
    web_json_literal(writer, ",\"tone_max\":");
    web_json_format(writer, "%d", DEVICE_TONE_DB_MAX);
    /* The waits the device offers, so the page's list is the device's and a
     * step added in the firmware is one line here and none on the page. */
    web_json_literal(writer, ",\"screensaver_seconds_choices\":[");
    for (size_t index = 0; index < DEVICE_SCREENSAVER_SECONDS_CHOICES; ++index) {
        if (index > 0) web_json_literal(writer, ",");
        web_json_format(writer, "%u", (unsigned)device_screensaver_seconds_choices[index]);
    }
    web_json_literal(writer, "]");
}

void web_settings_write(web_json_writer_t *writer,
                        const web_settings_view_t *view)
{
    if (writer == NULL) return;
    if (view == NULL) {
        web_json_invalidate(writer);
        return;
    }
    web_json_literal(writer, "{");
    write_body(writer, view);
    web_json_literal(writer, "}");
}

size_t web_settings_serialize(char *output, size_t output_size,
                              const web_settings_view_t *view,
                              const web_settings_document_t *document)
{
    web_json_writer_t writer;
    web_json_init(&writer, output, output_size, output_size);
    if (view == NULL || document == NULL) return 0U;
    /* Out of the document being written rather than off the card: the zone
     * names have to be in the same language as the labels beside them. */
    const device_language_t language = (device_language_t)view->language;
    web_json_literal(&writer, "{");
    write_body(&writer, view);
    /* Only in the document, not in the live diff: a time server and a pair of
     * coordinates are typed once in a device's life, and the zone list never
     * changes at all. All would otherwise be compared on every pass and kept
     * per queued frame. */
    web_json_literal(&writer, ",\"ntp_server\":");
    web_json_string(&writer, document->ntp_server == NULL ? "" : document->ntp_server);
    web_json_literal(&writer, ",\"device_name\":");
    web_json_string(&writer, document->device_name == NULL ? "" : document->device_name);
    web_json_literal(&writer, ",\"device_name_default\":");
    web_json_string(&writer, document->device_name_default == NULL ? "" : document->device_name_default);
    web_json_literal(&writer, ",\"weather_latitude\":");
    web_json_string(&writer,
                    document->weather_latitude == NULL ? "" : document->weather_latitude);
    web_json_literal(&writer, ",\"weather_longitude\":");
    web_json_string(&writer,
                    document->weather_longitude == NULL ? "" : document->weather_longitude);
    /* Not a setting either, and for a different reason: it is not written to
     * the card at all. It travels with the settings because the page that
     * sets it is this one. */
    web_json_literal(&writer, ",\"sleep\":{\"minutes\":");
    web_json_format(&writer, "%u", (unsigned)document->sleep_minutes);
    web_json_literal(&writer, "}");
    /* Whether, never what: the key is a secret and the page has no need of
     * it beyond knowing there is one. */
    web_json_literal(&writer, ",\"openweathermap_key_set\":");
    web_json_literal(&writer, document->openweathermap_key_set ? "true" : "false");
    web_json_literal(&writer, ",\"weather_state\":");
    web_json_string(&writer, document->weather_state == NULL ? "off" : document->weather_state);
    web_json_literal(&writer, ",\"weather_http_status\":");
    web_json_format(&writer, "%d", document->weather_http_status);
    if (document->weather_valid) {
        web_json_literal(&writer, ",\"weather_report\":{\"temperature\":");
        web_json_format(&writer, "%d", document->weather_temperature);
        web_json_literal(&writer, ",\"icon\":");
        web_json_string(&writer, document->weather_icon == NULL ? "none" : document->weather_icon);
        web_json_literal(&writer, "}");
    } else {
        web_json_literal(&writer, ",\"weather_report\":null");
    }
    /* Lower case, because that is what an <input type="color"> holds and
     * gives back: the page compares what it shows with what arrives. */
    if (document->theme_colors != NULL) {
        for (size_t index = 0U; index < DEVICE_THEME_COLORS; ++index) {
            char color[8];
            snprintf(color, sizeof(color), "#%06x", (unsigned)(document->theme_colors[index] & 0xFFFFFFU));
            web_json_literal(&writer, ",\"");
            web_json_literal(&writer, k_theme_color_names[index]);
            web_json_literal(&writer, "\":");
            web_json_string(&writer, color);
        }
    }
    if (document->min_theme_colors != NULL) {
        for (size_t index = 0U; index < DEVICE_MIN_THEME_COLORS; ++index) {
            char color[8];
            snprintf(color, sizeof(color), "#%06x",
                     (unsigned)(document->min_theme_colors[index] & 0xFFFFFFU));
            web_json_literal(&writer, ",\"");
            web_json_literal(&writer, k_min_theme_color_names[index]);
            web_json_literal(&writer, "\":");
            web_json_string(&writer, color);
        }
    }
    web_json_literal(&writer, ",\"timezones\":[");
    for (size_t index = 0U; index < device_timezone_count(); ++index) {
        const device_timezone_t *const zone = device_timezone_at(index);
        if (index > 0U) web_json_literal(&writer, ",");
        web_json_literal(&writer, "{\"id\":");
        web_json_string(&writer, zone->id);
        web_json_literal(&writer, ",\"label\":");
        web_json_string(&writer, device_timezone_label(zone, language));
        web_json_literal(&writer, "}");
    }
    web_json_literal(&writer, "]}");
    if (!web_json_valid(&writer)) {
        web_json_truncate(&writer);
        return 0U;
    }
    return web_json_length(&writer);
}
