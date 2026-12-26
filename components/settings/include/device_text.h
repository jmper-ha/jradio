#pragma once

#include "device_settings.h"

/* Every word the device shows, in both languages, in one place.
 *
 * It lives beside the settings rather than in `ui` because the screen is not
 * the only face: the same source names and the same error lines go out to the
 * browser, some of them from `player_control` and `web_socket`, which have no
 * business depending on the panel. What they do all depend on is this
 * component, which is also where the chosen language is stored.
 *
 * The strings that are *not* here are as deliberate as the ones that are:
 *
 * - log messages, which are English by convention and are read by whoever is
 *   holding a serial cable, not by the user;
 * - the media server's section names in `dlna_root_filter.c`, which are
 *   patterns matched against what a server calls its libraries, not text shown
 *   to anybody - translating those would break the matching;
 * - anything the user typed or a server sent: station names, track titles,
 *   folder names.
 *
 * Adding an id without adding its two strings does not compile - see the
 * static assertion in device_text.c - and a host test walks every id in both
 * languages, so a half-translated build cannot ship. */

typedef enum {
    /* Sources, as the menu, the player block and the browser all name them. */
    DEVICE_TEXT_SOURCE_NONE = 0,
    DEVICE_TEXT_SOURCE_INTERNET_RADIO,
    DEVICE_TEXT_SOURCE_USB,
    DEVICE_TEXT_SOURCE_SD,
    DEVICE_TEXT_SOURCE_YANDEX,
    DEVICE_TEXT_SOURCE_DLNA,
    DEVICE_TEXT_SOURCE_FM,
    DEVICE_TEXT_SOURCE_BLUETOOTH,
    DEVICE_TEXT_SOURCE_UNKNOWN,
    /* The long name of the Yandex source, which the menu has room for and the
     * player block does not. */
    DEVICE_TEXT_YANDEX_LONG,

    /* What the player is doing. */
    DEVICE_TEXT_STATE_STOPPED,
    DEVICE_TEXT_STATE_CONNECTING,
    DEVICE_TEXT_STATE_PLAYING,
    DEVICE_TEXT_STATE_PAUSED,
    DEVICE_TEXT_STATE_RECONNECTING,
    DEVICE_TEXT_STATE_ERROR,
    DEVICE_TEXT_STATE_UNKNOWN,

    /* The settings screen: groups, rows and the values a row can take. */
    DEVICE_TEXT_SETTINGS,
    DEVICE_TEXT_GROUP_LANGUAGE,
    DEVICE_TEXT_GROUP_GENERAL,
    DEVICE_TEXT_GROUP_SOUND,
    DEVICE_TEXT_GROUP_DISPLAY,
    DEVICE_TEXT_ROW_LANGUAGE,
    DEVICE_TEXT_LANGUAGE_RUSSIAN,
    DEVICE_TEXT_LANGUAGE_ENGLISH,
    DEVICE_TEXT_ROW_HOME_SCREEN,
    DEVICE_TEXT_HOME_SCREEN_LIST,
    DEVICE_TEXT_HOME_SCREEN_FEED,
    DEVICE_TEXT_ROW_SCROLL,
    DEVICE_TEXT_SCROLL_BOUNCE,
    DEVICE_TEXT_SCROLL_LEFT,
    DEVICE_TEXT_ROW_BUFFER_VIEW,
    DEVICE_TEXT_BUFFER_VIEW_TEXT,
    DEVICE_TEXT_BUFFER_VIEW_GRAPH,
    DEVICE_TEXT_ROW_AUTOPLAY,
    DEVICE_TEXT_ROW_FILES_END,
    DEVICE_TEXT_FILES_END_STOP,
    DEVICE_TEXT_FILES_END_REPEAT,
    DEVICE_TEXT_FILES_END_NEXT_FOLDER,
    DEVICE_TEXT_ROW_WEATHER,
    DEVICE_TEXT_ROW_BT_OUTPUT,
    DEVICE_TEXT_ROW_YANDEX,
    DEVICE_TEXT_ROW_DLNA,
    DEVICE_TEXT_ROW_BRIGHTNESS,
    DEVICE_TEXT_ROW_VOLUME_STEP,
    DEVICE_TEXT_ROW_TONE_BASS,
    DEVICE_TEXT_ROW_TONE_TREBLE,
    // The balance row, and the side its number leans to.
    DEVICE_TEXT_ROW_BALANCE,
    DEVICE_TEXT_BALANCE_LEFT,
    DEVICE_TEXT_BALANCE_RIGHT,
    DEVICE_TEXT_ROW_LOUDNESS,
    DEVICE_TEXT_LOUDNESS_WEAK,
    DEVICE_TEXT_LOUDNESS_MEDIUM,
    DEVICE_TEXT_LOUDNESS_STRONG,
    DEVICE_TEXT_ROW_LOUDNESS_TREBLE,
    DEVICE_TEXT_ROW_LEVEL_NORMALIZE,
    DEVICE_TEXT_ROW_SOFT_START,
    DEVICE_TEXT_ROW_FM_GAIN,
    DEVICE_TEXT_ROW_SPDIF_OUTPUT,
    /* What the levelling shows over the volume: still measuring, and a lift
     * the volume left no room for. */
    DEVICE_TEXT_LEVEL_MEASURING,
    DEVICE_TEXT_LEVEL_CAPPED,
    /* The two the quick panel names that no settings row does: the sleep
     * timer is set from the panel and from the web page, never from the
     * settings screen, and the alarm's own rows live in the browser. */
    DEVICE_TEXT_ROW_SLEEP_TIMER,
    DEVICE_TEXT_ROW_ALARM,
    // The switch-off alarm's switch, beside the alarm's.
    DEVICE_TEXT_ROW_ALARM_OFF,
    /* The Bluetooth switch under a name that fits beside its value: the quick
     * panel draws a name and a value on one row of a window that is not the
     * full width, where the settings row's own wording does not fit. */
    DEVICE_TEXT_ROW_BT_SPEAKER,
    DEVICE_TEXT_ROW_SCREENSAVER,
    DEVICE_TEXT_SCREENSAVER_OFF,
    DEVICE_TEXT_SCREENSAVER_DIM,
    DEVICE_TEXT_SCREENSAVER_BLANK,
    DEVICE_TEXT_SCREENSAVER_CLOCK,
    DEVICE_TEXT_SCREENSAVER_CLOCK_STILL,
    DEVICE_TEXT_SCREENSAVER_WEATHER,
    DEVICE_TEXT_ROW_FLIP_VERTICAL,
    DEVICE_TEXT_ROW_FLIP_HORIZONTAL,
    DEVICE_TEXT_ROW_INVERT_COLORS,
    DEVICE_TEXT_ROW_STYLE,
    DEVICE_TEXT_STYLE_STANDARD,
    DEVICE_TEXT_STYLE_MINIMAL,
    DEVICE_TEXT_STYLE_AFTER_RESTART,
    /* The minimal style's status-row labels, in capitals as it draws them,
     * and the shorter ones for a 240 px wide panel; and the word under its
     * buffer line. */
    DEVICE_TEXT_MIN_SOURCE_RADIO,
    DEVICE_TEXT_MIN_SOURCE_RADIO_SHORT,
    DEVICE_TEXT_MIN_SOURCE_YANDEX,
    DEVICE_TEXT_MIN_SOURCE_YANDEX_SHORT,
    DEVICE_TEXT_MIN_SOURCE_BLUETOOTH,
    DEVICE_TEXT_MIN_SOURCE_BLUETOOTH_SHORT,
    DEVICE_TEXT_MIN_BUFFER,
    DEVICE_TEXT_MIN_MENU,
    DEVICE_TEXT_MIN_PLAYING,
    DEVICE_TEXT_ROW_THEME,
    DEVICE_TEXT_THEME_STANDARD,
    DEVICE_TEXT_THEME_CONTRAST,
    DEVICE_TEXT_THEME_CUSTOM,
    DEVICE_TEXT_ROW_WEB_ADDRESS,
    DEVICE_TEXT_ROW_ABOUT,
    DEVICE_TEXT_ON,
    DEVICE_TEXT_OFF,

    /* The About overlay. */
    DEVICE_TEXT_ABOUT_TITLE,
    DEVICE_TEXT_ABOUT_FIRMWARE,
    DEVICE_TEXT_ABOUT_BUILT,
    DEVICE_TEXT_ABOUT_WEB,
    DEVICE_TEXT_ABOUT_UNKNOWN,
    DEVICE_TEXT_ABOUT_MISMATCH,
    DEVICE_TEXT_ABOUT_IDF,
    DEVICE_TEXT_PRESS_TO_RETURN,

    /* The player block and the lists. */
    DEVICE_TEXT_STATIONS,
    DEVICE_TEXT_BUFFER,
    DEVICE_TEXT_BUFFER_FORMAT,
    DEVICE_TEXT_BUFFER_UNKNOWN,
    DEVICE_TEXT_CHOOSE_TRACK,
    /* The Bluetooth player with no phone on it: where to look for us. */
    DEVICE_TEXT_BLUETOOTH_PAIRING,
    DEVICE_TEXT_CHOOSE_FILE,
    DEVICE_TEXT_OPENING_FILE,
    DEVICE_TEXT_SEARCHING_SERVER,
    DEVICE_TEXT_NO_SERVER_FOUND,
    DEVICE_TEXT_SERVER_NOT_ANSWERING,
    DEVICE_TEXT_DLNA_SERVER_LIST,
    DEVICE_TEXT_NO_NETWORK,
    DEVICE_TEXT_BT_NOT_ANSWERING,
    DEVICE_TEXT_JOIN_NETWORK,
    DEVICE_TEXT_WIFI_CONNECTING,
    DEVICE_TEXT_WAITING_NETWORK,
    DEVICE_TEXT_DATA_NOT_FLASHED,
    DEVICE_TEXT_NOT_AVAILABLE_YET,
    DEVICE_TEXT_SETTINGS_READ_FAILED,
    DEVICE_TEXT_SETTINGS_WRITE_FAILED,
    DEVICE_TEXT_STATION_START_FAILED,
    /* After a Yandex wave named for an artist: it plays music like theirs. */
    DEVICE_TEXT_ARTIST_WAVE_NOTE,

    /* What a drive or a card has to say for itself. */
    DEVICE_TEXT_INSERT_USB,
    DEVICE_TEXT_INSERT_CARD,
    DEVICE_TEXT_USB_UNREADABLE,
    DEVICE_TEXT_CARD_UNREADABLE,
    DEVICE_TEXT_USB_EMPTY,
    DEVICE_TEXT_CARD_EMPTY,

    /* Errors the controller puts in the snapshot, which both faces show. */
    DEVICE_TEXT_ERROR_STATION_FAILED,
    DEVICE_TEXT_ERROR_BLUETOOTH_MODULE,
    DEVICE_TEXT_ERROR_FILE_FAILED,
    DEVICE_TEXT_ERROR_NOTHING_TO_RESUME,
    DEVICE_TEXT_ERROR_FOLDER_FAILED,
    DEVICE_TEXT_ERROR_BT_MODULE_OLD,
    DEVICE_TEXT_ERROR_YANDEX_SUBSCRIPTION,
    DEVICE_TEXT_ERROR_YANDEX_REFRESH,
    DEVICE_TEXT_ERROR_BAD_COMMAND,
    DEVICE_TEXT_ERROR_DEVICE_BUSY,
    DEVICE_TEXT_ERROR_FM_TUNER,

    /* The Yandex Music screen: its status line and the hint under it. */
    DEVICE_TEXT_YANDEX_NOT_LINKED,
    DEVICE_TEXT_YANDEX_LINKED,
    DEVICE_TEXT_YANDEX_ENTER_CODE,
    DEVICE_TEXT_YANDEX_REQUESTING,
    DEVICE_TEXT_YANDEX_SECONDS_LEFT,
    DEVICE_TEXT_YANDEX_CODE_EXPIRED,
    DEVICE_TEXT_YANDEX_DENIED,
    DEVICE_TEXT_YANDEX_NO_CONNECTION,
    DEVICE_TEXT_YANDEX_SERVER_ERROR,
    DEVICE_TEXT_YANDEX_SAVE_FAILED,
    DEVICE_TEXT_YANDEX_LOADING,
    DEVICE_TEXT_YANDEX_LIST_FAILED,
    DEVICE_TEXT_YANDEX_LIST_EMPTY,
    DEVICE_TEXT_HINT_BACK,
    DEVICE_TEXT_HINT_CANCEL,
    DEVICE_TEXT_HINT_LISTEN,
    DEVICE_TEXT_HINT_RETRY,
    DEVICE_TEXT_HINT_REFRESH,
    DEVICE_TEXT_HINT_LINK,

    /* The sleep timer's unit, beside the minutes on the screensaver. */
    DEVICE_TEXT_MINUTES_SHORT,
    // And the seconds', in its last minute.
    DEVICE_TEXT_SECONDS_SHORT,
    // After a tone control's value on the quick panel.
    DEVICE_TEXT_DB_SHORT,
    // Beside the brightness while the light sensor sets it.
    DEVICE_TEXT_AUTO_SHORT,
    /* Loudness on the quick panel, shortened: the full word is 124 px in the
     * 14 px face, and the name column of the 240 px panels is 98. */
    DEVICE_TEXT_QUICK_LOUDNESS,
    /* The station's own nudge on the quick panel. Just the word: beside a
     * value in decibels, under the tone, it reads as the station's level -
     * and "Station level" does not fit the 98 px column. */
    DEVICE_TEXT_QUICK_LEVEL_NUDGE,
    // Yandex's two marks on the quick panel.
    DEVICE_TEXT_QUICK_LIKE,
    DEVICE_TEXT_QUICK_DISLIKE,

    /* The tuner's line under the frequency: the unit, the mode, the signal,
     * and the word shown while a seek is under way. */
    DEVICE_TEXT_FM_MHZ,
    DEVICE_TEXT_FM_STEREO,
    DEVICE_TEXT_FM_MONO,
    DEVICE_TEXT_FM_SIGNAL,
    DEVICE_TEXT_FM_SEEKING,
    DEVICE_TEXT_FM_SCANNING,
    DEVICE_TEXT_FM_TUNING,
    DEVICE_TEXT_STRIP_LIST,
    DEVICE_TEXT_STRIP_SEEK,
    DEVICE_TEXT_STRIP_TUNE,
    DEVICE_TEXT_STRIP_EXIT,
    /* A long press while tuning by hand keeps the frequency as a preset;
     * these say for a moment how that went. */
    DEVICE_TEXT_FM_PRESET_ADDED,
    DEVICE_TEXT_FM_PRESET_ALREADY,
    DEVICE_TEXT_FM_PRESET_FULL,

    /* The firmware update's window over every screen. */
    DEVICE_TEXT_OTA_TITLE,
    DEVICE_TEXT_OTA_WRITING,
    DEVICE_TEXT_OTA_PRESS,
    DEVICE_TEXT_OTA_OTHER_CANCELS,
    DEVICE_TEXT_OTA_RESTARTING,
    DEVICE_TEXT_OTA_TOUCH_ASK,
    DEVICE_TEXT_OTA_INSTALL,
    DEVICE_TEXT_OTA_CANCEL,

    DEVICE_TEXT_COUNT,
} device_text_id_t;

/* Never NULL, and never empty: an id out of range answers with its own name in
 * neither language but something visible, because a blank on a panel reads as
 * a screen that failed rather than as a string nobody wrote. */
const char *device_text(device_text_id_t id, device_language_t language);
