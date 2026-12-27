#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device_settings.h"
#include "web_json.h"

/* The device settings, as the browser sees them.
 *
 * The on-device settings screen and this speak to the same settings.csv
 * through the same device_settings setters, so neither is the owner: the UI
 * task holds a copy it read at startup and has to be told when the other one
 * writes - see device_settings_take_changed().
 *
 * Parsing and serialising live here rather than in web_server.c so the host
 * tests can reach them; the handler is left with the file read, the write and
 * the notification. */

/* Mirrors UI_SETTINGS_BRIGHTNESS_MIN/MAX in ui_settings_model.h, deliberately
 * duplicated rather than pulled in: the reason for the window is the panel -
 * unreadable below about ten, and zero looks like a dead device - so the web
 * slider has to stop where the knob does, but this component has no business
 * depending on the on-device screen.
 *
 * Duplicated, so both have to be changed together: raising the panel's top to
 * 100 on its own left this validator refusing the value the knob could now
 * reach, and the page - which takes its slider's range from the document this
 * writes - went on offering 90. */
#define WEB_SETTINGS_BRIGHTNESS_MIN 10
#define WEB_SETTINGS_BRIGHTNESS_MAX 100
/* Likewise UI_SETTINGS_IDLE_BRIGHTNESS_MIN/MAX: the screensaver's level runs
 * lower, since a glow in a dark room is what dimming is for. */
#define WEB_SETTINGS_IDLE_BRIGHTNESS_MIN 5
#define WEB_SETTINGS_IDLE_BRIGHTNESS_MAX 50

typedef enum {
    WEB_SETTINGS_FIELD_LANGUAGE = 0,
    WEB_SETTINGS_FIELD_HOME_SCREEN,
    WEB_SETTINGS_FIELD_SCROLL,
    WEB_SETTINGS_FIELD_BUFFER_VIEW,
    WEB_SETTINGS_FIELD_AUTOPLAY,
    WEB_SETTINGS_FIELD_FILES_END,
    WEB_SETTINGS_FIELD_YANDEX_MUSIC,
    WEB_SETTINGS_FIELD_DLNA,
    WEB_SETTINGS_FIELD_BT_OUTPUT,
    WEB_SETTINGS_FIELD_FLIP_VERTICAL,
    WEB_SETTINGS_FIELD_FLIP_HORIZONTAL,
    WEB_SETTINGS_FIELD_INVERT_COLORS,
    WEB_SETTINGS_FIELD_BRIGHTNESS,
    WEB_SETTINGS_FIELD_WS2812_ENABLED,
    WEB_SETTINGS_FIELD_WS2812_BRIGHTNESS,
    WEB_SETTINGS_FIELD_VOLUME,
    WEB_SETTINGS_FIELD_TIMEZONE,
    WEB_SETTINGS_FIELD_NTP_SERVER,
    WEB_SETTINGS_FIELD_DEVICE_NAME,
    WEB_SETTINGS_FIELD_WEATHER,
    WEB_SETTINGS_FIELD_WEATHER_LATITUDE,
    WEB_SETTINGS_FIELD_WEATHER_LONGITUDE,
    WEB_SETTINGS_FIELD_SCREENSAVER,
    WEB_SETTINGS_FIELD_SCREENSAVER_SECONDS,
    WEB_SETTINGS_FIELD_SCREENSAVER_BRIGHTNESS,
    WEB_SETTINGS_FIELD_VOLUME_STEP,
    // FM against the other sources, dB; signed like the tone controls.
    WEB_SETTINGS_FIELD_FM_GAIN,
    // A step left (negative) or right of the middle.
    WEB_SETTINGS_FIELD_BALANCE,
    // As device_style_t; the panel follows it after a restart.
    WEB_SETTINGS_FIELD_STYLE,
    /* The theme, and the custom theme's eight colours as "#RRGGBB" in the
     * order the device stores them - their values follow, so the field for
     * colour N is THEME_GROUND + N. The reset puts all eight back to the
     * standard theme's and takes `true` only. */
    WEB_SETTINGS_FIELD_THEME,
    WEB_SETTINGS_FIELD_THEME_GROUND,
    WEB_SETTINGS_FIELD_THEME_TEXT,
    WEB_SETTINGS_FIELD_THEME_ARTIST,
    WEB_SETTINGS_FIELD_THEME_SECONDARY,
    WEB_SETTINGS_FIELD_THEME_DIM,
    WEB_SETTINGS_FIELD_THEME_ACCENT,
    WEB_SETTINGS_FIELD_THEME_SAVER,
    WEB_SETTINGS_FIELD_THEME_SOURCE,
    WEB_SETTINGS_FIELD_THEME_RESET,
    /* The minimal style's own theme the same way: "standard" or "custom",
     * its seven colours, and a reset. */
    WEB_SETTINGS_FIELD_MIN_THEME,
    WEB_SETTINGS_FIELD_MIN_THEME_GROUND,
    WEB_SETTINGS_FIELD_MIN_THEME_TEXT,
    WEB_SETTINGS_FIELD_MIN_THEME_ARTIST,
    WEB_SETTINGS_FIELD_MIN_THEME_STATION,
    WEB_SETTINGS_FIELD_MIN_THEME_DIM,
    WEB_SETTINGS_FIELD_MIN_THEME_ACCENT,
    WEB_SETTINGS_FIELD_MIN_THEME_SPECTRUM,
    WEB_SETTINGS_FIELD_MIN_THEME_RESET,
    /* The alarm clock, one row per request like everything else here. The
     * time is text because "07:30" is what an <input type="time"> hands over
     * and what settings.csv stores; the days are the bitmask out of
     * alarm_schedule.h, and zero is refused the whole way down. */
    WEB_SETTINGS_FIELD_ALARM_ENABLED,
    WEB_SETTINGS_FIELD_ALARM_TIME,
    WEB_SETTINGS_FIELD_ALARM_DAYS,
    WEB_SETTINGS_FIELD_ALARM_STATION,
    WEB_SETTINGS_FIELD_ALARM_VOLUME,
    /* What it plays - "radio" or "fm" - and the FM preset; and the
     * switch-off, a switch and its own time. */
    WEB_SETTINGS_FIELD_ALARM_SOURCE,
    WEB_SETTINGS_FIELD_ALARM_FM_STATION,
    WEB_SETTINGS_FIELD_ALARM_OFF_ENABLED,
    WEB_SETTINGS_FIELD_ALARM_OFF_TIME,
    WEB_SETTINGS_FIELD_ALARM_OFF_DAYS,
    /* The tone controls in dB, DEVICE_TONE_DB_MIN..MAX; loudness as
     * "off"/"weak"/"medium"/"strong", and whether it lifts the treble too. */
    WEB_SETTINGS_FIELD_TONE_BASS,
    WEB_SETTINGS_FIELD_TONE_TREBLE,
    WEB_SETTINGS_FIELD_LOUDNESS,
    WEB_SETTINGS_FIELD_LOUDNESS_TREBLE,
    // One station as loud as the next.
    WEB_SETTINGS_FIELD_LEVEL_NORMALIZE,
    // The sound on S/PDIF instead of the DAC.
    WEB_SETTINGS_FIELD_SPDIF_OUTPUT,
    // A new station rising from silence.
    WEB_SETTINGS_FIELD_SOFT_START,
    WEB_SETTINGS_FIELD_RADIO_COVERS,
    WEB_SETTINGS_FIELD_SONG_ID,
    // The backlight following the light sensor.
    WEB_SETTINGS_FIELD_AUTO_BRIGHTNESS,
    WEB_SETTINGS_FIELD_SCREENSAVER_WHEN,
    // What the sleep timer and the switch-off alarm end in.
    WEB_SETTINGS_FIELD_TIMER_OFF,
    WEB_SETTINGS_FIELD_FEED_REVERSE,
    WEB_SETTINGS_FIELD_POWER_RESTORE,
    /* Not a device setting at all - a secret that goes to its own file - but
     * it arrives on the same page in the same shape, so it is parsed here and
     * routed by the handler: web_settings_apply() refuses it. */
    WEB_SETTINGS_FIELD_OPENWEATHERMAP_KEY,
} web_settings_field_t;

/* Room for the longest text a request may carry - a host name or a key, both
 * sixty-four - with a byte to notice one that is longer rather than storing
 * half of it. */
#define WEB_SETTINGS_TEXT_MAX 65

typedef struct {
    web_settings_field_t field;
    /* The enum ordinal for a choice, 0 or 1 for a switch, a percentage for
     * the two numbers. Validated at parse time, so an applier never has to
     * range-check again. */
    int value;
    /* The text fields - the zone id, the time server, the two coordinates and
     * the key - and empty for every other. Text rather than another ordinal
     * because none is a closed set the page and the device could agree on by
     * position: the zone list grows in the firmware, and a host name is
     * whatever the user has. */
    char text[WEB_SETTINGS_TEXT_MAX];
} web_settings_change_t;

/* One field per request, the way one press changes one row on the device.
 * A request naming several would have to report which of them failed to
 * reach the card, and there is no shape for that answer here. */
bool web_settings_parse(const char *body, size_t length,
                        web_settings_change_t *change);

/* Writes the change into `settings` and through it into settings.csv. False
 * when the card refused the write, which is what the handler reports as a
 * failure rather than a bad request. */
bool web_settings_apply(device_settings_t *settings,
                        const web_settings_change_t *change);

/* Everything the browser is shown, and nothing else.
 *
 * Small on purpose: the WebSocket broadcaster keeps one of these per queued
 * frame and compares it against the last one sent on every pass, and a whole
 * device_settings_t carries a 256-byte resume path that the web never sees.
 *
 * The `*_available` flags say whether this build has the rows at all, so the
 * page can hide what the device screen hides instead of offering a switch that
 * changes nothing. */
typedef struct web_settings_view {
    uint8_t language;
    uint8_t home_screen;
    bool feed_reverse;
    // device_power_restore_t: 0 off, 1 SmartStart, 2 asleep at power-on.
    uint8_t power_restore;
    uint8_t scroll;
    uint8_t buffer_view;
    uint8_t files_end;
    uint8_t volume;
    uint8_t brightness;
    bool ws2812_enabled;
    uint8_t ws2812_brightness;
    bool autoplay;
    bool yandex_music;
    bool dlna;
    bool bt_output;
    bool flip_vertical;
    bool flip_horizontal;
    bool invert_colors;
    /* Volume percent per encoder detent. */
    uint8_t volume_step;
    // The FM level, dB.
    int8_t fm_gain;
    // DEVICE_BALANCE_MIN..MAX.
    int8_t balance;
    /* As device_theme_t. Live, since the panel's own row changes it; the
     * custom colours are not - see the document. */
    uint8_t theme;
    // The minimal style's, as device_theme_t: standard or custom.
    uint8_t min_theme;
    // As device_style_t: the one chosen, not the one the panel is built in.
    uint8_t style;
    /* The zone as its row in device_timezone.h rather than its id: this view
     * is kept per queued WebSocket frame and compared on every pass, and a
     * string here would cost every frame the whole id. Past the end means the
     * card names a zone this build does not have. */
    uint8_t timezone;
    /* The weather service, as device_weather_provider_t. The coordinates and
     * the key stay out of the live diff with the time server: typed once. */
    uint8_t weather;
    /* The screensaver as device_screensaver_t, its wait in seconds - one of
     * the six the device offers - and its idle backlight. */
    uint8_t screensaver;
    uint16_t screensaver_seconds;
    uint8_t screensaver_brightness;
    // device_screensaver_when_t: 0 from the last touch, 1 only while nothing plays.
    uint8_t screensaver_when;
    /* The alarm as it is set. In the live diff rather than in the document
     * beside the time server: the player page carries an indicator for it, and
     * a change made on one phone has to reach the other one - six bytes is
     * what that costs per queued frame. It goes out as five flat members named
     * the way they are posted back, not as an object. */
    alarm_config_t alarm;
    alarm_off_t alarm_off;
    // device_timer_off_t: 0 deep sleep, 1 the sound paused and the rest running.
    uint8_t timer_off;
    int8_t tone_bass;
    int8_t tone_treble;
    uint8_t loudness;
    bool loudness_treble;
    bool level_normalize;
    bool spdif_output;
    bool soft_start;
    bool radio_covers;
    // device_song_id_t.
    uint8_t song_id;
    bool auto_brightness;
    bool home_screen_available;
    bool yandex_available;
    bool dlna_available;
    /* The module is on the board and answering: the output switch and the
     * speaker list mean something. */
    bool bt_available;
    /* The remote control: whether a receiver is on this board, which function
     * is waiting to learn a key (-1 for none), and a number that moves on
     * every change to the table - the table itself is GET /api/remote, and
     * the page fetches it again when this moves. Filled by the caller after
     * make_view, which knows nothing of the receiver. */
    bool remote_available;
    /* The FM tuner, for the section that scans and keeps its presets; filled
     * by the same caller. */
    bool fm_available;
    // An S/PDIF output on the board; filled by the same caller.
    bool spdif_available;
    /* A light sensor in the wiring; filled by the same caller, which also
     * puts the level the sensor chose into `brightness` while it leads. */
    bool light_available;
    bool ws2812_available;
    /* A button or a receiver that can wake the board from deep sleep: what
     * the power-cut switch needs before it can be offered. Filled by the
     * same caller. */
    bool sleep_available;
    /* A way back that is sure to work, which asleep at every power-on needs
     * before it can be offered: see board_deep_sleep_sure_wake(). */
    bool sleep_at_power_on_available;
    int remote_learning;
    uint32_t remote_revision;
} web_settings_view_t;

void web_settings_make_view(web_settings_view_t *view,
                            const device_settings_t *settings,
                            bool home_screen_available, bool yandex_available,
                            bool dlna_available, bool bt_available);
bool web_settings_view_equal(const web_settings_view_t *left,
                             const web_settings_view_t *right);

/* The settings object, braces included. Shared by the REST document and the
 * WebSocket section so the two cannot drift into describing the same values
 * differently. */
void web_settings_write(web_json_writer_t *writer,
                        const web_settings_view_t *view);

/* The part of the document that is typed once and never diffed: the time
 * server, the weather's coordinates, and whether a key is on file - never the
 * key itself. */
typedef struct {
    const char *ntp_server;
    /* The name as stored - empty for the built-in one - and the built-in one
     * itself, for the field's placeholder. */
    const char *device_name;
    const char *device_name_default;
    const char *weather_latitude;
    const char *weather_longitude;
    bool openweathermap_key_set;
    /* What the weather task last said, as the page shows it beside the
     * picker: "off", "no_key", "waiting", "ok", "failed", plus the HTTP status
     * of a failure and the reading, when there is one. */
    const char *weather_state;
    int weather_http_status;
    bool weather_valid;
    int weather_temperature;
    const char *weather_icon;
    /* The sleep timer, which is not a setting and is not on the card - see
     * sleep_timer.h - but arrives on this page because this is where it is
     * set. Minutes, zero when none is running. */
    uint16_t sleep_minutes;
    /* The custom theme's eight colours, DEVICE_THEME_COLORS of them, or NULL
     * to leave them out. Here rather than in the live diff: they are set from
     * this page, by one person at a time, and would cost every queued frame
     * twenty-four bytes. */
    const uint32_t *theme_colors;
    // The minimal style's six, DEVICE_MIN_THEME_COLORS of them, or NULL.
    const uint32_t *min_theme_colors;
} web_settings_document_t;

/* The same object as a standalone document, plus what is not worth a place in
 * the live diff: the fields above, which change once in a device's life, and
 * the list of zones to choose from, which does not change at all. The list is
 * sent rather than written into the page so that adding a zone is one line of
 * firmware and the two cannot describe different sets.
 *
 * Returns the length written, or 0 when the buffer was too small - in which
 * case nothing usable is left in it. */
size_t web_settings_serialize(char *output, size_t output_size,
                              const web_settings_view_t *view,
                              const web_settings_document_t *document);
