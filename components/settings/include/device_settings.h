#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "alarm_schedule.h"
#include "device_language.h"
#include "device_timezone.h"

typedef enum {
    DEVICE_HOME_SCREEN_TEXT = 0,
    DEVICE_HOME_SCREEN_FEED,
} device_home_screen_t;

/* How a line too long for its box is animated. The names are the UI's, not
 * LVGL's: neither maps to one of its long modes. */
typedef enum {
    DEVICE_SCROLL_BOUNCE = 0,
    DEVICE_SCROLL_LEFT,
} device_scroll_t;

/* How the player screen shows what the input buffer holds: the reading as a
 * percentage, or a strip of bars that keeps the last few seconds of it. The
 * number answers "how much is held right now" and the graph answers "is it
 * holding steady", which is the question a dropout is an answer to. */
typedef enum {
    DEVICE_BUFFER_VIEW_TEXT = 0,
    DEVICE_BUFFER_VIEW_GRAPH,
} device_buffer_view_t;

/* What the file player does when the last track of a folder has played:
 * stop there, go round to the first one again, or go on into the next folder
 * of the drive. Stop is what it always did, and stays the default - a device
 * that goes quiet at the end of an album is the one nobody is surprised by. */
/* What a power-on does - see power_restore below. */
typedef enum {
    DEVICE_POWER_RESTORE_OFF = 0,
    // SmartStart: carry on as before the power cut.
    DEVICE_POWER_RESTORE_SMART,
    /* Asleep at every power-on, so a power back at night does not start the
     * radio aloud. Asked for on the forum. A brownout too: power coming back
     * in flickers can start the chip as one. */
    DEVICE_POWER_RESTORE_SLEEP,
} device_power_restore_t;

typedef enum {
    DEVICE_FILES_END_STOP = 0,
    DEVICE_FILES_END_REPEAT,
    DEVICE_FILES_END_NEXT_FOLDER,
} device_files_end_t;

/* Where the panel's weather comes from, if anywhere. Three services rather
 * than one because they fail differently: Open-Meteo needs no key and answers
 * over plain HTTP, wttr.in is a proxy that answers 503 under load, and
 * OpenWeatherMap wants an account key - which one is reachable from a given
 * network is not something the firmware can know. The key itself is not a
 * setting: it is a secret and lives in its own file, like the Yandex token. */
typedef enum {
    DEVICE_WEATHER_OFF = 0,
    DEVICE_WEATHER_OPEN_METEO,
    DEVICE_WEATHER_WTTR,
    DEVICE_WEATHER_OPENWEATHERMAP,
} device_weather_provider_t;

/* What the panel does after a while with nobody at the knob. Off leaves it
 * alone; dim takes the backlight down to the idle level; blank turns it off;
 * clock turns it off and floats the time across a black screen instead. The
 * two numbers beside it - after how long, and how bright - are shared by the
 * modes that use them, so there is one wait and one level to set, not three.
 *
 * Any input wakes the panel. In the two modes that hide the screen the waking
 * press is swallowed: nobody can see what they are about to press. */
typedef enum {
    DEVICE_SCREENSAVER_OFF = 0,
    DEVICE_SCREENSAVER_DIM,
    DEVICE_SCREENSAVER_BLANK,
    DEVICE_SCREENSAVER_CLOCK,
    /* The same clock standing still in the middle of the panel, asked for on
     * the forum (2026-12-23): a TFT does not burn in, and a clock that is
     * always in one place is read at a glance. Next to the drifting one, so
     * a click on the device's row reaches it from there. */
    DEVICE_SCREENSAVER_CLOCK_STILL,
    /* The panel dark but for the clock and the full weather: the readings
     * and three days, in colour (see ui_weather_saver.h). */
    DEVICE_SCREENSAVER_WEATHER,
} device_screensaver_t;

/* When the wait counts: from the last touch, as it always did, or only while
 * nothing plays - a radio playing on a shelf keeps its screen, and the
 * screen rests once the music has stopped and the wait has run out. */
typedef enum {
    DEVICE_SCREENSAVER_ALWAYS = 0,
    DEVICE_SCREENSAVER_WHEN_IDLE,
} device_screensaver_when_t;

/* Internet radio telling the song by its sound (song_id.h): never; only
 * when the remote's "What's playing?" asks; or all the time on a station
 * that names no song, and for a title no catalogue has a cover for. Ден's
 * three, 2026-12-26. */
typedef enum {
    DEVICE_SONG_ID_OFF = 0,
    DEVICE_SONG_ID_REMOTE,
    DEVICE_SONG_ID_ALWAYS,
} device_song_id_t;

/* What the sleep timer and the switch-off alarm do once their fade is over:
 * go to deep sleep as they always did, or pause the sound and leave the rest
 * running - the clock or the weather on the panel round the clock, which a
 * sleeping board cannot show. The sleep button stays a switch-off either
 * way: it is pressed to turn the radio off, and in the pause mode it is the
 * only way left to do that. */
typedef enum {
    DEVICE_TIMER_OFF_SLEEP = 0,
    DEVICE_TIMER_OFF_PAUSE,
} device_timer_off_t;

/* The panel's colours, see ui_theme.h. Stored by name, so a card from a
 * build that knows more themes reads here as the standard one rather than as
 * a number that means something else. */
typedef enum {
    DEVICE_THEME_STANDARD = 0,
    DEVICE_THEME_CONTRAST,
    DEVICE_THEME_CUSTOM,
} device_theme_t;

/* How the screens are drawn: the look the device has always had, or the
 * minimal one - black, greys and one amber accent, Roboto Condensed, a
 * segmented spectrum (Ден, 2026-12-15). Read once at boot and only the chosen
 * style's screens are built, so a change takes effect after a restart: two
 * sets of screens side by side would not fit the LVGL pool. Stored by name,
 * like the theme. */
typedef enum {
    DEVICE_STYLE_STANDARD = 0,
    DEVICE_STYLE_MINIMAL,
} device_style_t;

/* The custom theme: seven colours, 0xRRGGBB, in ui_theme.h's role order -
 * ground, text, artist, secondary, dim, accent, screensaver ground. Until
 * someone sets them they are the standard theme's, so choosing Custom first
 * shows the panel as it was and every change is a step away from something
 * known. Kept in one key so that a reset is one write and the seven cannot be
 * half changed. */
#define DEVICE_THEME_COLORS 8U
extern const uint32_t device_theme_default_colors[DEVICE_THEME_COLORS];

/* The minimal style's own theme, apart from the classic one so that neither
 * moves the other (Ден, 2026-12-16): standard or custom, no contrast, and
 * seven colours - ground, text, performer, station, dim, accent, spectrum -
 * in ui_theme.h's minimal role order. Keys min_theme and min_theme_custom. */
#define DEVICE_MIN_THEME_COLORS 7U
extern const uint32_t device_min_theme_default_colors[DEVICE_MIN_THEME_COLORS];

/* The waits offered, in seconds. A closed list rather than a free number: the
 * knob steps through it, and a page has to offer the same steps or the two
 * would show values the other cannot set. */
#define DEVICE_SCREENSAVER_SECONDS_CHOICES 6
extern const unsigned short device_screensaver_seconds_choices[DEVICE_SCREENSAVER_SECONDS_CHOICES];
#define DEVICE_SCREENSAVER_SECONDS_DEFAULT 60
/* The idle backlight before anyone sets it: readable in a dark room and
 * plainly dimmer than the 50 the panel comes up at. */
#define DEVICE_SCREENSAVER_BRIGHTNESS_DEFAULT 20

typedef enum {
    DEVICE_LAST_SOURCE_NONE = 0,
    DEVICE_LAST_SOURCE_INTERNET_RADIO,
    DEVICE_LAST_SOURCE_USB,
    DEVICE_LAST_SOURCE_SD,
    DEVICE_LAST_SOURCE_YANDEX,
    DEVICE_LAST_SOURCE_DLNA,
    /* The phone's own source. Nothing is resumed for it - there is no track to
     * start and no list to open - but the screen is, because that screen is the
     * whole of this source: a device left waiting for a phone should come back
     * waiting for a phone. */
    DEVICE_LAST_SOURCE_BLUETOOTH,
    /* The tuner, which comes back on its own frequency (fm_frequency). */
    DEVICE_LAST_SOURCE_FM,
} device_last_source_t;

#define DEVICE_SETTINGS_PATH "/littlefs/config/settings.csv"
#define DEVICE_SETTINGS_PATH_MAX 128
/* Long enough for a full path on either volume; the CSV value field caps at
 * 256. The volume is part of the path, which is what tells a resume point on
 * the card from one on the drive. */
#define DEVICE_LAST_FILE_MAX 256
/* The Yandex station to come back to, as the three strings starting one takes.
 *
 * Not the row it sat on: the dashboard is fetched from the account and can
 * come back in a different order, or a station short - a remembered row would
 * then resume whatever had moved into it. Not the id alone either, because
 * the dashboard is what turns an id into a name and an idForFrom, and waiting
 * for that fetch before any sound is most of what autoplay is for.
 *
 * Sized here rather than from yandex_catalog.h: this layer stores strings and
 * knows nothing about Yandex. The sizes are checked against that header where
 * the two meet - see player_control.c. */
#define DEVICE_LAST_YANDEX_ID_MAX 48
#define DEVICE_LAST_YANDEX_NAME_MAX 96
#define DEVICE_LAST_YANDEX_FROM_MAX 48
/* The three in one settings.csv value, tab-separated. Under the file's own
 * 256-byte cap on a value, which is what makes one key possible at all. */
#define DEVICE_LAST_YANDEX_PACKED_MAX \
    (DEVICE_LAST_YANDEX_ID_MAX + DEVICE_LAST_YANDEX_NAME_MAX + DEVICE_LAST_YANDEX_FROM_MAX + 2)
/* Where on a media server to come back to: which server, which container, and
 * which track inside it.
 *
 * The server is its UUID, not the row it sat on - servers answer a search in
 * whatever order they happen to reply, so a row means nothing tomorrow. The
 * container and the track are the server's own object ids, which are opaque
 * and only ever handed back to it; they can go stale when a library is
 * re-scanned, and the resume falls back a step at a time when they do.
 *
 * Sized here rather than from the dlna headers, the way the Yandex fields are:
 * this layer stores strings and knows nothing about UPnP. The sizes are
 * checked against those headers where the two meet - see dlna_source.c. */
#define DEVICE_BT_SPEAKER_NAME_MAX 48
/* The speakers the device has sent to, newest first, so the page can offer
 * them without a scan: a person with a speaker and a pair of headphones
 * switches between the two. Packed into one settings.csv value as
 * "address<TAB>name|address<TAB>name", which is why a name may hold neither
 * character, and capped where the value's 256 bytes run out. */
#define DEVICE_BT_SPEAKERS_MAX 5
#define DEVICE_BT_SPEAKERS_PACKED_MAX 256
#define DEVICE_LAST_DLNA_SERVER_MAX 64
#define DEVICE_LAST_DLNA_ID_MAX 64
/* The three in one settings.csv value, tab-separated, under the file's own
 * 256-byte cap on a value. */
#define DEVICE_LAST_DLNA_PACKED_MAX \
    (DEVICE_LAST_DLNA_SERVER_MAX + 2 * DEVICE_LAST_DLNA_ID_MAX + 2)
/* What to write above the listing when it is opened again. Its own key rather
 * than a fourth field, because the three above already fill most of a value
 * and a title is 128 bytes on its own. Nothing breaks if a power cut leaves it
 * behind the others: a heading is what the screen says, not where the music
 * comes from. */
#define DEVICE_LAST_DLNA_TITLE_MAX 128

/* What the device calls itself where a name is shown to a stranger: the
 * Bluetooth name a phone or a speaker sees, and the setup access point's
 * SSID. Up to 32 bytes, an SSID's limit, which Bluetooth allows too. Empty
 * means the built-in "jradio-XXXX", from the last two bytes of the Wi-Fi
 * MAC - the name the setup network has always had. */
#define DEVICE_NAME_MAX 33

/* A host name, not a URL: SNTP takes one and resolves it itself. Long enough
 * for the longest pool name anybody uses, and refused rather than truncated
 * past that - half a host name resolves to nothing at all. */
#define DEVICE_NTP_SERVER_MAX 64
/* What the device used before the setting existed: it resolves to whatever is
 * close, needs no account, and is what every appliance points at. */
#define DEVICE_NTP_SERVER_DEFAULT "pool.ntp.org"

/* A coordinate as the user typed it - "55.75", "-0.1278" - validated on the
 * way in and stored as text, since the only thing ever done with it is to put
 * it in a URL. Room for a sign, three digits, a point and six decimals. */
#define DEVICE_COORDINATE_MAX 16
/* Where the weather is asked for before anyone has said: the same city the
 * default time zone is on, so the two defaults agree with each other. The
 * device cannot find itself - this network's exit resolves to Amsterdam - and
 * a wrong city with the right time is easier to notice than the reverse. */
#define DEVICE_WEATHER_LATITUDE_DEFAULT "55.75"
#define DEVICE_WEATHER_LONGITUDE_DEFAULT "37.62"

/* The alarm before anyone has set it: seven in the morning, every day, the
 * first station, and quieter than the device's own default - being woken is
 * not the moment to discover the volume was left at eighty.
 *
 * The station is a number counting from 1, and the cap is
 * STATION_CATALOG_MAX_ENTRIES written out: this layer stores what the user
 * picked off a list and has no business depending on the catalog, the way the
 * Yandex and DLNA sizes above are spelled out here too. */
#define DEVICE_ALARM_HOUR_DEFAULT 7
#define DEVICE_ALARM_MINUTE_DEFAULT 0
#define DEVICE_ALARM_STATION_DEFAULT 1
#define DEVICE_ALARM_STATION_MAX 99
#define DEVICE_ALARM_VOLUME_DEFAULT 40
/* The FM preset, the same way: FM_PRESETS_MAX written out. */
#define DEVICE_ALARM_FM_STATION_DEFAULT 1
#define DEVICE_ALARM_FM_STATION_MAX 40
/* Where the switch-off alarm stands before anyone has moved it: eleven at
 * night, every day, off. */
#define DEVICE_ALARM_OFF_HOUR_DEFAULT 23
#define DEVICE_ALARM_OFF_MINUTE_DEFAULT 0

/* Loud enough to be obviously working, quiet enough that a fresh flash does
 * not startle anyone. */
#define DEVICE_VOLUME_DEFAULT 80
/* Backlight percentage. The range is the UI's - see ui_settings_model.h - and
 * this is what the panel came up at before the setting existed. */
#define DEVICE_BRIGHTNESS_DEFAULT 50
/* Volume percent per encoder detent. 5 is what the knob did before it could
 * be changed; 1 lets a sensitive amplifier be set finely, 20 crosses the
 * whole range in five clicks. */
#define DEVICE_VOLUME_STEP_DEFAULT 5
/* The tone controls' range, as audio_tone.h has it. */
#define DEVICE_TONE_DB_MIN (-12)
#define DEVICE_TONE_DB_MAX 12
/* The FM level's range, as player_control_types.h has it: down a little for a
 * tuner louder than the streams, up further for the usual one that is
 * quieter. */
#define DEVICE_FM_GAIN_DB_MIN (-6)
#define DEVICE_FM_GAIN_DB_MAX 12
/* The balance, a step left (negative) or right of the middle; as
 * AUDIO_BALANCE_STEPS in audio_volume.h has it, 2 dB a step. */
#define DEVICE_BALANCE_MIN (-10)
#define DEVICE_BALANCE_MAX 10
typedef enum {
    DEVICE_LOUDNESS_OFF = 0,
    DEVICE_LOUDNESS_WEAK,
    DEVICE_LOUDNESS_MEDIUM,
    DEVICE_LOUDNESS_STRONG,
} device_loudness_t;
#define DEVICE_VOLUME_STEP_MIN 1
#define DEVICE_VOLUME_STEP_MAX 20

typedef struct {
    device_language_t language;
    device_home_screen_t home_screen;
    /* The carousel turns the other way under the encoder - icons and dots
     * together, since both follow one cursor. Only the home screen: a volume
     * that rose to the left would be a different device. */
    bool feed_reverse;
    device_scroll_t scroll;
    device_buffer_view_t buffer_view;
    device_files_end_t files_end;
    bool flip_vertical;
    bool flip_horizontal;
    /* The panel's colour inversion, on top of what the display profile
     * measured: IPS and TN glass on the same controller want INVON the other
     * way round, and a module bought elsewhere shows a negative until this is
     * flipped. A setting rather than a build option so a ready-made image
     * fits either glass. */
    bool invert_colors;
    /* Resume what was playing at power-off instead of opening the home
     * screen. What "what was playing" means is the two fields below: the
     * radio's own last-station URL is stored separately by station_resume. */
    bool autoplay;
    /* After a power cut, carry on as before: asleep if it slept, playing if
     * it played - or, with the alarm and the switch-off both set, as their
     * schedule says. Only a board that can wake again offers it: on any other
     * a power-on that went back to sleep would never come back. Off by
     * default, since a plain power-on then stops being a way to wake it.
     * Or asleep at every power-on whatever went before: see
     * device_power_restore_t. */
    device_power_restore_t power_restore;
    /* Whether Yandex Music appears on the home screen. Stored whatever the
     * firmware was built with - this layer does not know about build options,
     * and a card moved into a build that has the feature should find the
     * choice the user made the last time it did. Defaults to on, so a device
     * that has the feature shows it without anyone going looking. */
    bool yandex_music;
    /* Whether the media server appears on the home screen. Same rules as the
     * switch above, and stored the same way: the build decides whether the row
     * can exist at all, this only decides whether it does. */
    bool dlna;
    /* The Bluetooth module as an output: whatever plays goes to the speaker
     * or headphones named below instead of the DAC. Off by default. The
     * speaker is its address as "AA:BB:CC:DD:EE:FF" and the name it gave
     * when it was found, kept only for the settings page. */
    bool bt_output;
    char bt_speaker[18];
    char bt_speaker_name[DEVICE_BT_SPEAKER_NAME_MAX];
    char bt_speakers[DEVICE_BT_SPEAKERS_PACKED_MAX];
    /* Empty for the built-in one; see DEVICE_NAME_MAX. */
    char device_name[DEVICE_NAME_MAX];
    /* 0..100. Defaults to 80 rather than full: the first sound after a fresh
     * flash should not be at maximum. */
    unsigned char volume;
    /* Backlight, as a percentage of PWM duty. Stored unvalidated against the
     * UI's 10..90 window: this layer only refuses what the hardware cannot do,
     * so a value written by hand still reaches the panel. */
    unsigned char brightness;
    /* External WS2812 strip: independent enable and 1..100% brightness. */
    bool ws2812_enabled;
    unsigned char ws2812_brightness;
    /* The backlight following the light sensor (ui_auto_backlight.h) instead
     * of `brightness`, which is kept underneath for when it is off. Switched
     * on the web settings page alone; off by default, and meaningless on a
     * board without the sensor. */
    bool auto_brightness;
    /* DEVICE_VOLUME_STEP_MIN..MAX. */
    unsigned char volume_step;
    /* Tone controls, dB, DEVICE_TONE_DB_MIN..MAX; and loudness, a strength out
     * of device_loudness_t and whether it lifts the treble as well as the
     * bass. The numbers only: what they do to the sound is board's
     * audio_tone.c, which this layer does not reach. */
    signed char tone_bass;
    signed char tone_treble;
    unsigned char loudness;
    bool loudness_treble;
    /* One station as loud as the next (board's audio_level.c): measured,
     * corrected and remembered per station. Off until it has been listened
     * to on the bench. */
    bool level_normalize;
    /* The sound on the S/PDIF output instead of the DAC, on a board that has
     * one (board_has_spdif()). Off by default: a board that grows the pin
     * keeps playing where it did until the listener asks. */
    bool spdif_output;
    /* A change of station or source rising from silence over two seconds
     * (board's audio_volume_swell_gain) rather than arriving at full level.
     * On by default: asked for on the forum by a listener whose house jumped
     * at every switch in the evening. */
    bool soft_start;
    /* Internet radio showing the playing song's cover in place of the
     * station's picture (radio_cover.h). Off by default: it asks Deezer
     * about every song, and a listener should choose that. Web only. */
    bool radio_covers;
    /* Off by default: it sends Shazam the stream's signature, through a
     * service that is the app's and unofficial. */
    device_song_id_t song_id;
    /* FM's level against the other sources, dB, DEVICE_FM_GAIN_DB_MIN..MAX. */
    signed char fm_gain;
    // DEVICE_BALANCE_MIN..MAX, 0 in the middle.
    signed char balance;
    /* The time zone as an id out of device_timezone.h, not a POSIX string:
     * every summer-time rule carries commas, and settings.csv splits a line on
     * the first one. */
    char timezone[DEVICE_TIMEZONE_ID_MAX];
    char ntp_server[DEVICE_NTP_SERVER_MAX];
    device_weather_provider_t weather_provider;
    /* The service the weather last came from, never off: what the panel's
     * own switch turns the weather back on to, so a device switched off at
     * the knob comes back to the service the page chose and not to whichever
     * one is first in the list. Open-Meteo - the one that needs no key -
     * until a service has been chosen. */
    device_weather_provider_t weather_service;
    char weather_latitude[DEVICE_COORDINATE_MAX];
    char weather_longitude[DEVICE_COORDINATE_MAX];
    device_screensaver_t screensaver;
    device_theme_t theme;
    uint32_t theme_colors[DEVICE_THEME_COLORS];
    // DEVICE_THEME_STANDARD or DEVICE_THEME_CUSTOM.
    device_theme_t min_theme;
    uint32_t min_theme_colors[DEVICE_MIN_THEME_COLORS];
    device_style_t style;
    device_screensaver_when_t screensaver_when;
    /* One of device_screensaver_seconds_choices. */
    unsigned short screensaver_seconds;
    /* The idle backlight, a percentage like `brightness` and refused at zero
     * for the same reason: zero is the blank mode, not a level. */
    unsigned char screensaver_brightness;
    /* The alarm clock; see alarm_schedule.h, which owns both the shape and
     * every question that can be asked of it. One struct rather than five
     * loose fields because it is one thing to the user and travels as one to
     * the page and to the sleep. */
    alarm_config_t alarm;
    /* The switch-off alarm, a second alarm of its own; see alarm_schedule.h.
     * Kept as alarm_off_* in the file. A card from before the split has the
     * old switch-off as alarm_stop_*, and the first load moves it over. */
    alarm_off_t alarm_off;
    // Kept as "timer_off": "sleep" or "pause".
    device_timer_off_t timer_off;
    device_last_source_t last_source;
    /* The FM frequency last listened to, in kHz; 0 until one has been. Its
     * own key rather than a resume point: the tuner comes back to it every
     * time the source is chosen, not only after a restart. */
    unsigned long fm_frequency_khz;
    char last_file[DEVICE_LAST_FILE_MAX];
    char last_yandex_id[DEVICE_LAST_YANDEX_ID_MAX];
    char last_yandex_name[DEVICE_LAST_YANDEX_NAME_MAX];
    char last_yandex_from[DEVICE_LAST_YANDEX_FROM_MAX];
    char last_dlna_server[DEVICE_LAST_DLNA_SERVER_MAX];
    char last_dlna_container[DEVICE_LAST_DLNA_ID_MAX];
    char last_dlna_track[DEVICE_LAST_DLNA_ID_MAX];
    char last_dlna_title[DEVICE_LAST_DLNA_TITLE_MAX];
    char storage_path[DEVICE_SETTINGS_PATH_MAX];
} device_settings_t;

bool device_settings_init(device_settings_t *settings);
bool device_settings_init_at(device_settings_t *settings, const char *path);
bool device_settings_set_language(device_settings_t *settings, device_language_t language);
bool device_settings_set_home_screen(device_settings_t *settings,
                                     device_home_screen_t home_screen);
bool device_settings_set_feed_reverse(device_settings_t *settings, bool enabled);
bool device_settings_set_scroll(device_settings_t *settings, device_scroll_t scroll);
bool device_settings_set_buffer_view(device_settings_t *settings,
                                     device_buffer_view_t buffer_view);
bool device_settings_set_files_end(device_settings_t *settings, device_files_end_t files_end);
// The word settings.csv and the web page call `files_end` by.
const char *device_settings_files_end_name(device_files_end_t files_end);
bool device_settings_set_flip_vertical(device_settings_t *settings, bool enabled);
bool device_settings_set_flip_horizontal(device_settings_t *settings, bool enabled);
bool device_settings_set_flip_vertical_value(device_settings_t *settings, int value);
bool device_settings_set_flip_horizontal_value(device_settings_t *settings, int value);
bool device_settings_set_invert_colors(device_settings_t *settings, bool enabled);
bool device_settings_set_invert_colors_value(device_settings_t *settings, int value);
bool device_settings_set_autoplay(device_settings_t *settings, bool enabled);
bool device_settings_set_power_restore(device_settings_t *settings,
                                       device_power_restore_t power_restore);
bool device_settings_set_yandex_music(device_settings_t *settings, bool enabled);
bool device_settings_set_dlna(device_settings_t *settings, bool enabled);
bool device_settings_set_bt_output(device_settings_t *settings, bool enabled);
/* The speaker to send to: its address and the name it was found under. An
 * empty address forgets it. */
/* One of the remembered speakers, by position from the newest. */
typedef struct {
    char address[18];
    char name[DEVICE_BT_SPEAKER_NAME_MAX];
} device_bt_speaker_t;
/* False past the end. */
bool device_settings_bt_speaker_at(const device_settings_t *settings, size_t index,
                                   device_bt_speaker_t *out);
/* Puts the speaker first, with this name when one is given and the stored
 * one otherwise; the list is trimmed to DEVICE_BT_SPEAKERS_MAX and to what
 * the value holds. */
bool device_settings_remember_bt_speaker(device_settings_t *settings, const char *address,
                                         const char *name);
/* Takes the speaker out of the list, and out of the choice when it was
 * the chosen one. */
bool device_settings_forget_bt_speaker(device_settings_t *settings, const char *address);
bool device_settings_set_bt_speaker(device_settings_t *settings, const char *address,
                                    const char *name);
/* Values above 100 are refused rather than clamped: a caller passing one has a
 * bug, and silently accepting it would hide it. */
bool device_settings_set_volume(device_settings_t *settings, unsigned char volume);
bool device_settings_set_brightness(device_settings_t *settings, unsigned char brightness);
bool device_settings_set_ws2812_enabled(device_settings_t *settings, bool enabled);
bool device_settings_set_ws2812_brightness(device_settings_t *settings, unsigned char brightness);
/* set_volume/set_brightness written in the background (settings_csv_set_later):
 * for the screen, which saves them once a control has settled. */
bool device_settings_save_volume_later(device_settings_t *settings, unsigned char volume);
bool device_settings_save_brightness_later(device_settings_t *settings, unsigned char brightness);
bool device_settings_set_volume_step(device_settings_t *settings, unsigned char step);
// Refused outside DEVICE_TONE_DB_MIN..MAX.
bool device_settings_set_tone_bass(device_settings_t *settings, int db);
// Refused outside DEVICE_FM_GAIN_DB_MIN..MAX.
bool device_settings_set_fm_gain(device_settings_t *settings, int db);
// Refused outside DEVICE_BALANCE_MIN..MAX.
bool device_settings_set_balance(device_settings_t *settings, int balance);
bool device_settings_set_tone_treble(device_settings_t *settings, int db);
// Both, in the background, for the screen's knob once it settles.
bool device_settings_save_tone_later(device_settings_t *settings, int bass_db, int treble_db);
// A device_loudness_t; stored as "off", "weak", "medium", "strong".
bool device_settings_set_loudness(device_settings_t *settings, unsigned int loudness);
/* The same, written in the background: the quick panel steps it a detent at a
 * time, and a write per detent held the screen for seconds. */
bool device_settings_save_loudness_later(device_settings_t *settings, unsigned int loudness);
bool device_settings_set_loudness_treble(device_settings_t *settings, bool enabled);
bool device_settings_set_level_normalize(device_settings_t *settings, bool enabled);
bool device_settings_set_spdif_output(device_settings_t *settings, bool enabled);
bool device_settings_set_soft_start(device_settings_t *settings, bool enabled);
bool device_settings_set_radio_covers(device_settings_t *settings, bool enabled);
bool device_settings_set_song_id(device_settings_t *settings, device_song_id_t mode);
bool device_settings_set_auto_brightness(device_settings_t *settings, bool enabled);
/* An id this build knows, out of device_timezone.h; anything else is refused
 * rather than stored, since a zone the firmware cannot translate is a clock
 * that silently stays on the old one. */
bool device_settings_set_timezone(device_settings_t *settings, const char *id);
/* A host name for SNTP. Empty puts the default back - the field on the page
 * can be cleared, and a device with no time server at all is worse than one on
 * the pool. Spaces, commas and anything unprintable are refused: the first
 * would not resolve, the second would cut the settings line in two. */
bool device_settings_set_ntp_server(device_settings_t *settings, const char *host);
/* The device's own name; empty puts the built-in one back. Trimmed of
 * surrounding spaces; a comma or a control character is refused, the first
 * because it would cut the settings line in two. */
bool device_settings_set_device_name(device_settings_t *settings, const char *name);
/* The built-in name for a Wi-Fi MAC: "jradio-XXXX". */
void device_settings_default_name(const unsigned char mac[6], char *out, size_t size);
/* The name as a router's client list can carry it - DHCP's host name, which
 * is letters, digits and hyphens, at most 32 of them. Russian letters are
 * spelled out in Latin ones and anything else becomes a hyphen, so "Радио на
 * кухне" is "Radio-na-kukhne". False when nothing of the name survives; the
 * caller then uses the built-in name. */
#define DEVICE_HOST_NAME_MAX 33
bool device_settings_host_name(const char *name, char *out, size_t size);
/* The name as stored on the settings card, empty for the built-in one;
 * false before the first publish. */
bool device_settings_published_name(char *out, size_t size);
#ifdef ESP_PLATFORM
/* The name to show a stranger right now: the published one, or the built-in
 * one from this board's MAC while nothing is published or the field is
 * empty. */
void device_settings_device_name(char *out, size_t size);
#endif
bool device_settings_set_weather_provider(device_settings_t *settings,
                                          device_weather_provider_t provider);
/* The panel's one switch: off is off, on is the service the page last
 * chose. */
bool device_settings_set_weather_enabled(device_settings_t *settings, bool enabled);
/* A latitude within 90 degrees of the equator, a longitude within 180 of
 * Greenwich, each as decimal text with up to six places. Refused rather than
 * clamped: a coordinate off the globe is a typo, and clamping one would ask
 * for the weather somewhere the user never named. */
bool device_settings_set_weather_latitude(device_settings_t *settings, const char *text);
bool device_settings_set_weather_longitude(device_settings_t *settings, const char *text);
/* The check the two setters apply, on its own so the page and the tests can
 * ask the same question: an optional sign, one to three digits, and at most
 * six decimals, within `limit` degrees either side of zero. */
bool device_settings_coordinate_valid(const char *text, int limit);
bool device_settings_set_screensaver(device_settings_t *settings, device_screensaver_t mode);
/* The weather screen only while a weather service is on: without one it
 * would be a clock under "no weather". Setting it then is refused, and
 * turning the weather off moves a weather screen to the clock. */
bool device_settings_screensaver_available(const device_settings_t *settings,
                                          device_screensaver_t mode);
/* The mode a click on the panel's row moves to: the next one round the ring
 * that is available. */
device_screensaver_t device_settings_next_screensaver(const device_settings_t *settings);
bool device_settings_set_theme(device_settings_t *settings, device_theme_t theme);
bool device_settings_set_style(device_settings_t *settings, device_style_t style);
/* One of the six, by index; or all six at once, which is how they go back to
 * the defaults. */
bool device_settings_set_theme_color(device_settings_t *settings, size_t index, uint32_t rgb);
bool device_settings_set_theme_colors(device_settings_t *settings,
                                      const uint32_t colors[DEVICE_THEME_COLORS]);
bool device_settings_set_min_theme(device_settings_t *settings, device_theme_t theme);
bool device_settings_set_min_theme_color(device_settings_t *settings, size_t index, uint32_t rgb);
bool device_settings_set_min_theme_colors(device_settings_t *settings,
                                          const uint32_t colors[DEVICE_MIN_THEME_COLORS]);
/* "#RRGGBB" or "RRGGBB", either case. */
bool device_settings_parse_color(const char *text, uint32_t *rgb);
/* Only a value off the list is taken; anything else is refused, not rounded. */
bool device_settings_set_screensaver_seconds(device_settings_t *settings, unsigned int seconds);
bool device_settings_screensaver_seconds_valid(unsigned int seconds);
bool device_settings_set_screensaver_brightness(device_settings_t *settings,
                                                unsigned char brightness);
bool device_settings_set_screensaver_when(device_settings_t *settings,
                                          device_screensaver_when_t when);
bool device_settings_set_timer_off(device_settings_t *settings, device_timer_off_t mode);
bool device_settings_set_alarm_enabled(device_settings_t *settings, bool enabled);
/* Refused outside the day, not wrapped: a time nobody set is an alarm that
 * goes off at a time nobody expects. */
bool device_settings_set_alarm_time(device_settings_t *settings, unsigned int hour,
                                    unsigned int minute);
/* The day mask out of alarm_schedule.h. Zero is refused rather than stored:
 * an alarm with no days is switched on and does nothing, which is the one
 * state worth making unreachable - the page will not let the last day go
 * either. */
bool device_settings_set_alarm_days(device_settings_t *settings, unsigned int days);
/* The station's number as it is printed, counting from 1. Zero is allowed and
 * means none is chosen, which is what a device with an empty playlist has. */
bool device_settings_set_alarm_station(device_settings_t *settings, unsigned int number);
bool device_settings_set_alarm_volume(device_settings_t *settings, unsigned char volume);
// An alarm_source_t; stored as alarm_source_name() says.
bool device_settings_set_alarm_source(device_settings_t *settings, unsigned int source);
// The FM preset's number counting from 1; zero means none is chosen.
bool device_settings_set_alarm_fm_station(device_settings_t *settings, unsigned int number);
/* The switch-off alarm: on or off, its time and its days, each its own key
 * so switching it off and on again brings back the rest. Days as the alarm's,
 * zero refused. */
bool device_settings_set_alarm_off_enabled(device_settings_t *settings, bool enabled);
bool device_settings_set_alarm_off_time(device_settings_t *settings, unsigned int hour,
                                        unsigned int minute);
bool device_settings_set_alarm_off_days(device_settings_t *settings, unsigned int days);
/* Recorded as playback starts, so a power cut still leaves the last choice
 * behind. Writing "none" clears the resume point. */
bool device_settings_set_last_source(device_settings_t *settings,
                                     device_last_source_t source);
/* Refused outside the FM band, 87.0-108.0 MHz. */
bool device_settings_set_fm_frequency(device_settings_t *settings, unsigned long khz);
/* `last_file` is the latest file on either volume. When it moves to the other
 * volume, the one it leaves is kept under a key of its own, so each volume
 * has a place to resume - written only on that move, not on every track. */
bool device_settings_set_last_file(device_settings_t *settings, const char *path);
/* The file to resume on the volume mounted at `volume_root` ("/usb0",
 * "/sd0"): the latest one if it is there, else the one kept when playback
 * left that volume. False, with `out` empty, when the volume has none. */
bool device_settings_volume_file(const device_settings_t *settings, const char *volume_root,
                                 char *out, size_t size);
/* The three together, because they are one identity and are only ever written
 * as one - into one key, so that no power cut can leave an id beside the
 * previous station's name. An empty id clears the point, which is what
 * "nothing was played here" looks like. `name` and `from` may be empty - a
 * station still starts without them, it is only named less well.
 *
 * A comma or a tab anywhere in them becomes a space on the way in: the first
 * would cut the settings.csv line in two, the second is what separates the
 * fields inside the value. */
bool device_settings_set_last_yandex(device_settings_t *settings, const char *id,
                                     const char *name, const char *from);
/* Where on a media server playback was. The first three travel as one value
 * for the reason the Yandex three do - they are one place, and half of one is
 * not a place - while the title is written beside them, since it only decides
 * what the heading says. An empty server clears the point.
 *
 * A comma or a tab in any of them becomes a space on the way in: the first
 * would cut the settings.csv line in two, the second separates the fields. */
bool device_settings_set_last_dlna(device_settings_t *settings, const char *server,
                                   const char *container, const char *track,
                                   const char *title);
bool device_settings_get(const device_settings_t *settings, device_settings_t *copy);

/* Says that settings.csv was written by someone other than the UI task - today
 * the web interface, which writes through the same setters above but into a
 * copy of its own.
 *
 * The UI holds the settings it read at startup, so without this a change made
 * in the browser would stay invisible on the panel until the settings screen
 * was next opened. Re-reading is only half of it: brightness, the display
 * flips, the volume and the Yandex row have to be applied to the hardware and
 * the menus, which is work only the UI task may do.
 *
 * Taking the flag clears it, so a change is acted on once. */
void device_settings_mark_changed(void);
bool device_settings_take_changed(void);

/* The other direction: what the UI task currently holds, for anyone who needs
 * to read it without touching the card.
 *
 * settings.csv is eleven separate reads - one per key - so a task that polls
 * cannot go to the file. The knob and the buttons change these values without
 * anything else being told, and the web interface has to show what the device
 * actually has, so the owner publishes and everyone else reads this copy.
 *
 * The read is serialised against the publish on the device and is a plain copy
 * on the host, where the tests are single-threaded. False until the first
 * publish, which is what tells a reader that the UI has not started yet. */
void device_settings_publish(const device_settings_t *settings);
bool device_settings_read_published(device_settings_t *copy);

/* Just the two source switches out of that copy.
 *
 * Narrow on purpose: player_control asks on every snapshot, and a snapshot is
 * built on the UI task, on the web server's single worker and on the player's
 * own - none of which has most of a kilobyte of device_settings_t to spare on
 * the stack for two bits.
 *
 * False before the first publish, and the outputs are left alone: a caller
 * that has not been told yet should assume a source is there rather than take
 * it away for the first second after boot. */
bool device_settings_published_switches(bool *yandex_music, bool *dlna);
/* The published Bluetooth output: whether it is on and which speaker. */
bool device_settings_published_bt_output(bool *enabled, char *address, size_t address_size);

/* The language out of that same copy, for the components that put words on a
 * screen or into a browser without owning the settings - the controller's
 * error lines, the WebSocket's source names. Russian before the first publish,
 * which is what the device has always come up in. */
device_language_t device_settings_published_language(void);
/* Whether radio covers are on, out of that copy; off before the first
 * publish. For the player's task, which has no copy of its own. */
bool device_settings_published_radio_covers(void);
// Song recognition's mode, the same way; off before the first publish.
device_song_id_t device_settings_published_song_id(void);
