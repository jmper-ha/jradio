#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_source.h"
#include "icy_metadata.h"
#include "internet_radio_state.h"
#include "file_browser.h"

#ifndef INTERNET_RADIO_TITLE_MAX_LEN
#define INTERNET_RADIO_TITLE_MAX_LEN ICY_METADATA_TITLE_MAX_LEN
#endif

#define PLAYER_NAME_MAX_LEN 64
#define PLAYER_TITLE_MAX_LEN INTERNET_RADIO_TITLE_MAX_LEN
#define PLAYER_CODEC_MAX_LEN 8
#define PLAYER_ERROR_MAX_LEN 64
#define PLAYER_ITEM_NONE SIZE_MAX
#define PLAYER_CAP_INTERNET_RADIO (1U << 0)
// Set only while a drive is mounted: selecting the USB source with nothing
// plugged in should be refused, not left showing an empty player screen.
#define PLAYER_CAP_USB (1U << 1)
/* The card slot, which is a different kind of statement: it is always set.
 *
 * A drive announces itself, so "mounted" is a fact worth gating on. Nothing
 * announces a card - no card-detect line is wired - so the only way to find
 * out is to mount it, and gating the source on the last attempt would make a
 * card inserted after boot unreachable: it would never be selectable, so it
 * would never be tried, so it would never be found. The source is therefore
 * always offered and the answer comes from the attempt, as sd_media in the
 * snapshot and as a line on the browser screen. */
#define PLAYER_CAP_SD (1U << 2)
/* Set only while an account is linked. Unlike the card slot there is nothing
 * to discover by trying: without a token every request fails the same way, so
 * offering the source would only produce an error screen. */
#define PLAYER_CAP_YANDEX (1U << 3)
/* A media server on the LAN. Always set in a build that has DLNA, and it is
 * the card slot's kind of statement rather than the drive's.
 *
 * A drive announces itself and an account is either linked or not, so both can
 * be answered before the source is offered. A media server can only be found
 * by searching for one, and a search takes a couple of seconds - too long to
 * run before drawing a home screen, and pointless to run when nobody is asking
 * for it. Gating the source on the last search would also make a NAS switched
 * on after boot unreachable: never offered, so never searched for, so never
 * found. The source is therefore always offered, the search happens when it is
 * selected, and "no server answered" is a line on the browser screen. */
#define PLAYER_CAP_DLNA (1U << 4)
/* The Bluetooth module, and only while it answers on its UART: a board
 * built for one that is unplugged, dead or being flashed offers no source,
 * rather than one that fails to open. */
#define PLAYER_CAP_BLUETOOTH (1U << 5)
/* The FM tuner, when the wiring has one and it answered at boot. Nothing to
 * wait for after that: the chip is on the board, not across a cable. */
#define PLAYER_CAP_FM (1U << 6)

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PLAYER_PLAYBACK_STOPPED,
    PLAYER_PLAYBACK_CONNECTING,
    PLAYER_PLAYBACK_PLAYING,
    PLAYER_PLAYBACK_PAUSED,
    PLAYER_PLAYBACK_RECONNECTING,
    PLAYER_PLAYBACK_ERROR,
} player_playback_state_t;

typedef enum {
    PLAYER_COMMAND_SELECT_SOURCE,
    PLAYER_COMMAND_STOP_SOURCE,
    PLAYER_COMMAND_PLAY,
    PLAYER_COMMAND_PAUSE,
    PLAYER_COMMAND_TOGGLE,
    PLAYER_COMMAND_SELECT_ITEM,
    // Posted by the file player itself when a track ends on its own, never by
    // the UI or the web client. A stopped or failed track does not produce it,
    // so pressing stop cannot be mistaken for "play the next one".
    PLAYER_COMMAND_TRACK_FINISHED,
    // Leaves the directory being browsed. Only a filesystem has a hierarchy;
    // the radio list is flat.
    PLAYER_COMMAND_BROWSE_UP,
    // Reopens the directory the playing file lives in, so that opening the
    // browser shows what is playing rather than wherever browsing last
    // stopped. Nothing starts or stops; only the listing moves.
    PLAYER_COMMAND_BROWSE_REVEAL,
    // Jumps the playing file to `position_seconds` and keeps playing from
    // there. Only a file can be seeked: a stream has no position to move to.
    PLAYER_COMMAND_SEEK,
    /* Ends the playing track and moves on. Only a Yandex station has one:
     * a stream has no tracks, and a file list already advances by itself when
     * a track ends. Appended rather than slotted in - these values travel
     * through a queue, and renumbering them would misread a command already
     * posted across a firmware update. */
    PLAYER_COMMAND_NEXT_TRACK,
    /* The two track keys, for the sources that are a list: the station before
     * or after the one playing, the file before or after it in the directory.
     *
     * Nothing wraps. At the ends of the list the keys do nothing, which is the
     * behaviour asked for - a list that rolls over from the last station to
     * the first hides the fact that you have reached the end of it.
     *
     * Appended rather than slotted in beside SELECT_ITEM, for the reason
     * NEXT_TRACK was: these values travel through a queue. */
    PLAYER_COMMAND_PREVIOUS_ITEM,
    PLAYER_COMMAND_NEXT_ITEM,
    /* Adds the playing track to the account's liked tracks, or takes it back
     * out. Only the rotor has tracks that belong to an account. */
    PLAYER_COMMAND_TOGGLE_LIKE,
    /* The other list the same track can be in. Its own command rather than a
     * value on the one above, because the two surfaces that send it disagree
     * about what a press means: the web has a button per mark, and the device
     * has one key whose second press has to mean the other thing. */
    PLAYER_COMMAND_TOGGLE_DISLIKE,
    /* Plays a URL that is in no list - the playlist editor trying a station
     * before saving it. The address does not travel in the command: it is 256
     * bytes and the queue holds eight of these, so it goes into a buffer of
     * its own through player_control_post_stream_test(). Appended, like the
     * ones above, because these values travel through a queue. */
    PLAYER_COMMAND_TEST_STREAM,
    /* Posted by the file player, like TRACK_FINISHED: the playing file is a
     * disc side played from a .cue sheet, and track `item_index` of it has
     * just begun - with no break, since the file plays on. Appended, for the
     * reason the ones above were. */
    PLAYER_COMMAND_CUE_TRACK,
    /* The tuner by hand: straight to `frequency_khz`, and the chip's own
     * search up or down. Separate from the track keys, which step along the
     * presets; these are what the knob and the keys mean while tuning.
     * Appended, for the reason the ones above were. */
    PLAYER_COMMAND_FM_TUNE,
    PLAYER_COMMAND_FM_SEEK_UP,
    PLAYER_COMMAND_FM_SEEK_DOWN,
    /* The listener's nudge for the station playing, to `level_nudge_db`
     * (audio_level.h). Only a station of the radio's takes one. Appended,
     * for the reason the ones above were. */
    PLAYER_COMMAND_LEVEL_NUDGE,
    /* `frequency_khz` kept as a preset, tuned to by hand on the device. Here
     * rather than in the UI because the player owns the file and writes it
     * from a task whose stack is internal. Appended, for the reason the ones
     * above were. */
    PLAYER_COMMAND_FM_PRESET_ADD,
    /* "What's playing?": the station's song told by its sound now
     * (song_id.h), whatever its title says. Appended, for the reason the
     * ones above were. */
    PLAYER_COMMAND_LISTEN,
} player_command_kind_t;

typedef struct {
    player_command_kind_t kind;
    audio_source_t source;
    size_t item_index;
    // Only PLAYER_COMMAND_SEEK reads this. Kept out of item_index rather than
    // borrowed from it: the two are different quantities, and a command that
    // lies about which one it carries is the kind of thing that survives a
    // rename.
    uint32_t position_seconds;
    // Only PLAYER_COMMAND_FM_TUNE and _FM_PRESET_ADD read this, for the same reason.
    uint32_t frequency_khz;
    // Only PLAYER_COMMAND_LEVEL_NUDGE reads this, whole decibels.
    int8_t level_nudge_db;
} player_command_t;

typedef struct {
    uint32_t capabilities;
    audio_source_t active_source;
    player_playback_state_t playback_state;
    size_t active_item_index;
    /* Where the cursor goes when a listing opens and nothing in it is
     * playing: the folder or container just come out of, so ".." lands on it
     * and not on the first row. PLAYER_ITEM_NONE otherwise; never a mark. */
    size_t cursor_item_index;
    size_t item_count;
    /* Bumped every time the USB listing is refilled. Opening a directory can
     * leave both the count and the active index unchanged, so nothing else in
     * this struct distinguishes one directory from another - and the web needs
     * that to know when to re-fetch the listing over REST. */
    unsigned int listing_revision;
    /* Bumped every time the playing file's tags are read, or cleared because
     * the next file has none. The tags themselves are not in here - three more
     * strings would cost 384 bytes on the stack of every task that polls, for
     * something two screens read - but a watcher that only sends when the
     * snapshot differs has to be told they arrived. They are read after the
     * track is already playing, so nothing else in here moves with them, and
     * the web page would otherwise keep showing the file name until the next
     * track. Always 0 for a source that has no tags. */
    unsigned int track_tag_revision;
    /* The remote's "What's playing?" is being worked on: listened to, asked
     * about, or tried again - until the song is named or the tries run out.
     * The screen shows it, so the key is not pressed again and again. */
    bool listening;
    /* One per volume rather than one for "the files source": the menu asks
     * about a source before selecting it, and for the card the answer has to
     * survive the card being unmounted between visits. */
    file_browser_media_t usb_media;
    file_browser_media_t sd_media;
    /* Separate from item_count, which describes whatever source is active: in
     * the menu that is the station catalog, so it says nothing about the
     * drive. This is what the "drive is empty" notice has to read. */
    size_t files_entry_count;
    /* Whether the browser has somewhere above it.
     *
     * A volume answers this from its own path - the mount root is a prefix
     * anyone can test for. A media server cannot: its containers are named by
     * opaque ids and the way back is a trail that only the source remembers,
     * so the answer has to travel rather than be re-derived. Meaningless for a
     * source that is a flat list. */
    bool browse_has_parent;
    char context[PLAYER_NAME_MAX_LEN];
    char stream_title[PLAYER_TITLE_MAX_LEN];
    char codec[PLAYER_CODEC_MAX_LEN];
    uint16_t bitrate_kbps;
    uint32_t sample_rate_hz;
    bool wifi_rssi_valid;
    int8_t wifi_rssi_dbm;
    /* Joined to a network. Separate from wifi_rssi_valid, which only says the
     * driver answered: the setup AP has no signal to report either, and the
     * two states want opposite things on screen. What needs the network - the
     * radio, the rotor - reads this. */
    bool wifi_connected;
    /* That network is the cable: Wi-Fi is off, and the strip shows a socket
     * where the bars were. wifi_connected stays true with it, since what it
     * guards needs a network, not Wi-Fi. */
    bool wired;
    /* The device has given up and is running its own setup access point. Not
     * the same as "not connected": between the two sits a retry that usually
     * succeeds within seconds, and treating that as a lost network would throw
     * the user out of the player every time the air went briefly quiet. */
    bool wifi_setup_ap;
    /* Whether the playing track can be marked at all, and which mark it
     * carries. Separate from the marks themselves, because "no mark" and "no
     * such thing as a mark here" are different pictures: only a Yandex track
     * belongs to an account's library, so for a station or a file the heart is
     * absent rather than empty.
     *
     * The two marks exclude each other - that is how the API behaves and how
     * the rotor keeps them - so at most one of these is ever true. */
    bool track_likeable;
    bool track_liked;
    bool track_disliked;
    /* The frequency the tuner is on, in kHz, while FM is the source; 0
     * otherwise. A number beside the text in `context`, because the panel
     * writes it down to come back to and will draw it in its own digits. */
    uint32_t fm_khz;
    /* The reception, as the panel draws it: stereo or not, the signal on the
     * PLAYER_FM_SIGNAL_BARS scale, and whether the station sends RDS at all.
     * Apart from the text in stream_title, which the page shows, because the
     * panel draws them as marks in fixed places that do not move. */
    bool fm_stereo;
    uint8_t fm_signal;
    bool fm_rds;
    /* A scan of the band is under way: whatever was on the air is not now, so
     * the faces drop the station's name and radiotext for one word. */
    bool fm_scanning;
    char error[PLAYER_ERROR_MAX_LEN];
} player_snapshot_t;

typedef enum {
    PLAYER_OPERATION_INVALID = -1,
    PLAYER_OPERATION_NONE,
    PLAYER_OPERATION_SELECT_SOURCE,
    PLAYER_OPERATION_STOP,
    PLAYER_OPERATION_START_SAVED,
    PLAYER_OPERATION_START_ITEM,
    PLAYER_OPERATION_PAUSE,
    PLAYER_OPERATION_RESUME,
    PLAYER_OPERATION_ADVANCE_ITEM,
    PLAYER_OPERATION_BROWSE_UP,
    PLAYER_OPERATION_BROWSE_REVEAL,
    PLAYER_OPERATION_SEEK,
    PLAYER_OPERATION_NEXT_TRACK,
    PLAYER_OPERATION_PREVIOUS_ITEM,
    PLAYER_OPERATION_NEXT_ITEM,
    PLAYER_OPERATION_TOGGLE_LIKE,
    PLAYER_OPERATION_TOGGLE_DISLIKE,
    PLAYER_OPERATION_TEST_STREAM,
    PLAYER_OPERATION_CUE_TRACK,
    PLAYER_OPERATION_FM_TUNE,
    PLAYER_OPERATION_FM_SEEK_UP,
    PLAYER_OPERATION_FM_SEEK_DOWN,
    PLAYER_OPERATION_LEVEL_NUDGE,
    PLAYER_OPERATION_FM_PRESET_ADD,
    PLAYER_OPERATION_LISTEN,
} player_operation_t;

/* Whether a drive being pulled out should take the picture on screen with it.
 *
 * Only when that picture came off the drive, which is to say only while the
 * drive is the active source. It used to be cleared whatever was playing, so
 * unplugging a stick wiped the station's own icon from under the radio, the
 * Yandex cover, and the album art of a track coming off a media server - three
 * pictures that have nothing to do with the drive and outlive it.
 *
 * A pure decision so it can be tested: the removal itself arrives on the USB
 * host task and cannot be staged on a host. */
bool player_media_removal_clears_cover(audio_source_t active_source);

/* Whether `operation` changes the station or the source - the change the
 * slow start (board_audio_swell_arm) is for. A station picked, stepped to or
 * started from stop, a new source, a test stream: yes. A track of a file,
 * of a media server or of a wave: no - a song would creep in, and an album
 * without gaps would get one. Neither an FM preset nor the phone: their sound
 * runs on without the output starting again, so nothing would take the arm. */
bool player_operation_swells(player_operation_t operation, audio_source_t active_source);

/* 101200 -> "101.2": the way a frequency is read out, one decimal, the
 * hundreds of kHz that FM stations sit on. */
void player_fm_frequency_text(uint32_t khz, char *out, size_t out_size);

/* A preset's row in a list: its frequency, then the name if it has one -
 * "88.3" or "88.3 Radio One". The frequency always leads, so the rows line up
 * in the order of the band whether or not the stations are named; the unit
 * is left off, since every row would carry the same one. */
void player_fm_list_label(uint32_t khz, const char *name, char *out, size_t out_size);

/* The chip's RSSI (0..127) as a scale of PLAYER_FM_SIGNAL_BARS. The raw number
 * moves by a few units several times a second, and every move was a frame to
 * every open page; a step now has to be crossed by a margin before it is
 * left, so a signal sitting on a boundary does not flicker across it.
 * `previous` is the last answer, or -1 for none. */
#define PLAYER_FM_SIGNAL_BARS 5
int player_fm_signal_bars(uint8_t rssi, int previous);

/* Whether an RDS name only repeats the frequency - "*95.6FM*", "105.0 FM" -
 * which many stations send in turn with their real name. Its digits are the
 * frequency's, in tenths of a MHz. */
bool player_fm_name_is_frequency(const char *name, uint32_t khz);

/* The listener's FM level, in dB: for a tuner that is quieter or louder
 * than the internet radio at the same knob. 2026-10-26, asked on the forum. */
#define PLAYER_FM_GAIN_DB_MIN (-6)
#define PLAYER_FM_GAIN_DB_MAX 12

/* What FM's samples are multiplied by, out of 4096: the listener's level,
 * clamped to the range above, and on top of it the ADC's own doubling. The
 * RDA5807M's line out, with the tuner at its loudest, fills about half of the
 * PCM1808's range - through the ADC FM played 6 dB under the internet radio -
 * so that path is doubled before anyone touches the level. */
int32_t player_fm_gain_q12(int db, bool adc);
/* Multiplies in place; a peak that would not fit is clipped rather than
 * wrapped into a click. */
void player_fm_apply_gain(int16_t *samples, size_t count, int32_t gain_q12);

/* A preset with no name takes the one its station sends over RDS while it is
 * listened to. A scan hears the station for a few seconds only, and some
 * stations send nothing in them that is worth taking - the name comes later,
 * to anyone who stays. The name has to hold still for PLAYER_FM_NAME_HOLD_MS
 * first: stations rotate their messages, and the one caught on its way past
 * would be written down for good. */
#define PLAYER_FM_NAME_HOLD_MS 4000U
#define PLAYER_FM_NAME_WATCH_MAX 32U
typedef struct {
    char name[PLAYER_FM_NAME_WATCH_MAX];
    uint32_t since_ms;
    bool watching;
} player_fm_name_watch_t;

/* One look. `eligible` is the caller's word that the tuner has settled on a
 * preset that has no name and the station's code has come clean. True once,
 * with `out` the name to give it, after the same name has been sent for the
 * whole hold; a name that only repeats the frequency is never taken. */
bool player_fm_name_watch_step(player_fm_name_watch_t *watch, const char *rds_name, uint32_t khz,
                               bool eligible, uint32_t now_ms, char *out, size_t out_size);

/* What a scan does with a station it has just stopped on. A strong station
 * stops a seek on the channel beside it as well as on its own - 93.9 and
 * 94.0, 104.1 and 104.2 on the bench - and two stations 100 kHz apart are not
 * licensed in one place, so a stop one channel above the last is the same
 * station again: it replaces the one kept if it is stronger and is dropped if
 * not. A run of three counts as one too, by comparing with the last stop
 * rather than the one kept. */
typedef enum {
    PLAYER_FM_SCAN_NEW,
    PLAYER_FM_SCAN_REPLACE,
    PLAYER_FM_SCAN_DROP,
} player_fm_scan_step_t;
player_fm_scan_step_t player_fm_scan_merge(uint32_t last_khz, uint8_t kept_rssi, uint32_t khz,
                                           uint8_t rssi);

player_operation_t player_control_decide(const player_snapshot_t *state,
                                         const player_command_t *command);

#ifdef __cplusplus
}
#endif
