#include "player_control.h"

#include "radio_prebuffer.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "album_art.h"
#include "audio_source.h"
#include "board.h"
#include "board_audio_format.h"
#include "board_config.h"
#include "board_features.h"
#include "bt_link.h"
#include "bt_link_model.h"
#include "device_settings.h"
#include "radio_cover.h"
#include "radio_cover_fetch.h"
#include "device_text.h"
#include "dlna_source.h"
#include "internet_radio.h"
#include "station_catalog.h"
#include "yandex_auth.h"
#include "yandex_catalog.h"
#include "yandex_likes.h"
#include "yandex_rotor.h"
#include "file_browser.h"
#include "file_storage.h"
#include "file_player.h"
#include "fm_presets.h"
#include "fm_tuner.h"
#include "sd_storage.h"
#include "song_id_capture.h"
#include "usb_storage.h"
#include "wifi_provisioning.h"

#define PLAYER_COMMAND_QUEUE_LENGTH 8U
/* Measured, not guessed. The deep path is not playback but browsing: opening a
 * directory runs on this task and descends through FATFS into the MSC
 * transfers, and it left 1368 bytes of 6144. That is the thinnest margin in the
 * system, and this is the task that overflowed the one time the build was
 * compiled at -O2, where inlining costs more stack again. */
/* 10 KB rather than 8. Starting a Yandex station resolves its first track on
 * this task - three TLS handshakes below internet_radio_start_track_chain() -
 * and the measured least-seen headroom fell to 1916 bytes, the thinnest of any
 * task on the board. A stack overflow here is a reboot, not a glitch. */
#define PLAYER_CONTROL_TASK_STACK_SIZE 10240U
#define PLAYER_CONTROL_TASK_PRIORITY 5U

static const char *TAG = "player_control";

static QueueHandle_t s_command_queue;
static audio_source_manager_t s_manager;
static atomic_int s_active_source = ATOMIC_VAR_INIT(AUDIO_SOURCE_NONE);
// Which listing row the USB player is on. Unlike the radio, the player itself
// has no notion of an index - it only knows a path - so the controller keeps it.
static atomic_size_t s_files_item_index = ATOMIC_VAR_INIT(PLAYER_ITEM_NONE);
/* The folder ".." came out of, as a row of the listing it went back to, and
 * that listing's revision: any other listing has no such row. */
static atomic_size_t s_files_cursor_index = ATOMIC_VAR_INIT(PLAYER_ITEM_NONE);
static atomic_uint s_files_cursor_revision = ATOMIC_VAR_INIT(0U);
/* Bumped whenever either listing is replaced - a directory read, or a playlist
 * saved from the web. The browser screen watches it to reset its cursor (the
 * path itself is truncated to PLAYER_NAME_MAX_LEN in the snapshot, so two deep
 * directories can look identical there), and the web watches it to re-fetch
 * the names, which no longer travel over the socket at all.
 *
 * One counter for both lists rather than one each: the two are never on screen
 * together, and a browser showing stations when a directory changed pays for
 * it with one GET of the list it is already showing. */
static atomic_uint s_listing_revision = ATOMIC_VAR_INIT(0U);
/* True from the moment a source select is taken off the queue until it is
 * done - the volume mounted and its root read. See player_control_selecting(). */
static atomic_bool s_selecting = ATOMIC_VAR_INIT(false);
/* A station's stop that timed out waiting for the decoder. The decoder still
 * ends - the stop was asked for - but nothing came back to finish the stop,
 * and the source stayed "active" with no task under it: a select of the same
 * source was taken as already done and a play as already playing, so Yandex
 * was never resumed when the network came back (a user's log, 2026-11-15).
 * Finished before the next command. Only this task touches it. */
static bool s_stop_unfinished;
/* Full path of the file being played. It is here rather than in the snapshot
 * because a path this long would not fit the 512-byte frame the snapshot is
 * diffed into for the web.
 *
 * Written by this task and read by the UI task, which writes the resume point
 * down, so it is held under a lock rather than by convention - a torn read
 * would be half of one path and half of another, and get saved as the file to
 * come back to. */
static char s_files_playing_path[FILE_BROWSER_PATH_MAX_LEN];
static SemaphoreHandle_t s_playing_path_lock;
/* Where that track was chosen from - the directory that was open, or the
 * playlist file whose tracks were - and the name it has in there.
 *
 * Kept rather than worked out from the path, which is what the reveal used to
 * do with strrchr(). With a playlist open the two no longer follow from each
 * other: the track can be anywhere on the volume, and its name in the listing
 * is the reference the playlist wrote, folders and all.
 *
 * No lock, unlike the path above: these are written and read only by this
 * task. The UI asks for the path, to write the resume point down, and for
 * nothing else here. */
static char s_files_playing_list[FILE_BROWSER_PATH_MAX_LEN];
static char s_files_playing_name[FILE_BROWSER_NAME_MAX_LEN];

/* The file playing is a disc side played from a .cue sheet: what was handed
 * to the player, and for each of its tracks the listing row and the sheet's
 * own number. PSRAM, allocated once - 26 KB of titles. The rows are only good
 * while the listing is the one they were read from, which the revision says.
 *
 * `number` is the sheet's number of the track on the air, 0 when the file is
 * not played from a sheet. It is what the resume point and a return to the
 * listing find the track by: several rows share the file name. Atomic, since
 * the UI task reads it to write the resume point down.
 *
 * `sheet_path` is the .cue the side is played from, under s_playing_path_lock:
 * the listing is the folder the sheet is in, which does not say which sheet. */
typedef struct {
    file_player_cue_t cue;
    size_t rows[FILE_PLAYER_CUE_TRACKS_MAX];
    uint8_t numbers[FILE_PLAYER_CUE_TRACKS_MAX];
    unsigned int listing_revision;
    char sheet_path[FILE_BROWSER_PATH_MAX_LEN];
} player_cue_state_t;
static player_cue_state_t *s_cue_state;
static atomic_uint s_cue_playing_number = ATOMIC_VAR_INIT(0U);

/* `name` is the name the track has in the listing it came from, and the
 * listing itself is read back out of file_storage rather than passed in: it
 * goes straight into its static, because a second kilobyte of path on this
 * task's stack is what there is least room for. */
static void player_set_playing_file(const char *path, const char *name)
{
    const bool playing = path != NULL && path[0] != '\0';
    snprintf(s_files_playing_name, sizeof(s_files_playing_name), "%s",
             playing && name != NULL ? name : "");
    if (s_playing_path_lock == NULL) return;
    // The list is under the lock too now: a .cue track's resume point is the
    // sheet's path, and the UI task reads it to write the point down.
    xSemaphoreTake(s_playing_path_lock, portMAX_DELAY);
    if (!playing || !file_storage_current_path(s_files_playing_list,
                                               sizeof(s_files_playing_list))) {
        s_files_playing_list[0] = '\0';
    }
    snprintf(s_files_playing_path, sizeof(s_files_playing_path), "%s", playing ? path : "");
    xSemaphoreGive(s_playing_path_lock);
    if (!playing) atomic_store_explicit(&s_cue_playing_number, 0U, memory_order_release);
}

bool player_control_playing_file_path(char *out, size_t out_size)
{
    if (out == NULL || out_size == 0U || s_playing_path_lock == NULL) return false;
    xSemaphoreTake(s_playing_path_lock, portMAX_DELAY);
    /* A .cue track is remembered as the sheet and the track's number in it -
     * "/usb0/LP/album.cue#7" - since the file it lies in is a whole disc side
     * and says nothing about which song was on. No audio file ends that way,
     * so the resume point needs no second setting to tell the two apart. */
    const unsigned int number = atomic_load_explicit(&s_cue_playing_number, memory_order_acquire);
    int length;
    if (number != 0U && s_cue_state != NULL && s_cue_state->sheet_path[0] != '\0') {
        length = snprintf(out, out_size, "%s#%u", s_cue_state->sheet_path, number);
    } else {
        length = snprintf(out, out_size, "%s", s_files_playing_path);
    }
    xSemaphoreGive(s_playing_path_lock);
    return length > 0 && (size_t)length < out_size;
}
/* When the last "play" found nothing at all to start, in milliseconds of the
 * device clock; zero until it happens.
 *
 * A timestamp rather than a flag because the line it produces has to go away
 * on its own: it belongs to the press that caused it, not to the state of the
 * player, and there is no event that would clear it - the source stays exactly
 * as stopped as it was. */
static atomic_uint s_no_resume_at_ms = ATOMIC_VAR_INIT(0U);
// See player_control_start_failures().
static atomic_uint s_start_failures = ATOMIC_VAR_INIT(0U);
// See player_control_sd_refusals().
static atomic_uint s_sd_refusals = ATOMIC_VAR_INIT(0U);
/* And when a container on a media server refused to open, for the same reason
 * and with the same lifetime. */
static atomic_uint s_browse_failed_at_ms = ATOMIC_VAR_INIT(0U);
/* Long enough to read at arm's length, short enough that it cannot be mistaken
 * for a description of the source. */
#define PLAYER_NO_RESUME_NOTICE_MS 6000U

static atomic_bool s_rssi_seen = ATOMIC_VAR_INIT(false);
static atomic_uint s_rssi_updated_ms = ATOMIC_VAR_INIT(0U);
static atomic_bool s_rssi_valid = ATOMIC_VAR_INIT(false);
static atomic_int s_rssi_dbm = ATOMIC_VAR_INIT(0);
static atomic_flag s_rssi_refreshing = ATOMIC_FLAG_INIT;

static void player_refresh_rssi_if_due(void)
{
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    bool seen = atomic_load_explicit(&s_rssi_seen, memory_order_acquire);
    uint32_t updated_ms = atomic_load_explicit(&s_rssi_updated_ms,
                                               memory_order_relaxed);
    if (!player_rssi_refresh_due(seen, updated_ms, now_ms) ||
        atomic_flag_test_and_set_explicit(&s_rssi_refreshing,
                                          memory_order_acquire)) {
        return;
    }

    seen = atomic_load_explicit(&s_rssi_seen, memory_order_acquire);
    updated_ms = atomic_load_explicit(&s_rssi_updated_ms, memory_order_relaxed);
    if (player_rssi_refresh_due(seen, updated_ms, now_ms)) {
        int8_t rssi_dbm = 0;
        const bool valid = wifi_provisioning_get_rssi(&rssi_dbm);
        atomic_store_explicit(&s_rssi_dbm, rssi_dbm, memory_order_relaxed);
        atomic_store_explicit(&s_rssi_valid, valid, memory_order_release);
        atomic_store_explicit(&s_rssi_updated_ms, now_ms, memory_order_relaxed);
        atomic_store_explicit(&s_rssi_seen, true, memory_order_release);
    }
    atomic_flag_clear_explicit(&s_rssi_refreshing, memory_order_release);
}

/* Starts track `index` of an open .cue listing, or jumps to it when it is in
 * the file already playing.
 *
 * The player is handed the whole disc side: every row of the listing that
 * names the same file, with its start and title, so it can play straight
 * through from this track to the end of the file and say which track is on
 * as it goes. A jump within the file is exactly that - no reopen, no gap -
 * which is also what "next" and "previous" come down to between two tracks
 * of one side. */
static void player_file_select_cue(size_t index, const file_browser_entry_t *entry,
                                   const char *path, player_playback_state_t playback_state)
{
    player_cue_state_t *state = s_cue_state;
    if (state == NULL) {
        // No room for the sheet: the file still plays, from its start.
        if (file_player_play(path, file_browser_display_name(entry->name), entry->format) ==
            ESP_OK) {
            player_set_playing_file(path, entry->name);
            atomic_store_explicit(&s_files_item_index, index, memory_order_release);
        }
        return;
    }

    /* Read afresh every time, the jump included: the rows move whenever the
     * listing is read again, and coming back to the sheet from the browser
     * is exactly that. The player keeps a copy of its own, so this does not
     * pull anything from under the file that is playing. */
    file_player_cue_t *cue = &state->cue;
    memset(cue, 0, sizeof(*cue));
    const size_t count = file_storage_entry_count();
    for (size_t row = 0U; row < count && cue->count < FILE_PLAYER_CUE_TRACKS_MAX; ++row) {
        file_browser_entry_t other;
        if (!file_storage_entry_at(row, &other) || other.cue_track == 0U ||
            other.cue_sheet != entry->cue_sheet || strcmp(other.name, entry->name) != 0) {
            continue;
        }
        const size_t track = cue->count++;
        cue->start_frames[track] = other.cue_start_frames;
        state->rows[track] = row;
        state->numbers[track] = other.cue_track;
        (void)file_storage_entry_title(row, cue->title[track], sizeof(cue->title[track]),
                                       cue->performer[track], sizeof(cue->performer[track]));
        if (row == index) cue->first = track;
    }
    // Lock order as in player_set_playing_file: this one, then the listing's.
    xSemaphoreTake(s_playing_path_lock, portMAX_DELAY);
    (void)file_storage_cue_sheet(entry->cue_sheet, state->sheet_path, sizeof(state->sheet_path),
                                 cue->album, sizeof(cue->album));
    xSemaphoreGive(s_playing_path_lock);
    state->listing_revision = atomic_load_explicit(&s_listing_revision, memory_order_acquire);

    /* Asked of the player itself, not of `playback_state`: the track keys
     * pass "stopped" on purpose (see player_file_step), and a jump between
     * two tracks of the side that is playing is exactly what they are for. */
    file_player_status_t status;
    file_player_get_status(&status);
    (void)playback_state;
    const bool side_playing =
        atomic_load_explicit(&s_cue_playing_number, memory_order_acquire) != 0U &&
        status.cue_track >= 0 &&
        (status.state == FILE_PLAYER_STATE_PLAYING || status.state == FILE_PLAYER_STATE_PAUSED ||
         status.state == FILE_PLAYER_STATE_STARTING) &&
        strcmp(path, s_files_playing_path) == 0;
    if (side_playing) {
        // The row that is already on is the way back to the player screen.
        if (status.cue_track != (int16_t)cue->first) {
            (void)file_player_seek_cue_track(cue->first);
        }
    } else {
        const esp_err_t result =
            file_player_play_cue(path, cue->title[cue->first], entry->format, cue);
        if (result != ESP_OK) {
            ESP_LOGW(TAG, "cannot play %s: %s", path, esp_err_to_name(result));
            player_set_playing_file(NULL, NULL);
            return;
        }
        player_set_playing_file(path, entry->name);
    }
    atomic_store_explicit(&s_cue_playing_number, entry->cue_track, memory_order_release);
    atomic_store_explicit(&s_files_item_index, index, memory_order_release);
}

/* The player has moved on to another track of the side it is playing. The
 * row follows it - the list marks what is on, and "next" steps from there -
 * but only while the listing is still the one the rows were read from. */
static void player_file_cue_track(size_t track)
{
    player_cue_state_t *state = s_cue_state;
    if (state == NULL || track >= state->cue.count ||
        atomic_load_explicit(&s_cue_playing_number, memory_order_acquire) == 0U) {
        return;
    }
    atomic_store_explicit(&s_cue_playing_number, state->numbers[track], memory_order_release);
    if (state->listing_revision ==
        atomic_load_explicit(&s_listing_revision, memory_order_acquire)) {
        atomic_store_explicit(&s_files_item_index, state->rows[track], memory_order_release);
    }
}

// Selecting a directory browses into it instead of playing; selecting a file
// starts it. Both arrive as PLAYER_COMMAND_SELECT_ITEM because the cursor does
// not know which kind of entry it is on until the listing is consulted.
/* `playback_state` is what the snapshot said when the command was taken off
 * the queue; it is the only thing here that decides whether the file under the
 * cursor is already running. Passed in rather than read again so that the
 * whole of one command is decided from one view of the player. */
static void player_file_select_item(size_t index, player_playback_state_t playback_state)
{
    file_browser_entry_t entry;
    char path[FILE_BROWSER_PATH_MAX_LEN];
    // Name and path together, so a listing replaced mid-selection cannot pair
    // one directory's file with another directory's path.
    if (!file_storage_entry_path(index, &entry, path, sizeof(path))) {
        ESP_LOGW(TAG, "usb item %u is not in the current listing", (unsigned int)index);
        return;
    }
    if (entry.kind != FILE_BROWSER_ENTRY_FILE) {
        /* Directories and playlists are both containers: selecting one opens
         * what it holds and leaves the browser where it is. A playlist takes
         * the place of the directory in the listing, so everything after this
         * - the cursor, track advance, the two track keys - goes on working
         * off the one listing, without knowing which kind it is walking. */
        const esp_err_t result = entry.kind == FILE_BROWSER_ENTRY_PLAYLIST
                                     ? file_storage_read_playlist(path)
                                     : file_storage_read_directory(path);
        if (result != ESP_OK) {
            ESP_LOGW(TAG, "cannot open %s: %s", path, esp_err_to_name(result));
            return;
        }
        // The listing under the cursor is gone, so the remembered row would
        // point at an unrelated file in the new directory.
        atomic_store_explicit(&s_files_item_index, PLAYER_ITEM_NONE, memory_order_release);
        atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
        return;
    }
    if (entry.cue_track != 0U) {
        player_file_select_cue(index, &entry, path, playback_state);
        return;
    }
    /* Choosing the file that is already playing is how the user gets back to
     * the player screen from the browser, so it must not start the track over.
     * The row is remembered again on the way out: browsing clears it, and
     * without it the list would not mark the playing file and the track that
     * ends would have no position to advance from. */
    if (player_file_same_file_playing(path, s_files_playing_path, playback_state)) {
        atomic_store_explicit(&s_files_item_index, index, memory_order_release);
        return;
    }
    // The display name, not the entry name: inside a playlist the latter is a
    // path, and the player screen would show the folders instead of the track.
    const esp_err_t result = file_player_play(path, file_browser_display_name(entry.name),
                                              entry.format);
    if (result != ESP_OK) {
        ESP_LOGW(TAG, "cannot play %s: %s", path, esp_err_to_name(result));
        player_set_playing_file(NULL, NULL);
        return;
    }
    player_set_playing_file(path, entry.name);
    atomic_store_explicit(&s_cue_playing_number, 0U, memory_order_release);
    atomic_store_explicit(&s_files_item_index, index, memory_order_release);
}

/* Puts the browser back on the file that is playing.
 *
 * Browsing moves the listing wherever the user goes, including out of the
 * directory the current track lives in, and nothing ever moved it back - so
 * once the idle timeout returned to the player screen, the next trip into the
 * browser opened on a directory unrelated to what was coming out of the
 * speakers.
 *
 * What is reopened is the listing the track was chosen from, which is a
 * playlist file as readily as a folder. Reopening the folder the track happens
 * to sit in would drop the user out of the playlist mid-play, and with it the
 * order the rest of the tracks were going to arrive in.
 *
 * It is reopened even when the listing never left it, rather than comparing
 * paths first: the comparison needs a second 1 KB path buffer on a task whose
 * stack is already the tightest on the device, and the read costs the same as
 * stepping into any folder, which this task does on a keypress anyway. */
static void player_file_reveal_playing(void)
{
    if (s_files_playing_path[0] == '\0' || s_files_playing_list[0] == '\0') return;
    if (file_storage_open(s_files_playing_list) != ESP_OK) {
        ESP_LOGW(TAG, "cannot reopen %s", s_files_playing_list);
        return;
    }
    // Rows of a sheet share the file's name; the track's number tells them apart.
    const unsigned int number = atomic_load_explicit(&s_cue_playing_number, memory_order_acquire);
    const size_t index = number != 0U && s_cue_state != NULL
                             ? file_storage_find_cue_track(s_cue_state->sheet_path,
                                                           (uint8_t)number)
                             : file_storage_find_entry(s_files_playing_name);
    // The file can have been deleted from another machine since it was opened;
    // the directory is still the right one to show, just without a cursor to
    // put on the playing row.
    atomic_store_explicit(&s_files_item_index,
                          index < file_storage_entry_count() ? index : PLAYER_ITEM_NONE,
                          memory_order_release);
    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
}

/* Plays the file the source last had open, for the screen's play button after
 * a track has stopped.
 *
 * By path rather than by row: the listing can have moved anywhere since - the
 * browser follows the user, not the music - so an index would name whatever
 * happens to sit at that position in another directory. The name it was
 * chosen under is remembered beside the path, and the format follows from it.
 *
 * Reads s_files_playing_path without the lock, the way the reveal does: the
 * lock exists for the UI task reading it, and this runs on the task that
 * writes it. */
/* Whether there was a resume point at all, which is what the caller reports.
 * A start that was attempted and failed is not that, and says so itself just
 * below with the path and the reason in it. */
static bool player_file_start_saved(void)
{
    if (s_files_playing_path[0] == '\0') return false;
    /* A .cue track is started again from its sheet, which is what knows where
     * in the side it begins; the file alone would start from the side's
     * first track. */
    const unsigned int number = atomic_load_explicit(&s_cue_playing_number, memory_order_acquire);
    if (number != 0U && s_cue_state != NULL && s_files_playing_list[0] != '\0' &&
        file_storage_open(s_files_playing_list) == ESP_OK) {
        atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
        const size_t row = file_storage_find_cue_track(s_cue_state->sheet_path, (uint8_t)number);
        if (row < file_storage_entry_count()) {
            player_file_select_item(row, PLAYER_PLAYBACK_STOPPED);
            return true;
        }
    }
    const char *name = file_browser_display_name(s_files_playing_name);
    const esp_err_t result = file_player_play(s_files_playing_path, name,
                                              file_browser_format_from_name(name));
    if (result != ESP_OK) {
        ESP_LOGW(TAG, "cannot restart %s: %s", s_files_playing_path,
                 esp_err_to_name(result));
    }
    return true;
}

/* The first playable file of the directory on screen, for a volume that has
 * been opened but never played from. */
static bool player_file_start_first(void)
{
    const size_t first = file_storage_next_file(0U);
    if (first >= file_storage_entry_count()) return false;
    player_file_select_item(first, PLAYER_PLAYBACK_STOPPED);
    return true;
}

/* See player_control_set_files_end(). Read on this task when a track ends,
 * written by the UI task. */
static atomic_uint s_files_end = ATOMIC_VAR_INIT(PLAYER_FILES_END_STOP);
/* When the folder last went round, in ticks. A folder whose every track ends
 * the moment it starts - nothing but files that decode to no sound - would
 * otherwise go round for ever with nothing to hear; a round shorter than this
 * stops instead. Only this task touches it. */
#define PLAYER_FILES_ROUND_MIN_MS 5000U
static TickType_t s_files_round_tick;
static bool s_files_round_seen;

void player_control_set_files_end(player_files_end_t files_end)
{
    atomic_store_explicit(&s_files_end, (unsigned int)files_end, memory_order_relaxed);
}

/* Folders a walk may open before it gives up: a drive of a thousand empty
 * folders is not a reason to hold this task for a minute. */
#define PLAYER_FILES_WALK_MAX_STEPS 256U

/* The next folder's first track, for "End of folder: next folder" - or, with
 * `forward` false, the previous folder's last track, for the previous-track
 * key at a folder's first. The walk
 * moves the one listing from folder to folder, so the screen follows the
 * music into the folder it finds. True when a track was started; otherwise
 * the listing is put back on the folder that ended.
 *
 * Its paths are 2.3 KB and this task's stack is the tightest on the device,
 * so they are a PSRAM block for the length of the walk. */
static bool player_file_walk_on(bool forward)
{
    const size_t size = 2U * FILE_BROWSER_PATH_MAX_LEN + FILE_BROWSER_NAME_MAX_LEN;
    char *path = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (path == NULL) path = heap_caps_malloc(size, MALLOC_CAP_INTERNAL);
    if (path == NULL) return false;
    char *left = path + FILE_BROWSER_PATH_MAX_LEN;
    char *after = left + FILE_BROWSER_PATH_MAX_LEN;
    after[0] = '\0';
    bool entered = false;
    bool played = false;
    for (unsigned int step = 0U; step < PLAYER_FILES_WALK_MAX_STEPS; ++step) {
        size_t index = 0U;
        const char *from = entered ? NULL : after;
        const file_browser_walk_t walk =
            forward ? file_storage_walk(from, &index, path, FILE_BROWSER_PATH_MAX_LEN)
                    : file_storage_walk_back(from, &index, path, FILE_BROWSER_PATH_MAX_LEN);
        if (walk == FILE_BROWSER_WALK_PLAY) {
            atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
            player_file_select_item(index, PLAYER_PLAYBACK_STOPPED);
            played = true;
            break;
        }
        if (walk == FILE_BROWSER_WALK_END) break;
        if (walk == FILE_BROWSER_WALK_UP) {
            // The folder being left, by name: the walk goes on after it.
            if (!file_storage_current_path(left, FILE_BROWSER_PATH_MAX_LEN)) break;
            const char *slash = strrchr(left, '/');
            snprintf(after, FILE_BROWSER_NAME_MAX_LEN, "%s", slash != NULL ? slash + 1 : left);
        }
        entered = walk == FILE_BROWSER_WALK_DOWN;
        if (file_storage_read_directory(path) != ESP_OK) {
            ESP_LOGW(TAG, "files: cannot open %s; stopping", path);
            break;
        }
    }
    free(path);
    if (played) {
        ESP_LOGI(TAG, "files: on to the %s directory", forward ? "next" : "previous");
    } else {
        ESP_LOGI(TAG, "files: no %s track on the volume", forward ? "next" : "previous");
        player_file_reveal_playing();
    }
    return played;
}

static void player_file_advance(void)
{
    const size_t played = atomic_load_explicit(&s_files_item_index, memory_order_acquire);
    // A track that was started before the listing changed leaves no usable
    // position to advance from, so stop rather than guess.
    if (played == PLAYER_ITEM_NONE) return;
    size_t next = file_storage_next_file(played + 1U);
    /* Round to the first track when asked to - of this listing, which is the
     * folder or playlist the track was chosen from, the same thing "the end"
     * was the end of. A folder of one track plays it again. */
    const unsigned int files_end = atomic_load_explicit(&s_files_end, memory_order_relaxed);
    if (next >= file_storage_entry_count() && files_end == PLAYER_FILES_END_NEXT_FOLDER) {
        (void)player_file_walk_on(true);
        return;
    }
    if (next >= file_storage_entry_count() && files_end == PLAYER_FILES_END_REPEAT) {
        const TickType_t now = xTaskGetTickCount();
        const bool too_soon = s_files_round_seen && (now - s_files_round_tick) <
                                                        pdMS_TO_TICKS(PLAYER_FILES_ROUND_MIN_MS);
        s_files_round_tick = now;
        s_files_round_seen = true;
        if (too_soon) {
            ESP_LOGW(TAG, "files: the whole directory played in under %u ms; not going round",
                     (unsigned)PLAYER_FILES_ROUND_MIN_MS);
        } else {
            next = file_storage_next_file(0U);
            if (next < file_storage_entry_count()) {
                ESP_LOGI(TAG, "files: last track in the directory, starting over");
            }
        }
    }
    if (next >= file_storage_entry_count()) {
        /* The end of the directory, with the setting at "stop": nothing
         * wraps and nothing crosses into the next folder. The row and the path stay as they are, which is what
         * the radio and the rotor do when they stop - the screen goes on
         * naming the track that just ended, the list goes on marking its row,
         * and pressing play starts it again.
         *
         * They used to be cleared here. Playback stopped correctly, but the
         * screen was left showing a track with every button accepting a press
         * and doing nothing: the only way out was to open the list and choose
         * something. */
        ESP_LOGI(TAG, "usb: last track in the directory, stopping");
        return;
    }
    // A track that ended is no longer playing, so nothing here can be mistaken
    // for the file that is - but say so explicitly rather than relying on it.
    player_file_select_item(next, PLAYER_PLAYBACK_STOPPED);
}

/* The two track keys on a file source: the file before or after the one
 * playing, skipping the directories in between.
 *
 * Unlike the advance a finished track triggers, running out of files here
 * stops nothing - the key simply does not act. The end of a directory is a
 * fact about the list, and taking the music off because the user pressed
 * "next" at the last track would be a punishment for asking.
 *
 * Except with "End of folder: next folder", where "next" at the last track
 * goes on as the end of it would: the key did nothing there, and the next
 * folder came only by waiting the last track out (Ден, 2026-12-11). And
 * "previous" at the first goes back to the previous folder's last track. A
 * walk that finds nothing leaves the track playing. */
static void player_file_step(bool forward)
{
    const size_t playing = atomic_load_explicit(&s_files_item_index, memory_order_acquire);
    // Same reason player_file_advance() refuses: a track started before the
    // listing changed has no position in this one to step from.
    if (playing == PLAYER_ITEM_NONE) return;
    const size_t target = forward ? file_storage_next_file(playing + 1U)
                                  : file_storage_previous_file(playing);
    if (target >= file_storage_entry_count() &&
        atomic_load_explicit(&s_files_end, memory_order_relaxed) ==
            PLAYER_FILES_END_NEXT_FOLDER) {
        (void)player_file_walk_on(forward);
        return;
    }
    if (target >= file_storage_entry_count()) {
        ESP_LOGI(TAG, "files: no %s track in this directory", forward ? "next" : "previous");
        return;
    }
    player_file_select_item(target, PLAYER_PLAYBACK_STOPPED);
}

static void player_file_browse_up(void)
{
    char current[FILE_BROWSER_PATH_MAX_LEN];
    char parent[FILE_BROWSER_PATH_MAX_LEN];
    if (!file_storage_current_path(current, sizeof(current)) ||
        !file_browser_path_parent(current, parent, sizeof(parent))) {
        // Already at the mount root: there is nothing above it to browse.
        return;
    }
    if (file_storage_read_directory(parent) != ESP_OK) return;
    atomic_store_explicit(&s_files_item_index, PLAYER_ITEM_NONE, memory_order_release);
    /* The cursor on the folder just left, not on the first row: a listener
     * who went into an album to look and came back out was put at the top of
     * the drive, and had to find the album again (forum, 2026-11-29). */
    const char *left = strrchr(current, '/');
    const size_t row = left == NULL ? PLAYER_ITEM_NONE : file_storage_find_entry(left + 1);
    const unsigned int revision =
        atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_acq_rel) + 1U;
    atomic_store_explicit(&s_files_cursor_index,
                          row < file_storage_entry_count() ? row : PLAYER_ITEM_NONE,
                          memory_order_release);
    atomic_store_explicit(&s_files_cursor_revision, revision, memory_order_release);
}

// Runs on the USB playback task as it exits, so it may only hand the intent
// over to this task's queue - see file_player_set_finished_callback().
static void player_file_track_finished(void)
{
    const player_command_t command = {.kind = PLAYER_COMMAND_TRACK_FINISHED};
    if (!player_control_post(&command)) {
        ESP_LOGW(TAG, "track finished but the command queue is full");
    }
}

// Runs on the playback task, like the one above: hand it to the queue.
static void player_file_cue_track_changed(size_t track)
{
    const player_command_t command = {.kind = PLAYER_COMMAND_CUE_TRACK, .item_index = track};
    if (!player_control_post(&command)) {
        ESP_LOGW(TAG, "cue track %u began but the command queue is full", (unsigned int)track);
    }
}

// Runs on the USB host task, which unmounts the filesystem the moment this
// returns - see usb_storage_set_media_removing_callback(). So unlike the track
// callback above, this one cannot hand the work to the queue: it has to have
// released the drive before it comes back.
//
// file_player_stop() is called unconditionally rather than only when USB is the
// active source. What matters is that nothing is left reading the drive, and
// stopping a player that is already stopped costs one atomic read - trusting
// this task's bookkeeping instead would turn any drift in it into a read of
// freed FATFS state.
/* Which row of the Yandex list is playing. The radio status cannot answer for
 * it: a chain of tracks has no index in the station catalog, and reports
 * SIZE_MAX on purpose so that a reconnect never tries to reopen it by one. */
static atomic_size_t s_yandex_item_index = ATOMIC_VAR_INIT(PLAYER_ITEM_NONE);
// The catalog revision the row above was last checked against, by id.
static atomic_uint s_yandex_row_revision = ATOMIC_VAR_INIT(0U);

/* Which station that is, by identity - the three strings starting one takes.
 *
 * Kept beside the row because the row does not survive anything: not a
 * dashboard that comes back in another order, and not a reboot. This is what
 * "play again" starts and what the resume point is written from, and it is
 * seeded from settings.csv at boot so that autoplay has something to name.
 *
 * Written by this task and read by the UI task, so it is held under a
 * spinlock: the three strings are one identity and must not be read as two
 * halves of two different ones. */
static portMUX_TYPE s_yandex_station_lock = portMUX_INITIALIZER_UNLOCKED;
static yandex_station_t s_yandex_station;
static bool s_yandex_station_known;

/* The settings layer stores strings and knows nothing about Yandex, so its
 * sizes are set by hand there. If the catalogue ever outgrows them a resume
 * point would be silently refused, which is the sort of thing that is noticed
 * a month later. */
_Static_assert(DEVICE_LAST_YANDEX_ID_MAX > YANDEX_STATION_ID_MAX,
               "settings cannot hold a Yandex station id");
_Static_assert(DEVICE_LAST_YANDEX_NAME_MAX > YANDEX_STATION_NAME_MAX,
               "settings cannot hold a Yandex station name");
_Static_assert(DEVICE_LAST_YANDEX_FROM_MAX > YANDEX_STATION_FROM_MAX,
               "settings cannot hold a Yandex idForFrom");

static void player_yandex_remember(const yandex_station_t *station)
{
    taskENTER_CRITICAL(&s_yandex_station_lock);
    s_yandex_station = *station;
    s_yandex_station_known = true;
    taskEXIT_CRITICAL(&s_yandex_station_lock);
}

/* Starts `station` as a chain of tracks. The first link is fetched inside
 * internet_radio_start_track_chain(), so this blocks for as long as three API
 * calls take - acceptable on this task, which is the one that already blocks
 * on opening a station.
 *
 * `index` is the row it came from, or PLAYER_ITEM_NONE when it came from the
 * resume point instead and the dashboard has not been read yet. */
static bool player_yandex_start_station(const yandex_station_t *station, size_t index)
{
    /* The row goes in before the API calls, not after them. They take a
     * couple of seconds, and the snapshot names the station by this row: the
     * web page, which has only the snapshot, showed the station being left
     * for all that time - Jazz picked, "Моя волна" still on top - while the
     * panel, which remembers its own pick, was already right. A start that
     * fails puts the previous row back. */
    const size_t previous =
        atomic_exchange_explicit(&s_yandex_item_index, index, memory_order_acq_rel);
    /* idForFrom travels with the station from the dashboard precisely so this
     * call does not have to fetch it again to name where the listening began. */
    if (yandex_rotor_start(station->id, station->from) != ESP_OK) {
        ESP_LOGE(TAG, "yandex rotor did not start for %s", station->id);
        atomic_store_explicit(&s_yandex_item_index, previous, memory_order_release);
        return false;
    }
    if (!internet_radio_start_track_chain(station->name, yandex_rotor_next_url,
                                          yandex_rotor_current_url)) {
        atomic_store_explicit(&s_yandex_item_index, previous, memory_order_release);
        return false;
    }
    /* Again, for a resumed station with no row: meanwhile the snapshot may have
     * looked the old station up and written its row here. */
    atomic_store_explicit(&s_yandex_item_index, index, memory_order_release);
    player_yandex_remember(station);
    return true;
}

// Starts the station on `index` of the Yandex list.
static bool player_yandex_start(size_t index)
{
    yandex_station_t station;
    if (!yandex_catalog_station_at(index, &station)) {
        ESP_LOGW(TAG, "yandex station %u is gone from the list", (unsigned int)index);
        return false;
    }
    return player_yandex_start_station(&station, index);
}

/* Which row of the dashboard holds `id`, or PLAYER_ITEM_NONE when the list
 * does not have it - or does not exist yet, which is the boot case. */
static size_t player_yandex_row_of(const char *id)
{
    const size_t count = yandex_catalog_count();
    for (size_t row = 0U; row < count; ++row) {
        yandex_station_t listed;
        if (yandex_catalog_station_at(row, &listed) && strcmp(listed.id, id) == 0) {
            return row;
        }
    }
    return PLAYER_ITEM_NONE;
}

/* Starts the station last played, whichever row it now sits on - or none at
 * all, which is the boot case: the dashboard has not been fetched, and the
 * identity came off settings.csv. Not finding the row is no reason to refuse;
 * the station plays either way, and the row is picked up later. */
static bool player_yandex_start_remembered(void)
{
    yandex_station_t station;
    taskENTER_CRITICAL(&s_yandex_station_lock);
    const bool known = s_yandex_station_known;
    station = s_yandex_station;
    taskEXIT_CRITICAL(&s_yandex_station_lock);
    if (!known || station.id[0] == '\0') return false;
    return player_yandex_start_station(&station, player_yandex_row_of(station.id));
}

static void player_file_media_removing(void)
{
    const esp_err_t result = file_player_stop();
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "usb player did not release the drive: %s", esp_err_to_name(result));
    }
    /* Only when the picture is the drive's. Cleared unconditionally, this
     * wiped the radio station's icon, the Yandex cover and a media server's
     * album art the moment a stick was pulled - none of which came off the
     * drive or goes away with it. */
    if (player_media_removal_clears_cover(
            atomic_load_explicit(&s_active_source, memory_order_acquire))) {
        album_art_clear();
    }
    // The active source is deliberately left alone: it belongs to this task,
    // and the snapshot is rebuilt on demand from the player's own state and
    // usb_storage_media(), which both already say the drive is gone.
}

/* The Bluetooth module and the bus. Opening hands the three I2S pins to the
 * module and waits for its word that it drives them; closing asks it to let
 * go and takes them back only once it has. The order is the whole point -
 * see board_audio_release_bus() - and both run on this task, which is the
 * one that already blocks to open a station. */
/* Five, not three: a module that is connecting a phone as it is asked -
 * which is when a phone that knows it comes back - answered after the three
 * (2026-10-14). A late answer is sent back by bt_link all the same. */
#define PLAYER_BT_MODE_TIMEOUT_MS 5000U
/* The phone's last word on the volume (its own 0..127) and the percent the
 * board was set to for it; the two directions must not chase each other.
 * The board is only told the knob moved when its percent differs from the
 * one the phone's value was mapped to - the mapping is lossy (127 steps
 * onto 100), and sending the phone's value back through it moved the
 * phone's slider by a step and made the two disagree. */
static uint8_t s_bt_volume_heard = 0xFFU;
static uint8_t s_bt_volume_percent = 0xFFU;
/* The sync runs on every task that builds a snapshot - the panel's and the
 * web's - and two of them racing through it with one stale reading between
 * them put an older value on the board after a newer one, now and then,
 * while a phone's slider was being dragged. One at a time. */
static SemaphoreHandle_t s_bt_volume_lock;

static uint32_t player_now_ms(void);

/* The phone's sound through this board, on a board with bt_din wired: the bus
 * stays ours and the module's samples are read off a line of their own, into
 * the same output as every other source - which is what gives Bluetooth the
 * tone, the level and any output other than the DAC. */
#define PLAYER_BT_PIPE_STACK 4096
#define PLAYER_BT_PIPE_BYTES 1024U
#define PLAYER_BT_PIPE_IO_MS 100U
#define PLAYER_BT_PIPE_IDLE_MS 50U
#define PLAYER_BT_PIPE_STOP_WAIT_MS 1000U
#define PLAYER_BT_RATE_CHECK_MS 200U
// A module too old to say would otherwise find out only by silence.
#define PLAYER_BT_VERSION_WAIT_MS 3000U

static atomic_bool s_bt_pipe_wanted = ATOMIC_VAR_INIT(false);
/* When a module too old for bt_din was last refused, for the few seconds that
 * is news: the source simply does not open, and nothing else would say why. */
static atomic_uint s_bt_module_old_at_ms = ATOMIC_VAR_INIT(0U);
static atomic_bool s_bt_pipe_playing = ATOMIC_VAR_INIT(false);

static void player_bt_pipe_stop_output(void)
{
    // Output first: the input's channels are only dropped with it stopped.
    (void)board_audio_set_enabled(false);
    (void)board_audio_capture_set_enabled(false);
    (void)board_audio_capture_select(false);
    atomic_store_explicit(&s_bt_pipe_playing, false, memory_order_release);
}

static uint32_t player_bt_phone_rate(void)
{
    bt_link_brief_t brief;
    bt_link_brief(&brief);
    return brief.status.sample_rate != 0U ? brief.status.sample_rate : AUDIO_DEFAULT_SAMPLE_RATE;
}

static void player_bt_pipe_task(void *arg)
{
    (void)arg;
    uint8_t *block = heap_caps_malloc(PLAYER_BT_PIPE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (block == NULL) block = heap_caps_malloc(PLAYER_BT_PIPE_BYTES, MALLOC_CAP_INTERNAL);
    if (block == NULL) {
        ESP_LOGE(TAG, "bluetooth: no memory for the I2S pipe");
        vTaskDelete(NULL);
        return;
    }
    uint32_t rate = 0U;
    uint32_t rate_checked = 0U;
    for (;;) {
        const bool play = atomic_load_explicit(&s_bt_pipe_wanted, memory_order_acquire);
        const bool playing = atomic_load_explicit(&s_bt_pipe_playing, memory_order_acquire);
        if (!play) {
            if (playing) player_bt_pipe_stop_output();
            vTaskDelay(pdMS_TO_TICKS(PLAYER_BT_PIPE_IDLE_MS));
            continue;
        }
        const uint32_t now = player_now_ms();
        if (!playing) {
            /* The input goes on before the output: turning it on makes the
             * channels again, which the output has to be stopped for. */
            rate = player_bt_phone_rate();
            rate_checked = now;
            if (board_audio_capture_select(true) != ESP_OK ||
                board_audio_set_sample_rate(rate) != ESP_OK ||
                board_audio_capture_set_enabled(true) != ESP_OK ||
                board_audio_set_enabled(true) != ESP_OK) {
                ESP_LOGW(TAG, "bluetooth: the I2S pipe did not start");
                player_bt_pipe_stop_output();
                vTaskDelay(pdMS_TO_TICKS(PLAYER_BT_PIPE_STOP_WAIT_MS));
                continue;
            }
            atomic_store_explicit(&s_bt_pipe_playing, true, memory_order_release);
            ESP_LOGI(TAG, "bluetooth: sound over I2S at %u Hz", (unsigned)rate);
        } else if ((uint32_t)(now - rate_checked) >= PLAYER_BT_RATE_CHECK_MS) {
            rate_checked = now;
            const uint32_t phone = player_bt_phone_rate();
            if (phone != rate && board_audio_set_sample_rate(phone) == ESP_OK) {
                rate = phone;
                ESP_LOGI(TAG, "bluetooth: the phone moved to %u Hz", (unsigned)rate);
            }
        }
        size_t read = 0U;
        if (board_audio_capture_read(block, PLAYER_BT_PIPE_BYTES, &read, PLAYER_BT_PIPE_IO_MS) ==
                ESP_OK &&
            read > 0U) {
            size_t written = 0U;
            (void)board_audio_write(block, read, &written, PLAYER_BT_PIPE_IO_MS);
        }
    }
}

static void player_bt_pipe_run(bool run)
{
    atomic_store_explicit(&s_bt_pipe_wanted, run, memory_order_release);
    /* Started and stopped both waited out: the module wants the clock running
     * when it is told to follow it, and the next source finds the output free. */
    const uint32_t started = player_now_ms();
    while (atomic_load_explicit(&s_bt_pipe_playing, memory_order_acquire) != run &&
           (uint32_t)(player_now_ms() - started) < PLAYER_BT_PIPE_STOP_WAIT_MS) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static bool player_bt_open(void)
{
    const bool through_s3 = board_bt_through_s3();
    if (through_s3) {
        if (!bt_link_module_can_follow(PLAYER_BT_VERSION_WAIT_MS)) {
            ESP_LOGW(TAG, "bluetooth: bt_din is wired, but the module's firmware cannot follow "
                          "the bus: update jradio-bt");
            atomic_store_explicit(&s_bt_module_old_at_ms, player_now_ms(), memory_order_release);
            return false;
        }
        player_bt_pipe_run(true);
    } else if (board_audio_release_bus() != ESP_OK) {
        ESP_LOGW(TAG, "bluetooth: bus not released");
        return false;
    }
    const esp_err_t err = bt_link_set_mode(JBT_MODE_SINK, PLAYER_BT_MODE_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "bluetooth: module did not take the bus: %s", esp_err_to_name(err));
        if (through_s3) {
            player_bt_pipe_run(false);
        } else {
            (void)board_audio_reclaim_bus();
        }
        return false;
    }
    s_bt_volume_percent = board_audio_volume();
    (void)bt_link_set_volume(bt_link_volume_to_module(s_bt_volume_percent));
    bt_link_brief_t brief;
    bt_link_brief(&brief);
    s_bt_volume_heard = brief.status.volume;
    /* No phone yet: be found. A phone that knows us comes back on its own,
     * and the window closes by itself once one is connected. */
    if (brief.status.connection != JBT_CONN_CONNECTED) (void)bt_link_pairing(true);
    return true;
}

static void player_bt_close(void)
{
    (void)bt_link_pairing(false);
    /* Through the S3, its output goes quiet before the module is told to
     * stop. The other way round the pipe went on reading the data line for
     * as long as its stop takes, while the module wound down and let go of
     * its pin - and played what it read: a buzz, "ЗЗЗыЗЗы", on leaving
     * Bluetooth for another source or for sleep (forum, 2026-11-26). */
    const bool through_s3 = board_bt_through_s3();
    if (through_s3) player_bt_pipe_run(false);
    const esp_err_t err = bt_link_set_mode(JBT_MODE_OFF, PLAYER_BT_MODE_TIMEOUT_MS);
    if (err != ESP_OK) {
        /* Taking the bus back over a module still driving it would be two
         * drivers on one wire; but a module that does not answer is not
         * driving anything either - it is gone. The series resistors cover
         * the remaining case, a module that answers late. */
        ESP_LOGW(TAG, "bluetooth: module did not release the bus: %s", esp_err_to_name(err));
    }
    if (!through_s3) (void)board_audio_reclaim_bus();
    album_art_clear();
}

/* The FM tuner. Its sound is the module's own analogue output, so nothing
 * here touches the I2S bus: opening is powering the chip and tuning it,
 * closing is powering it down. The pause is the chip's mute. */
#define PLAYER_FM_START_KHZ 87500U
/* A seek clears STC as it starts, but a status read in the same breath can
 * still see the last tune's. */
#define PLAYER_FM_SEEK_SETTLE_MS 60U
// And after a plain tune, before the first seek of a scan leaves from it.
#define FM_SCAN_SETTLE_AFTER_TUNE_MS 100U

// The frequency to come back to: handed over from settings, then followed.
static atomic_uint s_fm_khz = ATOMIC_VAR_INIT(0U);
// See player_control_set_fm_gain().
static atomic_int s_fm_gain_db = ATOMIC_VAR_INIT(0);
static atomic_bool s_fm_on = ATOMIC_VAR_INIT(false);
static atomic_bool s_fm_muted = ATOMIC_VAR_INIT(false);
static atomic_bool s_fm_failed = ATOMIC_VAR_INIT(false);
static atomic_bool s_fm_seeking = ATOMIC_VAR_INIT(false);
static atomic_uint s_fm_seek_started_ms = ATOMIC_VAR_INIT(0U);
// The last status the monitor read, for every task that builds a snapshot.
static SemaphoreHandle_t s_fm_lock;
static rda5807_status_t s_fm_status;
static bool s_fm_status_seen;
static uint8_t s_fm_volume_sent = 0xFFU;
// The scale last shown, for its hysteresis; -1 before the first reading.
static int s_fm_signal_bars = -1;

static uint32_t player_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* The knob's percent onto the chip's 16 steps. Zero stays zero; anything
 * above it is at least the first step, so the knob never goes quiet a click
 * before its end. */
static uint8_t player_fm_volume_for(uint8_t percent)
{
    if (percent == 0U) return 0U;
    return (uint8_t)((percent * RDA5807_VOLUME_MAX + 99U) / 100U);
}

/* What the tuner sends at over I2S. At full, FM came out louder than the
 * internet stations at the same place on the knob; three steps down is
 * closer to them. */
#define PLAYER_FM_I2S_VOLUME 12U
/* Into an ADC the tuner's own analogue output is what is converted, and the
 * conversion has the range to spare - 15 is a start, to be set by ear when
 * the first board is on the bench. */
#define PLAYER_FM_ADC_VOLUME 15U

static void player_fm_sync_volume(void)
{
    /* Once the sound is on I2S - from the chip or through an ADC - the knob is
     * the board's own, applied to the samples on their way to the DAC like
     * every other source's; the tuner sends at a fixed level. */
    const uint8_t volume = board_fm_chip_i2s() ? PLAYER_FM_I2S_VOLUME
                           : board_fm_captured() ? PLAYER_FM_ADC_VOLUME
                                                 : player_fm_volume_for(board_audio_volume());
    if (volume == s_fm_volume_sent) return;
    if (fm_tuner_set_volume(volume) == ESP_OK) s_fm_volume_sent = volume;
}

static bool player_fm_scanning(void);
static void player_fm_rds_reset(void);
static void player_fm_pipe_run(bool run);

static bool player_fm_open(void)
{
    uint32_t khz = atomic_load_explicit(&s_fm_khz, memory_order_acquire);
    if (khz == 0U) khz = PLAYER_FM_START_KHZ;
    if (player_fm_scanning()) {
        // The scan puts the tuner here when it is done.
        atomic_store_explicit(&s_fm_khz, khz, memory_order_release);
        atomic_store_explicit(&s_fm_muted, false, memory_order_release);
        atomic_store_explicit(&s_fm_failed, false, memory_order_release);
        atomic_store_explicit(&s_fm_on, true, memory_order_release);
        return true;
    }
    player_fm_rds_reset();
    esp_err_t err = fm_tuner_power(true);
    if (err == ESP_OK) err = fm_tuner_set_muted(false);
    if (err == ESP_OK) err = fm_tuner_tune(khz);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "fm: the tuner did not start: %s", esp_err_to_name(err));
        (void)fm_tuner_power(false);
        atomic_store_explicit(&s_fm_failed, true, memory_order_release);
        return false;
    }
    s_fm_volume_sent = 0xFFU;
    player_fm_sync_volume();
    atomic_store_explicit(&s_fm_khz, khz, memory_order_release);
    atomic_store_explicit(&s_fm_muted, false, memory_order_release);
    atomic_store_explicit(&s_fm_seeking, false, memory_order_release);
    atomic_store_explicit(&s_fm_failed, false, memory_order_release);
    atomic_store_explicit(&s_fm_on, true, memory_order_release);
    player_fm_pipe_run(true);
    ESP_LOGI(TAG, "fm: on at %u kHz", (unsigned)khz);
    return true;
}

static void player_fm_close(void)
{
    // The output is let go before anything else may start on it.
    player_fm_pipe_run(false);
    atomic_store_explicit(&s_fm_on, false, memory_order_release);
    atomic_store_explicit(&s_fm_seeking, false, memory_order_release);
    // A scan in progress powers the chip down itself when it ends.
    if (!player_fm_scanning()) (void)fm_tuner_power(false);
}

static void player_fm_mute(bool muted)
{
    if (player_fm_scanning() || fm_tuner_set_muted(muted) == ESP_OK) {
        atomic_store_explicit(&s_fm_muted, muted, memory_order_release);
    }
}

/* A preset: straight to its frequency, and heard - choosing a station while
 * paused is asking to hear it. */
static void player_fm_tune(uint32_t khz)
{
    atomic_store_explicit(&s_fm_khz, khz, memory_order_release);
    atomic_store_explicit(&s_fm_seeking, false, memory_order_release);
    if (!atomic_load_explicit(&s_fm_on, memory_order_acquire)) {
        (void)player_fm_open();
        return;
    }
    if (player_fm_scanning()) {
        atomic_store_explicit(&s_fm_muted, false, memory_order_release);
        return;
    }
    player_fm_rds_reset();
    if (fm_tuner_tune(khz) == ESP_OK) player_fm_mute(false);
}

/* ---- The tuner's sound over I2S -------------------------------------------
 *
 * On a board whose tuner sends its sound to the S3, the sound is read off
 * I2S0's input and written to the DAC block by block, through the same
 * board_audio_write() as a decoded stream: the knob, the meter and the health
 * log come with it. Both directions run on one pair of clocks, so what comes
 * in is exactly what goes out and nothing can drift or need buffering. A
 * pause stops the output the way a paused stream's does, rather than sending
 * the chip's silence to a DAC that would log it as a fault. */
/* 3072 left 816 bytes once the tone shelves ran on this stack (a 256-byte
 * chunk and the coefficient maths); it is in PSRAM, so the margin is free. */
#define PLAYER_FM_PIPE_STACK 4096
#define PLAYER_FM_PIPE_BYTES 1024U
#define PLAYER_FM_PIPE_IO_MS 100U
#define PLAYER_FM_PIPE_IDLE_MS 50U
#define PLAYER_FM_PIPE_STOP_WAIT_MS 1000U
// Half a second of stereo 16-bit at the pipe's rate.
#define PLAYER_FM_PIPE_DEAD_BYTES (AUDIO_DEFAULT_SAMPLE_RATE * 4U / 2U)
// Out of 32767: dither, not sound.
#define PLAYER_FM_PIPE_DEAD_LEVEL 4

static atomic_bool s_fm_pipe_wanted = ATOMIC_VAR_INIT(false);
// Whether the output is ours right now; the close waits for it to drop.
static atomic_bool s_fm_pipe_playing = ATOMIC_VAR_INIT(false);

static void player_fm_pipe_stop_output(void)
{
    // Output first: the input's channels are only dropped with it stopped.
    (void)board_audio_set_enabled(false);
    (void)board_audio_capture_set_enabled(false);
    atomic_store_explicit(&s_fm_pipe_playing, false, memory_order_release);
}

static void player_fm_pipe_task(void *arg)
{
    (void)arg;
    uint8_t *block = heap_caps_malloc(PLAYER_FM_PIPE_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (block == NULL) block = heap_caps_malloc(PLAYER_FM_PIPE_BYTES, MALLOC_CAP_INTERNAL);
    if (block == NULL) {
        ESP_LOGE(TAG, "fm: no memory for the I2S pipe");
        vTaskDelete(NULL);
        return;
    }
    // The RDA5807FP sends its own full-scale samples; only the ADC's are short.
    const bool adc = board_has_adc();
    size_t silent_bytes = 0U;
    for (;;) {
        const bool play = atomic_load_explicit(&s_fm_pipe_wanted, memory_order_acquire) &&
                          !atomic_load_explicit(&s_fm_muted, memory_order_acquire) &&
                          !player_fm_scanning();
        const bool playing = atomic_load_explicit(&s_fm_pipe_playing, memory_order_acquire);
        if (!play) {
            if (playing) player_fm_pipe_stop_output();
            vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_PIPE_IDLE_MS));
            continue;
        }
        if (!playing) {
            /* The rate the tuner is sent clocks at; it follows whatever it is
             * given, and the DAC's default is as good as any. The input goes
             * on before the output: turning it on makes the channels again,
             * which the output has to be stopped for. */
            if (board_audio_set_sample_rate(AUDIO_DEFAULT_SAMPLE_RATE) != ESP_OK ||
                board_audio_capture_set_enabled(true) != ESP_OK ||
                board_audio_set_enabled(true) != ESP_OK) {
                ESP_LOGW(TAG, "fm: the I2S pipe did not start");
                player_fm_pipe_stop_output();
                vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_PIPE_STOP_WAIT_MS));
                continue;
            }
            atomic_store_explicit(&s_fm_pipe_playing, true, memory_order_release);
            ESP_LOGI(TAG, "fm: sound over I2S at %u Hz", (unsigned)AUDIO_DEFAULT_SAMPLE_RATE);
        }
        size_t read = 0U;
        if (board_audio_capture_read(block, PLAYER_FM_PIPE_BYTES, &read, PLAYER_FM_PIPE_IO_MS) ==
                ESP_OK &&
            read > 0U) {
            /* Even static between stations is louder than this, so half a
             * second of it is the tuner gone quiet, not the air: its setup
             * is checked, and put back. Not exact zeros - a muted chip sends
             * a bit of dither, and that missed the first version. Measured
             * before the ADC's gain, which the level was chosen without. */
            int16_t *samples = (int16_t *)block;
            const size_t count = read / sizeof(int16_t);
            bool silent = true;
            for (size_t i = 0U; i < count && silent; ++i) {
                silent = samples[i] <= PLAYER_FM_PIPE_DEAD_LEVEL &&
                         samples[i] >= -PLAYER_FM_PIPE_DEAD_LEVEL;
            }
            player_fm_apply_gain(
                samples, count,
                player_fm_gain_q12(atomic_load_explicit(&s_fm_gain_db, memory_order_relaxed),
                                   adc));
            size_t written = 0U;
            (void)board_audio_write(block, read, &written, PLAYER_FM_PIPE_IO_MS);
            // As heard, after the gain: the same sound a station's decoder hands over.
            song_id_feed(samples, written / 4U, AUDIO_DEFAULT_SAMPLE_RATE);
            silent_bytes = silent ? silent_bytes + read : 0U;
            if (silent_bytes >= PLAYER_FM_PIPE_DEAD_BYTES) {
                silent_bytes = 0U;
                (void)fm_tuner_repair();
            }
        }
    }
}

static void player_fm_pipe_run(bool run)
{
    if (!board_fm_captured()) return;
    atomic_store_explicit(&s_fm_pipe_wanted, run, memory_order_release);
    if (run) return;
    /* Waited out, so the next source finds the output free rather than
     * racing the last block of FM onto it. */
    const uint32_t started = player_now_ms();
    while (atomic_load_explicit(&s_fm_pipe_playing, memory_order_acquire) &&
           (uint32_t)(player_now_ms() - started) < PLAYER_FM_PIPE_STOP_WAIT_MS) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* RDS for the station on the air, fed by its own task and read by the faces.
 * Under s_fm_lock. Started again whenever the tuner moves: what was
 * collected belongs to the station it has left. */
static rds_decoder_t s_fm_rds;

static void player_fm_rds_reset(void)
{
    if (s_fm_lock == NULL) return;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    rds_decoder_reset(&s_fm_rds);
    xSemaphoreGive(s_fm_lock);
}

static void player_fm_seek(bool up)
{
    if (player_fm_scanning()) return;
    player_fm_rds_reset();
    if (fm_tuner_seek(up) != ESP_OK) return;
    atomic_store_explicit(&s_fm_seek_started_ms, player_now_ms(), memory_order_release);
    atomic_store_explicit(&s_fm_seeking, true, memory_order_release);
}

/* The chip's status as the monitor last read it. Every task that builds a
 * snapshot asks, so nothing here touches the bus: it used to, and the web
 * broadcaster - 4 KB of stack - overflowed and took the board down, logging
 * an I2C read spoiled by the FP's own I2S clock on the bench's wires. */
static bool player_fm_status(rda5807_status_t *status, int *bars)
{
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    *status = s_fm_status;
    *bars = s_fm_signal_bars;
    const bool seen = s_fm_status_seen;
    xSemaphoreGive(s_fm_lock);
    return seen;
}

void player_control_set_fm_frequency(uint32_t khz)
{
    atomic_store_explicit(&s_fm_khz, khz, memory_order_release);
}

void player_control_set_fm_gain(int db)
{
    atomic_store_explicit(&s_fm_gain_db, db, memory_order_relaxed);
}

/* The presets, read from fm_presets.csv at boot and again whenever the web
 * page saves it. In PSRAM: three kilobytes the internal heap has no room to
 * spare for. Read and written under s_fm_lock, like the status. */
static fm_presets_t *s_fm_presets;

static void *player_fm_alloc(size_t size)
{
    void *memory = heap_caps_calloc(1U, size, MALLOC_CAP_SPIRAM);
    if (memory == NULL) memory = heap_caps_calloc(1U, size, MALLOC_CAP_INTERNAL);
    return memory;
}

void player_control_fm_presets_reload(void)
{
    if (s_fm_lock == NULL) return;
    if (s_fm_presets == NULL) s_fm_presets = player_fm_alloc(sizeof(*s_fm_presets));
    char *text = player_fm_alloc(FM_PRESETS_TEXT_MAX_LEN);
    if (s_fm_presets == NULL || text == NULL) {
        ESP_LOGW(TAG, "fm: no memory for the presets");
        free(text);
        return;
    }
    size_t length = 0U;
    FILE *file = fopen(FM_PRESETS_PATH, "r");
    if (file != NULL) {
        length = fread(text, 1U, FM_PRESETS_TEXT_MAX_LEN - 1U, file);
        fclose(file);
    }
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const size_t skipped = fm_presets_parse(text, length, s_fm_presets);
    const size_t count = s_fm_presets->count;
    xSemaphoreGive(s_fm_lock);
    free(text);
    if (count > 0U || skipped > 0U) {
        ESP_LOGI(TAG, "fm: %u presets%s", (unsigned)count, skipped > 0U ? ", some lines skipped" : "");
    }
    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
}

size_t player_control_fm_preset_count(void)
{
    if (s_fm_presets == NULL) return 0U;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const size_t count = s_fm_presets->count;
    xSemaphoreGive(s_fm_lock);
    return count;
}

bool player_control_fm_preset_at(size_t index, fm_preset_t *preset)
{
    if (s_fm_presets == NULL || preset == NULL) return false;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const bool found = index < s_fm_presets->count;
    if (found) *preset = s_fm_presets->presets[index];
    xSemaphoreGive(s_fm_lock);
    return found;
}

bool player_control_fm_icon_in_use(const char *icon)
{
    if (s_fm_presets == NULL || icon == NULL || icon[0] == '\0') return false;
    bool used = false;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    for (size_t index = 0U; index < s_fm_presets->count && !used; ++index) {
        used = strcmp(s_fm_presets->presets[index].icon, icon) == 0;
    }
    xSemaphoreGive(s_fm_lock);
    return used;
}

/* Writes the presets as they are in memory to their file, beside it and
 * renamed over it, as the web page does. False when it could not. */
static bool player_fm_presets_save(void)
{
    char *text = player_fm_alloc(FM_PRESETS_TEXT_MAX_LEN);
    fm_presets_t *copy = player_fm_alloc(sizeof(*copy));
    if (text == NULL || copy == NULL) {
        free(text);
        free(copy);
        return false;
    }
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    *copy = *s_fm_presets;
    xSemaphoreGive(s_fm_lock);
    const size_t length = fm_presets_write(copy, text, FM_PRESETS_TEXT_MAX_LEN);
    free(copy);
    bool saved = false;
    FILE *file = fopen(FM_PRESETS_TEMP_PATH, "w");
    if (file != NULL) {
        saved = fwrite(text, 1U, length, file) == length;
        saved = fclose(file) == 0 && saved;
    }
    free(text);
    if (!saved || rename(FM_PRESETS_TEMP_PATH, FM_PRESETS_PATH) != 0) {
        (void)unlink(FM_PRESETS_TEMP_PATH);
        return false;
    }
    return true;
}

static size_t player_fm_preset_index(uint32_t khz)
{
    if (s_fm_presets == NULL) return PLAYER_ITEM_NONE;
    size_t index = PLAYER_ITEM_NONE;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    if (!fm_presets_find(s_fm_presets, khz, &index)) index = PLAYER_ITEM_NONE;
    xSemaphoreGive(s_fm_lock);
    return index;
}

/* ---- The scan -------------------------------------------------------------
 *
 * One pass up the band with the chip's own seek, for the web page's FM
 * section: what it finds is offered there to be named and kept. It runs on a
 * task of its own because a pass takes half a minute and the HTTP worker and
 * the player task both have other people to answer. The tuner is muted for
 * it and put back as it was found; the player's own FM commands, arriving
 * meanwhile, only move what it will be put back to. */
#define PLAYER_FM_SCAN_STACK 3072
#define PLAYER_FM_SCAN_STEP_MS 6000U
#define PLAYER_FM_SCAN_POLL_MS 30U
#define PLAYER_FM_SCAN_MEASURE_MS 250U
/* How long a station is listened to for its name. A PS takes four groups,
 * each sent twice to be believed and the whole message twice when the
 * station rotates several, at about eleven groups a second among the others:
 * two seconds was not always enough for one that does. A station whose first
 * name is only its frequency is given longer for the real one it sends in
 * turn with it. One that sends no RDS at all is left after a second, so the
 * many that do not cost a pass little. */
#define PLAYER_FM_SCAN_NAME_MS 4000U
#define PLAYER_FM_SCAN_BETTER_NAME_MS 8000U
#define PLAYER_FM_SCAN_NO_RDS_MS 1000U
#define PLAYER_FM_RDS_POLL_MS 40U

static atomic_bool s_fm_scanning = ATOMIC_VAR_INIT(false);
static atomic_uint s_fm_scan_khz = ATOMIC_VAR_INIT(0U);
static player_fm_found_t s_fm_found[FM_PRESETS_MAX];
static size_t s_fm_found_count;

static bool player_fm_scanning(void)
{
    return atomic_load_explicit(&s_fm_scanning, memory_order_acquire);
}

/* One seek up, waited out. False when it found nothing or the band ran out. */
static bool player_fm_scan_step(uint32_t after_khz, rda5807_status_t *found)
{
    if (fm_tuner_seek(true) != ESP_OK) return false;
    vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_SEEK_SETTLE_MS));
    const uint32_t started = player_now_ms();
    while ((uint32_t)(player_now_ms() - started) < PLAYER_FM_SCAN_STEP_MS) {
        /* The bus is shared with the touch panel, and on Ден's 535 bench
         * (2026-12-12) a read around an I2C timeout came back as 138.1 MHz
         * with the seek "complete", which ended the pass halfway up the band.
         * An end is believed only when a second read says the same. */
        rda5807_status_t again;
        if (fm_tuner_status(found) == ESP_OK && found->khz >= RDA5807_BAND_MIN_KHZ &&
            found->khz <= RDA5807_BAND_MAX_KHZ) {
            atomic_store_explicit(&s_fm_scan_khz, found->khz, memory_order_release);
            if (found->tune_complete &&
                (fm_tuner_status(&again) != ESP_OK || !again.tune_complete ||
                 again.seek_failed != found->seek_failed || again.khz != found->khz)) {
                ESP_LOGW(TAG, "fm: scan read %lu kHz once, not twice; reading again",
                         (unsigned long)found->khz);
            } else if (found->tune_complete) {
                if (found->seek_failed || found->khz <= after_khz) return false;
                /* The level and the stereo flag are measured after the
                 * stop, not by it: read at once they said 0 for every
                 * station on the bench. */
                vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_SCAN_MEASURE_MS));
                rda5807_status_t settled;
                if (fm_tuner_status(&settled) == ESP_OK) {
                    found->rssi = settled.rssi;
                    found->stereo = settled.stereo;
                }
                return true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_SCAN_POLL_MS));
    }
    return false;
}

/* The station's RDS name. The first one heard, unless it only repeats the
 * frequency: then the wait is stretched for a better one, and the frequency
 * is what is kept if none comes. */
static void player_fm_scan_name(uint32_t khz, char *name, size_t size)
{
    rds_decoder_t decoder;
    rds_decoder_reset(&decoder);
    name[0] = '\0';
    uint32_t limit = PLAYER_FM_SCAN_NAME_MS;
    bool heard = false;
    uint16_t last_pi = 0U;
    const uint32_t started = player_now_ms();
    while ((uint32_t)(player_now_ms() - started) < limit) {
        if (!heard && (uint32_t)(player_now_ms() - started) >= PLAYER_FM_SCAN_NO_RDS_MS) return;
        uint16_t blocks[4];
        bool ready = false;
        bool block_a_ok = false;
        bool block_b_ok = false;
        if (fm_tuner_read_rds(blocks, &ready, &block_a_ok, &block_b_ok) != ESP_OK || !ready) {
            vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_RDS_POLL_MS));
            continue;
        }
        /* The same station code twice running, not merely a group: the noise
         * of a weak station arrives as groups too, but with a different code
         * each time. */
        heard = heard || (block_a_ok && blocks[0] != 0U && blocks[0] == last_pi);
        if (block_a_ok) last_pi = blocks[0];
        const bool changed = rds_decoder_feed(&decoder, blocks, block_a_ok, block_b_ok);
        if (changed && decoder.ps_text[0] != '\0') {
            if (!player_fm_name_is_frequency(decoder.ps_text, khz)) {
                snprintf(name, size, "%s", decoder.ps_text);
                return;
            }
            if (name[0] == '\0') snprintf(name, size, "%s", decoder.ps_text);
            limit = PLAYER_FM_SCAN_BETTER_NAME_MS;
        }
        vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_RDS_POLL_MS));
    }
}

static void player_fm_scan_task(void *arg)
{
    (void)arg;
    esp_err_t err = ESP_OK;
    if (!atomic_load_explicit(&s_fm_on, memory_order_acquire)) err = fm_tuner_power(true);
    if (err == ESP_OK) err = fm_tuner_set_muted(true);
    if (err == ESP_OK) err = fm_tuner_tune(RDA5807_BAND_MIN_KHZ);
    vTaskDelay(pdMS_TO_TICKS(FM_SCAN_SETTLE_AFTER_TUNE_MS));
    uint32_t last = RDA5807_BAND_MIN_KHZ;
    // The last stop, and the level of the station kept for it.
    uint32_t last_stop = 0U;
    uint8_t kept_rssi = 0U;
    rda5807_status_t status;
    while (err == ESP_OK && player_fm_scan_step(last, &status)) {
        last = status.khz;
        const player_fm_scan_step_t step =
            player_fm_scan_merge(last_stop, kept_rssi, status.khz, status.rssi);
        last_stop = status.khz;
        // The weaker half of a pair is not even listened to for a name.
        if (step == PLAYER_FM_SCAN_DROP) continue;
        kept_rssi = status.rssi;
        player_fm_found_t found = {
            .khz = status.khz,
            .bars = (uint8_t)player_fm_signal_bars(status.rssi, -1),
            .stereo = status.stereo,
        };
        player_fm_scan_name(found.khz, found.name, sizeof(found.name));
        xSemaphoreTake(s_fm_lock, portMAX_DELAY);
        bool room = true;
        if (step == PLAYER_FM_SCAN_REPLACE && s_fm_found_count > 0U) {
            player_fm_found_t *kept = &s_fm_found[s_fm_found_count - 1U];
            // A name heard on either half is the station's.
            if (found.name[0] == '\0') memcpy(found.name, kept->name, sizeof(found.name));
            *kept = found;
        } else {
            room = s_fm_found_count < FM_PRESETS_MAX;
            if (room) s_fm_found[s_fm_found_count++] = found;
        }
        xSemaphoreGive(s_fm_lock);
        if (!room || status.khz >= RDA5807_BAND_MAX_KHZ) break;
    }
    /* On the first station found, which is the first preset once the page has
     * made the list of them - the band's low end, where the pass began, is
     * mostly hiss. With nothing found, back as it was, or as the player has
     * since asked for: a preset chosen during the pass is where it lands. */
    if (atomic_load_explicit(&s_fm_on, memory_order_acquire)) {
        xSemaphoreTake(s_fm_lock, portMAX_DELAY);
        const uint32_t first = s_fm_found_count > 0U ? s_fm_found[0].khz : 0U;
        xSemaphoreGive(s_fm_lock);
        if (first != 0U) atomic_store_explicit(&s_fm_khz, first, memory_order_release);
        player_fm_rds_reset();
        (void)fm_tuner_tune(atomic_load_explicit(&s_fm_khz, memory_order_acquire));
        (void)fm_tuner_set_muted(atomic_load_explicit(&s_fm_muted, memory_order_acquire));
    } else {
        (void)fm_tuner_power(false);
    }
    ESP_LOGI(TAG, "fm: scan found %u stations", (unsigned)s_fm_found_count);
    atomic_store_explicit(&s_fm_scanning, false, memory_order_release);
    vTaskDelete(NULL);
}

/* The one task that talks to the tuner while it plays: its status, the end
 * of a seek, the RDS groups as they come (a group lasts 88 ms) and the
 * volume. Everything else reads what this left behind, so the bus - and the
 * logging its spoiled transfers cause - stays on this task's stack. It
 * sleeps while there is nothing to listen to. */
#define PLAYER_FM_RDS_STACK 3584
#define PLAYER_FM_RDS_IDLE_MS 250U

/* How often the playing chip is checked against what it was told. Not only
 * when the pipe goes silent: a chip knocked onto another channel plays that
 * channel's noise, which is not silence. A check is a dozen reads, beside
 * the poll's two to six every 40 ms. */
#define PLAYER_FM_REPAIR_MS 1000U

static void player_fm_monitor_task(void *arg)
{
    (void)arg;
    uint32_t repaired_ms = 0U;
    // The channel the last poll of a seek read, for the stop to be read twice.
    uint32_t seek_seen_khz = 0U;
    for (;;) {
        if (!atomic_load_explicit(&s_fm_on, memory_order_acquire) || player_fm_scanning()) {
            vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_RDS_IDLE_MS));
            continue;
        }
        rda5807_status_t status;
        uint16_t blocks[4];
        bool ready = false;
        bool block_a_ok = false;
        bool block_b_ok = false;
        if (fm_tuner_poll(&status, blocks, &ready, &block_a_ok, &block_b_ok) == ESP_OK) {
            const uint32_t now = player_now_ms();
            const bool seeking = atomic_load_explicit(&s_fm_seeking, memory_order_acquire);
            bool stopped = false;
            xSemaphoreTake(s_fm_lock, portMAX_DELAY);
            s_fm_signal_bars = player_fm_signal_bars(status.rssi, s_fm_signal_bars);
            s_fm_status = status;
            s_fm_status_seen = true;
            const uint32_t started =
                atomic_load_explicit(&s_fm_seek_started_ms, memory_order_acquire);
            /* The station a seek stopped on becomes the one the repair holds
             * the chip to, so it is taken from two polls that agree: one
             * spoiled read would make a stray frequency the station. */
            const bool settled = seeking && status.tune_complete &&
                                 status.khz == seek_seen_khz;
            seek_seen_khz = seeking ? status.khz : 0U;
            if (settled && (uint32_t)(now - started) >= PLAYER_FM_SEEK_SETTLE_MS) {
                atomic_store_explicit(&s_fm_seeking, false, memory_order_release);
                atomic_store_explicit(&s_fm_khz, status.khz, memory_order_release);
                stopped = true;
            }
            // Groups heard mid-seek belong to the stations it passes.
            if (ready && !seeking) (void)rds_decoder_feed(&s_fm_rds, blocks, block_a_ok, block_b_ok);
            xSemaphoreGive(s_fm_lock);
            if (stopped) {
                fm_tuner_settled(status.khz);
                ESP_LOGI(TAG, "fm: seek stopped at %u kHz%s", (unsigned)status.khz,
                         status.seek_failed ? " (nothing found)" : "");
            }
        }
        player_fm_sync_volume();
        const uint32_t now = player_now_ms();
        if (!atomic_load_explicit(&s_fm_seeking, memory_order_acquire) &&
            (uint32_t)(now - repaired_ms) >= PLAYER_FM_REPAIR_MS) {
            repaired_ms = now;
            (void)fm_tuner_repair();
        }
        vTaskDelay(pdMS_TO_TICKS(PLAYER_FM_RDS_POLL_MS));
    }
}

static bool player_fm_heard_copy(char *text, size_t text_size);

void player_control_fm_rds(char *name, size_t name_size, char *text, size_t text_size)
{
    if (name != NULL && name_size > 0U) name[0] = '\0';
    if (text != NULL && text_size > 0U) text[0] = '\0';
    if (s_fm_lock == NULL) return;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    if (name != NULL && name_size > 0U) snprintf(name, name_size, "%s", s_fm_rds.ps_text);
    if (text != NULL && text_size > 0U) snprintf(text, text_size, "%s", s_fm_rds.rt_text);
    xSemaphoreGive(s_fm_lock);
    // What was heard stands in for the radiotext, as it does for a station's title.
    if (text != NULL && text_size > 0U) (void)player_fm_heard_copy(text, text_size);
}

/* Whether the station on the air sends RDS - see rds_decoder_heard(). */
static bool player_fm_rds_heard(void)
{
    if (s_fm_lock == NULL) return false;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const bool heard = rds_decoder_heard(&s_fm_rds) || s_fm_rds.ps_text[0] != '\0';
    xSemaphoreGive(s_fm_lock);
    return heard;
}

static uint32_t player_fm_rds_revision(void)
{
    if (s_fm_lock == NULL) return 0U;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const uint32_t revision = s_fm_rds.revision;
    xSemaphoreGive(s_fm_lock);
    return revision;
}

bool player_control_fm_scan_start(void)
{
    if (!fm_tuner_present() || s_fm_lock == NULL) return false;
    bool idle = false;
    if (!atomic_compare_exchange_strong(&s_fm_scanning, &idle, true)) return false;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    s_fm_found_count = 0U;
    xSemaphoreGive(s_fm_lock);
    atomic_store_explicit(&s_fm_scan_khz, RDA5807_BAND_MIN_KHZ, memory_order_release);
    if (xTaskCreate(player_fm_scan_task, "fm_scan", PLAYER_FM_SCAN_STACK, NULL, 3, NULL) != pdPASS) {
        atomic_store_explicit(&s_fm_scanning, false, memory_order_release);
        return false;
    }
    ESP_LOGI(TAG, "fm: scan started");
    return true;
}

bool player_control_fm_scan_status(uint32_t *khz, player_fm_found_t *found, size_t capacity,
                                   size_t *count)
{
    if (khz != NULL) *khz = atomic_load_explicit(&s_fm_scan_khz, memory_order_acquire);
    size_t copied = 0U;
    if (s_fm_lock != NULL) {
        xSemaphoreTake(s_fm_lock, portMAX_DELAY);
        for (; copied < s_fm_found_count && copied < capacity && found != NULL; ++copied) {
            found[copied] = s_fm_found[copied];
        }
        xSemaphoreGive(s_fm_lock);
    }
    if (count != NULL) *count = copied;
    return player_fm_scanning();
}

/* The knob and the phone's slider, kept the same: the knob's change goes to
 * the module, the phone's comes back to the board so the panel shows it. */
static void player_bt_sync_volume(void)
{
    /* The module's word is read inside the lock, so a task that got here
     * second cannot be holding an older reading than the one that got here
     * first. */
    if (s_bt_volume_lock == NULL) return;
    xSemaphoreTake(s_bt_volume_lock, portMAX_DELAY);
    bt_link_brief_t brief;
    bt_link_brief(&brief);
    if (brief.status.volume != s_bt_volume_heard) {
        s_bt_volume_heard = brief.status.volume;
        s_bt_volume_percent = bt_link_volume_to_percent(brief.status.volume);
        board_audio_set_volume(s_bt_volume_percent);
    } else {
        const uint8_t percent = board_audio_volume();
        if (percent != s_bt_volume_percent) {
            s_bt_volume_percent = percent;
            (void)bt_link_set_volume(bt_link_volume_to_module(percent));
        }
    }
    xSemaphoreGive(s_bt_volume_lock);
}

static bool player_stop_active_source(audio_source_t source)
{
    if (source == AUDIO_SOURCE_BLUETOOTH) {
        player_bt_close();
    } else if (source == AUDIO_SOURCE_FM) {
        player_fm_close();
    } else if (audio_source_is_stations(source)) {
        const esp_err_t result = internet_radio_stop();
        if (result != ESP_OK) {
            ESP_LOGW(TAG, "internet radio stop failed: %s", esp_err_to_name(result));
            s_stop_unfinished = true;
            return false;
        }
        if (source == AUDIO_SOURCE_YANDEX) {
            /* After the decoder has stopped, so nothing is inside a call that
             * reads the rotor's buffer while it is being freed. The chain's
             * position is kept: coming back to the same station should not
             * replay what was already heard. */
            yandex_rotor_stop();
            /* The picture belonged to the track that just stopped; leaving it
             * up would outlast what it describes. */
            album_art_clear();
            atomic_store_explicit(&s_yandex_item_index, PLAYER_ITEM_NONE,
                                  memory_order_release);
        }
    } else if (source == AUDIO_SOURCE_DLNA) {
        /* A media server's tracks play through the radio's own path - they are
         * HTTP streams that end - so this stops the same way a station does.
         * What is different is the release afterwards: a listing, a response
         * buffer and the search results are some 130 KB of PSRAM that nothing
         * needs while another source is playing. */
        const esp_err_t result = internet_radio_stop();
        if (result != ESP_OK) {
            ESP_LOGW(TAG, "internet radio stop failed: %s", esp_err_to_name(result));
            s_stop_unfinished = true;
            return false;
        }
        album_art_clear();
        dlna_source_close();
    } else if (audio_source_is_files(source)) {
        const esp_err_t result = file_player_stop();
        if (result != ESP_OK) {
            ESP_LOGW(TAG, "file player stop failed: %s", esp_err_to_name(result));
            return false;
        }
        /* Only on a real stop, never between tracks: advancing goes straight
         * to the next play(), so a cover shared by a whole album stays on the
         * screen instead of being decoded again for every track. */
        album_art_clear();
        // Nothing is playing any more, so there is no listing to reveal.
        player_set_playing_file(NULL, NULL);
        /* And the card goes back in its box. The order is the whole point:
         * file_player_stop() has returned, so nothing is inside fread() on the
         * volume this is about to tear down - the same contract the USB
         * removal callback has to honour, only here we choose the moment.
         *
         * Unmounting rather than holding it is what keeps the ~2.4 KB of
         * internal SRAM a mount costs out of the radio's way; see
         * sd_storage_mount(). */
        if (source == AUDIO_SOURCE_SD) {
            (void)sd_storage_unmount();
        }
    }

    const audio_source_result_t result = audio_source_manager_stop(&s_manager, source);
    if (result == AUDIO_SOURCE_OK) {
        atomic_store_explicit(&s_active_source, AUDIO_SOURCE_NONE, memory_order_release);
        s_stop_unfinished = false;
        return true;
    }
    ESP_LOGW(TAG, "audio source stop failed: source=%d result=%d", (int)source, (int)result);
    return false;
}

/* The radio can start playing while no source has been selected: PLAY after a
 * reboot restores the saved station, and a list row is now accepted as well.
 * Leaving the source unset there put the snapshot in a "playing, no source"
 * state, and everything that asks audio_source_is_stations() - the next
 * station, the neighbouring track, selecting a row - was then dropped in
 * silence. */
/* The address of a station being tried from the playlist editor. Written by
 * the web server's single worker and read by this task; the mutex is there for
 * the crossing, not for contention. */
static char s_test_url[STATION_CATALOG_URL_MAX_LEN + 1U];
static char s_test_name[STATION_CATALOG_NAME_MAX_LEN + 1U];
static portMUX_TYPE s_test_lock = portMUX_INITIALIZER_UNLOCKED;

static bool player_adopt_internet_radio(audio_source_t active)
{
    if (active != AUDIO_SOURCE_NONE) return true;
    if (audio_source_manager_start(&s_manager, AUDIO_SOURCE_INTERNET_RADIO) !=
        AUDIO_SOURCE_OK) {
        ESP_LOGW(TAG, "internet radio source start failed");
        return false;
    }
    atomic_store_explicit(&s_active_source, AUDIO_SOURCE_INTERNET_RADIO,
                          memory_order_release);
    return true;
}

/* The picture a station carries, published through the same album_art the
 * covers of files and rotor tracks go through - so the panel's tile and the
 * page's cover draw it with no code of their own. The file is read here
 * because this task is the one that knows a station has just started, and the
 * decode costs tens of milliseconds, which belongs where a stream is being
 * opened rather than where a frame is being drawn.
 *
 * The upload cap in web_server.c is the same number: nothing larger can have
 * been stored, so anything larger on disk does not belong there. */
#define PLAYER_STATION_ICON_MAX_BYTES 32768U

static char s_icon_shown[STATION_CATALOG_ICON_MAX_LEN];
#define PLAYER_FM_ICON_POLL_MS 300U
/* How often a playing station's title is looked at for a new song while
 * covers are on: a song changes the title and nothing else, so no command
 * comes with it. */
#define PLAYER_COVER_POLL_MS 1000U

/* The song's cover in place of the station's picture (radio_cover.h), this
 * task's alone. s_cover_title is the line last asked about, and the
 * generation tells its answer from one for an earlier song. The cover on the
 * screen stays until the next answer, so a new song does not flash the
 * station's picture for the second the lookup takes. */
static char s_cover_title[INTERNET_RADIO_TITLE_MAX_LEN];
static uint32_t s_cover_generation;
static bool s_cover_shown;
static size_t s_cover_station = PLAYER_ITEM_NONE;
/* The song told by its sound (song_id.h), shown in place of the title until
 * the title or the station changes; "" for none. Written by this task, read
 * by every task that builds a snapshot, hence the lock. */
static char s_heard_line[RADIO_COVER_FETCH_HEARD_MAX];
static portMUX_TYPE s_heard_lock = portMUX_INITIALIZER_UNLOCKED;
/* The listening rounds (Ден's, 2026-12-26). A song heard is listened for
 * again when it ends - its length in Apple's catalogue less where in it the
 * sound was (radio_cover_fetch.c) - and the song and its cover come down
 * then. One whose end is not known, or is further off than this, is asked
 * about again this long after, its line left up: the same song answers with
 * a new place in it. Apple's length can be the album's 6:18 of a song the
 * station plays as a 3:30 radio edit (Gloria Gaynor, 2026-12-26), and
 * Hafanana ended a minute before Apple's 2:56. Half a minute is as late as
 * a cut song is noticed - Ден's, 2026-12-26 - at two questions a minute;
 * ten seconds would be six, too many for an unofficial service. */
#define PLAYER_LISTEN_AGAIN_MS 30000U
/* Nothing heard is tried again soon, on later sound: just after a song ends
 * is its intro, which Shazam did not know on 2026-12-26 while the app,
 * listening on, did. Every ten seconds for the first minute, then every
 * thirty - news and adverts are heard as nothing too, and every try is a
 * question to an unofficial service and a few seconds of a core. */
#define PLAYER_LISTEN_RETRY_MS 10000U
#define PLAYER_LISTEN_RETRY_SLOW_MS 30000U
#define PLAYER_LISTEN_FAST_TRIES 6U
// A round the remote started gives up after this many tries with nothing heard.
#define PLAYER_LISTEN_REMOTE_TRIES 4U
static unsigned s_listen_misses;
// When the round goes on; 0 for not at all.
static uint32_t s_listen_due_ms;
// The heard song ends at s_listen_due_ms: it and its cover come down then.
static bool s_listen_ends;
// The round is the remote's: it ends with the song, or after its tries.
static bool s_listen_remote;
// No answer yet since the remote was pressed: whatever it hears is the song asked about.
static atomic_bool s_listen_pressed = ATOMIC_VAR_INIT(false);
// A question that may listen is open: the round waits for its answer.
static bool s_listen_open;
// That question is the round's, its answer steering what comes next.
static bool s_listen_round;

static void player_publish_station_icon(const char *icon)
{
    char path[sizeof(STATION_ICON_DIR) + STATION_CATALOG_ICON_MAX_LEN + 1U];
    snprintf(path, sizeof(path), "%s/%s", STATION_ICON_DIR, icon);
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        ESP_LOGW(TAG, "station picture %s is missing", icon);
        album_art_clear();
        return;
    }
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    rewind(file);
    if (size <= 0 || size > (long)PLAYER_STATION_ICON_MAX_BYTES) {
        fclose(file);
        ESP_LOGW(TAG, "station picture %s is %ld bytes", icon, size);
        album_art_clear();
        return;
    }
    /* PSRAM first, like every other buffer this size: internal memory is what
     * TLS and the decoder are short of. */
    uint8_t *bytes = heap_caps_malloc((size_t)size, MALLOC_CAP_SPIRAM);
    if (bytes == NULL) bytes = heap_caps_malloc((size_t)size, MALLOC_CAP_INTERNAL);
    if (bytes == NULL) {
        fclose(file);
        album_art_clear();
        return;
    }
    const size_t read = fread(bytes, 1U, (size_t)size, file);
    fclose(file);
    if (read != (size_t)size || !album_art_set_image(bytes, read)) {
        ESP_LOGW(TAG, "station picture %s could not be decoded", icon);
        album_art_clear();
    }
    free(bytes);
}

// The station's own picture again, or none, where a cover was.
static void player_show_station_icon(void)
{
    if (s_icon_shown[0] == '\0') {
        album_art_clear();
    } else {
        player_publish_station_icon(s_icon_shown);
    }
}

static bool player_fm_heard_copy(char *text, size_t text_size)
{
    if ((audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire) !=
        AUDIO_SOURCE_FM) {
        return false;
    }
    taskENTER_CRITICAL(&s_heard_lock);
    const bool heard = s_heard_line[0] != '\0';
    if (heard) snprintf(text, text_size, "%s", s_heard_line);
    taskEXIT_CRITICAL(&s_heard_lock);
    return heard;
}

static void player_set_heard(const char *line)
{
    taskENTER_CRITICAL(&s_heard_lock);
    const bool changed = strcmp(s_heard_line, line) != 0;
    snprintf(s_heard_line, sizeof(s_heard_line), "%s", line);
    taskEXIT_CRITICAL(&s_heard_lock);
    if (changed && line[0] != '\0') ESP_LOGI(TAG, "heard: %s", line);
}

// Forgets the song: an answer still on its way is dropped when it comes.
static void player_cover_forget(void)
{
    s_cover_title[0] = '\0';
    ++s_cover_generation;
    if (s_listen_open) radio_cover_fetch_cancel();
    s_cover_shown = false;
    s_listen_due_ms = 0U;
    s_listen_open = false;
    s_listen_round = false;
    s_listen_ends = false;
    s_listen_remote = false;
    s_listen_misses = 0U;
    atomic_store_explicit(&s_listen_pressed, false, memory_order_release);
    player_set_heard("");
}

static bool player_line_names_a_song(const char *title)
{
    radio_cover_query_t query;
    return radio_cover_split(title, &query);
}

static void player_ask_cover(const char *title, const char *stream_url, radio_cover_ask_t how,
                             bool round)
{
    ++s_cover_generation;
    const bool asked = radio_cover_fetch_request(s_cover_generation, title, stream_url, how);
    s_listen_open = asked && how != RADIO_COVER_ASK_LOOK;
    s_listen_round = asked && round;
}

// The heard song is over: its line and its cover come down.
static void player_heard_ends(void)
{
    player_set_heard("");
    if (s_cover_shown) {
        player_show_station_icon();
        s_cover_shown = false;
    }
}

static void player_file_listen_now(void);

/* A press is answered within four tries of some fifteen seconds; one still
 * open after this - an answer lost to a question that superseded it - lets
 * the key and the screen go rather than hold them for ever. */
#define PLAYER_LISTEN_PRESS_MAX_MS 120000U
// How long a frequency is listened to before it is asked about.
#define PLAYER_FM_LISTEN_AFTER_MS 5000U
static uint32_t s_listen_pressed_ms;

/* The remote's "What's playing?": a round of the remote's, unless one runs
 * all the time. Asked whatever is on the screen already - Shazam has named
 * the wrong song before, and the key is how to have it heard again - but not
 * while the last press is still being answered (Ден, 2026-12-26). */
static void player_listen_now(void)
{
    const device_song_id_t mode = device_settings_published_song_id();
    if (mode == DEVICE_SONG_ID_OFF) {
        ESP_LOGI(TAG, "listen: song recognition is off in the settings");
        return;
    }
    if (audio_source_is_files(
            (audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire))) {
        player_file_listen_now();
        return;
    }
    if ((audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire) ==
            AUDIO_SOURCE_FM &&
        !board_fm_captured()) {
        ESP_LOGI(TAG, "listen: the tuner's sound does not pass through here");
        return;
    }
    if (atomic_load_explicit(&s_listen_pressed, memory_order_acquire)) {
        ESP_LOGI(TAG, "listen: the last press is still being answered");
        return;
    }
    atomic_store_explicit(&s_listen_pressed, true, memory_order_release);
    s_listen_pressed_ms = player_now_ms();
    s_listen_due_ms = 0U;
    s_listen_ends = false;
    s_listen_misses = 0U;
    if (mode == DEVICE_SONG_ID_REMOTE) s_listen_remote = true;
    // A round's listen already under way answers the press as well.
    if (s_listen_open && s_listen_round) return;
    player_ask_cover(s_cover_title, "", RADIO_COVER_ASK_LISTEN, true);
}

// What the round does after an answer: `heard` and when it ends, if known.
static void player_listen_next(const char *heard, uint32_t again_ms, uint32_t now)
{
    if (heard[0] != '\0') {
        s_listen_misses = 0U;
        const bool soon = again_ms != 0U && again_ms <= PLAYER_LISTEN_AGAIN_MS;
        s_listen_ends = soon;
        s_listen_due_ms = now + (soon ? again_ms : PLAYER_LISTEN_AGAIN_MS);
        return;
    }
    ++s_listen_misses;
    s_listen_ends = false;
    if (atomic_load_explicit(&s_listen_pressed, memory_order_acquire) &&
        s_listen_misses >= PLAYER_LISTEN_REMOTE_TRIES) {
        ESP_LOGI(TAG, "listen: nothing heard in %u tries", s_listen_misses);
        atomic_store_explicit(&s_listen_pressed, false, memory_order_release);
        if (s_listen_remote) {
            s_listen_remote = false;
            s_listen_due_ms = 0U;
            return;
        }
    }
    s_listen_due_ms = now + (s_listen_misses < PLAYER_LISTEN_FAST_TRIES ? PLAYER_LISTEN_RETRY_MS
                                                                        : PLAYER_LISTEN_RETRY_SLOW_MS);
}

/* What the round goes by, a station's or the tuner's: the title, the
 * stream's own cover address, and whether the sound is being heard. The
 * tuner's title is the song its radiotext last named (radio_cover_tuner_line):
 * each change of a title starts the round over and takes down what was
 * heard, and the radiotext changes far more often than the song. */
static char s_fm_line[RDS_RT_TEXT_MAX];
static uint32_t s_fm_line_khz;
static void player_cover_line(char *title, size_t title_size, char *url, size_t url_size,
                              bool *playing)
{
    title[0] = '\0';
    url[0] = '\0';
    if ((audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire) ==
        AUDIO_SOURCE_FM) {
        char text[RDS_RT_TEXT_MAX] = "";
        if (s_fm_lock != NULL) {
            xSemaphoreTake(s_fm_lock, portMAX_DELAY);
            snprintf(text, sizeof(text), "%s", s_fm_rds.rt_text);
            xSemaphoreGive(s_fm_lock);
        }
        // Another frequency's song is not this one's.
        const uint32_t khz = atomic_load_explicit(&s_fm_khz, memory_order_acquire);
        if (khz != s_fm_line_khz) {
            s_fm_line_khz = khz;
            s_fm_line[0] = '\0';
        }
        (void)radio_cover_tuner_line(s_fm_line, sizeof(s_fm_line), text);
        snprintf(title, title_size, "%s", s_fm_line);
        *playing = atomic_load_explicit(&s_fm_pipe_playing, memory_order_acquire);
        return;
    }
    internet_radio_status_t status;
    internet_radio_get_status(&status);
    snprintf(title, title_size, "%s", status.title);
    if (title[0] != '\0') internet_radio_get_cover_url(url, url_size);
    *playing = status.state == INTERNET_RADIO_STATE_PLAYING;
}

static void player_sync_radio_cover(void)
{
    const bool covers = device_settings_published_radio_covers();
    device_song_id_t mode = device_settings_published_song_id();
    /* A tuner wired to the DAC on its own sends this side nothing to listen
     * to; its radiotext can still find a cover. */
    if ((audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire) ==
            AUDIO_SOURCE_FM &&
        !board_fm_captured()) {
        mode = DEVICE_SONG_ID_OFF;
    }
    const bool always = mode == DEVICE_SONG_ID_ALWAYS;
    if (!covers && s_cover_shown) {
        player_show_station_icon();
        s_cover_shown = false;
    }
    if (!covers && mode == DEVICE_SONG_ID_OFF) {
        if (s_cover_title[0] != '\0' || s_heard_line[0] != '\0' || s_listen_due_ms != 0U) {
            player_cover_forget();
        }
        return;
    }
    if (mode == DEVICE_SONG_ID_OFF && (s_listen_due_ms != 0U || s_heard_line[0] != '\0')) {
        s_listen_due_ms = 0U;
        s_listen_remote = false;
        player_heard_ends();
    }
    char title[sizeof(s_cover_title)];
    char stream_url[ICY_METADATA_URL_MAX_LEN];
    bool playing = false;
    player_cover_line(title, sizeof(title), stream_url, sizeof(stream_url), &playing);
    const uint32_t now = player_now_ms();
    const bool named = player_line_names_a_song(title);
    if (strcmp(title, s_cover_title) != 0) {
        // A new title: whatever was heard was the last one's.
        snprintf(s_cover_title, sizeof(s_cover_title), "%s", title);
        player_set_heard("");
        s_listen_due_ms = 0U;
        s_listen_ends = false;
        s_listen_remote = false;
        s_listen_misses = 0U;
        if (title[0] == '\0' && s_cover_shown) {
            player_show_station_icon();
            s_cover_shown = false;
        }
        const radio_cover_ask_t how = always ? RADIO_COVER_ASK_LOOK_LISTEN : RADIO_COVER_ASK_LOOK;
        if ((covers && title[0] != '\0') || (always && !named)) {
            player_ask_cover(title, stream_url, how, always && !named);
        } else {
            ++s_cover_generation;
        }
    } else if (s_listen_due_ms != 0U && !s_listen_open && (int32_t)(now - s_listen_due_ms) >= 0) {
        /* The remote's round ends with the song it was asked about. One
         * that goes on keeps the song up until the next is heard - a length
         * can be another version's, and taking the song down first made the
         * cover blink while it played on. */
        if (s_listen_ends && s_listen_remote) {
            player_heard_ends();
            s_listen_remote = false;
            s_listen_due_ms = 0U;
        }
        s_listen_ends = false;
        const bool goes_on = s_listen_remote || (always && !named) ||
                             atomic_load_explicit(&s_listen_pressed, memory_order_acquire);
        if (!goes_on) {
            s_listen_due_ms = 0U;
        } else if (playing) {
            s_listen_due_ms = 0U;
            player_ask_cover(title, "", RADIO_COVER_ASK_LISTEN, true);
        }
    }
    uint32_t generation = 0U;
    uint8_t *bytes = NULL;
    size_t length = 0U;
    char heard[RADIO_COVER_FETCH_HEARD_MAX];
    uint32_t again_ms = 0U;
    if (!radio_cover_fetch_take(&generation, &bytes, &length, heard, sizeof(heard), &again_ms)) {
        return;
    }
    if (generation == s_cover_generation) {
        s_listen_open = false;
        const bool round = s_listen_round;
        s_listen_round = false;
        /* The song already up, heard again without its picture - Shazam's
         * second answer for Никольский had none, 2026-12-26 - keeps the
         * one it has; so does a title heard as nothing. */
        taskENTER_CRITICAL(&s_heard_lock);
        const bool same = heard[0] != '\0' && strcmp(heard, s_heard_line) == 0;
        taskEXIT_CRITICAL(&s_heard_lock);
        if (!covers) {
            // Recognition alone: the title is wanted, not the picture.
        } else if (bytes != NULL && album_art_set_image(bytes, length)) {
            s_cover_shown = true;
        } else if (s_cover_shown && !(round && (same || (heard[0] == '\0' && named)))) {
            player_show_station_icon();
            s_cover_shown = false;
        }
        taskENTER_CRITICAL(&s_heard_lock);
        const bool was_heard = s_heard_line[0] != '\0';
        taskEXIT_CRITICAL(&s_heard_lock);
        const bool pressed = atomic_load_explicit(&s_listen_pressed, memory_order_acquire);
        if (round && heard[0] != '\0') {
            atomic_store_explicit(&s_listen_pressed, false, memory_order_release);
        }
        if (round && s_listen_remote && !pressed && was_heard && !same) {
            /* The remote asked about one song, and another plays: that one is
             * over, and so is the round - the next is the remote's to ask. */
            player_heard_ends();
            s_listen_remote = false;
            s_listen_ends = false;
            s_listen_due_ms = 0U;
        } else if (round) {
            // Nothing heard over a title that names a song leaves the title as it is.
            if (heard[0] != '\0' || !named) player_set_heard(heard);
            player_listen_next(heard, again_ms, now);
        }
    }
    free(bytes);
}

/* A file with no tags, or with no cover in it or beside it, is listened to
 * once it plays (Ден, 2026-12-26): its song named in place of the file name,
 * its cover put up in place of none. The track's end is known, so there is
 * no round to keep - a few tries at the start, and the answer stands until
 * the track does. Nothing is kept past the track. The remote's key asks
 * about any track, and what it hears stands in for the tags too. */
#define PLAYER_FILE_LISTEN_AFTER_MS 3000U
#define PLAYER_FILE_LISTEN_TRIES 4U
static uint32_t s_file_listen_serial;
static uint32_t s_file_listen_due_ms;
static unsigned s_file_listen_tries;
static bool s_file_listen_open;
// The next question listens outright, as the key's does, rather than looking up the tags first.
static bool s_file_listen_outright;
static atomic_bool s_file_listen_pressed = ATOMIC_VAR_INIT(false);
// What was heard, read by every task that builds the track's tags.
static char s_file_heard_artist[AUDIO_TAGS_TEXT_MAX_LEN];
static char s_file_heard_title[AUDIO_TAGS_TEXT_MAX_LEN];
// Heard for the key: in place of the file's own tags, not only of none.
static bool s_file_heard_override;
static atomic_uint s_file_heard_revision = ATOMIC_VAR_INIT(0);

static void player_file_set_heard(const char *line, bool override)
{
    const char *dash = strstr(line, " - ");
    taskENTER_CRITICAL(&s_heard_lock);
    if (dash == NULL) {
        s_file_heard_artist[0] = '\0';
        snprintf(s_file_heard_title, sizeof(s_file_heard_title), "%s", line);
    } else {
        snprintf(s_file_heard_artist, sizeof(s_file_heard_artist), "%.*s", (int)(dash - line),
                 line);
        snprintf(s_file_heard_title, sizeof(s_file_heard_title), "%s", dash + 3);
    }
    s_file_heard_override = override && line[0] != '\0';
    taskEXIT_CRITICAL(&s_heard_lock);
    atomic_fetch_add_explicit(&s_file_heard_revision, 1U, memory_order_release);
    if (line[0] != '\0') ESP_LOGI(TAG, "file heard: %s", line);
}

static void player_file_listen_forget(void)
{
    if (s_file_listen_open) radio_cover_fetch_cancel();
    s_file_listen_open = false;
    s_file_listen_due_ms = 0U;
    s_file_listen_tries = 0U;
    s_file_listen_outright = false;
    atomic_store_explicit(&s_file_listen_pressed, false, memory_order_release);
    if (s_file_heard_title[0] != '\0') player_file_set_heard("", false);
}

// The remote's key on a file: heard now, whatever its tags and cover.
static void player_file_listen_now(void)
{
    if (atomic_load_explicit(&s_file_listen_pressed, memory_order_acquire)) {
        ESP_LOGI(TAG, "listen: the last press is still being answered");
        return;
    }
    atomic_store_explicit(&s_file_listen_pressed, true, memory_order_release);
    s_listen_pressed_ms = player_now_ms();
    s_file_listen_tries = 0U;
    s_file_listen_outright = true;
    // One already under way answers the press as well; otherwise at once.
    if (!s_file_listen_open) s_file_listen_due_ms = player_now_ms();
}

static void player_sync_file_listen(bool files)
{
    if ((atomic_load_explicit(&s_listen_pressed, memory_order_acquire) ||
         atomic_load_explicit(&s_file_listen_pressed, memory_order_acquire)) &&
        player_now_ms() - s_listen_pressed_ms > PLAYER_LISTEN_PRESS_MAX_MS) {
        ESP_LOGW(TAG, "listen: the press went unanswered; letting it go");
        atomic_store_explicit(&s_listen_pressed, false, memory_order_release);
        atomic_store_explicit(&s_file_listen_pressed, false, memory_order_release);
    }
    const device_song_id_t mode = device_settings_published_song_id();
    if (!files || mode == DEVICE_SONG_ID_OFF) {
        if (s_file_listen_open || s_file_listen_due_ms != 0U || s_file_heard_title[0] != '\0' ||
            atomic_load_explicit(&s_file_listen_pressed, memory_order_acquire)) {
            player_file_listen_forget();
        }
        s_file_listen_serial = files ? file_player_track_serial() : 0U;
        return;
    }
    const uint32_t now = player_now_ms();
    audio_tags_t tags;
    const uint32_t serial = file_player_track_serial();
    if (serial != s_file_listen_serial) {
        s_file_listen_serial = serial;
        player_file_listen_forget();
        file_player_get_tags(&tags);
        if (mode == DEVICE_SONG_ID_ALWAYS &&
            (!audio_tags_have_text(&tags) || !file_player_track_has_cover())) {
            s_file_listen_due_ms = now + PLAYER_FILE_LISTEN_AFTER_MS;
        }
    }
    file_player_status_t status;
    file_player_get_status(&status);
    if (s_file_listen_due_ms != 0U && !s_file_listen_open &&
        (int32_t)(now - s_file_listen_due_ms) >= 0 &&
        status.state == FILE_PLAYER_STATE_PLAYING) {
        s_file_listen_due_ms = 0U;
        ++s_file_listen_tries;
        file_player_get_tags(&tags);
        ++s_cover_generation;
        /* A tagged file with no cover is looked up by its tags first, like a
         * station's title, and listened to only when no catalogue has it. */
        char line[AUDIO_TAGS_TEXT_MAX_LEN * 2U + 4U] = "";
        const bool tagged =
            !s_file_listen_outright && tags.artist[0] != '\0' && tags.title[0] != '\0';
        if (tagged) snprintf(line, sizeof(line), "%s - %s", tags.artist, tags.title);
        s_file_listen_open = radio_cover_fetch_request(
            s_cover_generation, line, "", tagged ? RADIO_COVER_ASK_LOOK_LISTEN : RADIO_COVER_ASK_LISTEN);
        if (!s_file_listen_open) atomic_store_explicit(&s_file_listen_pressed, false, memory_order_release);
    }
    uint32_t generation = 0U;
    uint8_t *bytes = NULL;
    size_t length = 0U;
    char heard[RADIO_COVER_FETCH_HEARD_MAX];
    uint32_t again_ms = 0U;
    if (!s_file_listen_open ||
        !radio_cover_fetch_take(&generation, &bytes, &length, heard, sizeof(heard), &again_ms)) {
        return;
    }
    if (generation == s_cover_generation) {
        s_file_listen_open = false;
        const bool pressed = atomic_load_explicit(&s_file_listen_pressed, memory_order_acquire);
        // The file's own picture stays; one a recognition put up gives way to the next.
        bool shown = false;
        if (bytes != NULL && !file_player_track_has_cover()) shown = album_art_set_image(bytes, length);
        if (heard[0] != '\0') player_file_set_heard(heard, pressed);
        const bool named = heard[0] != '\0' || shown;
        if (named) {
            atomic_store_explicit(&s_file_listen_pressed, false, memory_order_release);
        } else if (s_file_listen_tries < PLAYER_FILE_LISTEN_TRIES) {
            s_file_listen_due_ms = now + PLAYER_LISTEN_RETRY_MS;
        } else {
            ESP_LOGI(TAG, "listen: nothing heard in %u tries", s_file_listen_tries);
            atomic_store_explicit(&s_file_listen_pressed, false, memory_order_release);
        }
    }
    free(bytes);
}

/* Keyed on the file name rather than on the station index: saving a new
 * picture for the station that is playing changes the name and nothing else,
 * and that has to reach the screen too. */
static void player_sync_station_icon(void)
{
    const audio_source_t source =
        atomic_load_explicit(&s_active_source, memory_order_acquire);
    /* The tuner has its pictures too, hung off the preset it stands on - a
     * frequency between presets has none, and the tile shows its placeholder. */
    char fm_icon[STATION_CATALOG_ICON_MAX_LEN] = "";
    if (source == AUDIO_SOURCE_FM) {
        fm_preset_t preset;
        const size_t index =
            player_fm_preset_index(atomic_load_explicit(&s_fm_khz, memory_order_acquire));
        if (index != PLAYER_ITEM_NONE && player_control_fm_preset_at(index, &preset)) {
            snprintf(fm_icon, sizeof(fm_icon), "%s", preset.icon);
        }
    }
    // The tuner's songs are listened for as a station's are (Ден, 2026-12-26).
    const bool station_like = source == AUDIO_SOURCE_INTERNET_RADIO || source == AUDIO_SOURCE_FM;
    if (!station_like && s_cover_shown) {
        // A song's cover outlives its station no more than the picture does.
        album_art_clear();
        s_icon_shown[0] = '\0';
    }
    if (!station_like &&
        (s_cover_shown || s_cover_title[0] != '\0' || s_listen_due_ms != 0U ||
         s_heard_line[0] != '\0')) {
        player_cover_forget();
        s_cover_station = PLAYER_ITEM_NONE;
    }
    player_sync_file_listen(audio_source_is_files(source));
    if (source != AUDIO_SOURCE_INTERNET_RADIO && source != AUDIO_SOURCE_FM) {
        /* The station's picture must not outlive the station. Clearing only
         * what this function put up leaves the covers that files and the
         * rotor publish for themselves alone: s_icon_shown is empty unless a
         * station icon is on the screen right now. */
        if (s_icon_shown[0] != '\0') {
            album_art_clear();
            s_icon_shown[0] = '\0';
        }
        return;
    }
    const station_catalog_entry_t *entry =
        source == AUDIO_SOURCE_FM ? NULL
                                  : player_control_station_at(internet_radio_current_station_index());
    const char *icon = source == AUDIO_SOURCE_FM ? fm_icon : entry == NULL ? "" : entry->icon;
    /* Another station: the last one's song is not this one's. The tuner's
     * is its frequency, which no station index comes near. */
    const size_t station =
        source == AUDIO_SOURCE_INTERNET_RADIO ? internet_radio_current_station_index()
        : source == AUDIO_SOURCE_FM ? (size_t)atomic_load_explicit(&s_fm_khz, memory_order_acquire)
                                    : PLAYER_ITEM_NONE;
    const bool new_station = station != s_cover_station;
    if (new_station) {
        s_cover_station = station;
        player_cover_forget();
        /* A station that never sends a title has no title change to start
         * from: listened to as soon as it plays. The tuner waits a few
         * seconds - a knob turned through the band stops on each frequency
         * for a moment, and each would have been a question. */
        if (device_settings_published_song_id() == DEVICE_SONG_ID_ALWAYS) {
            if (source == AUDIO_SOURCE_INTERNET_RADIO) s_listen_due_ms = player_now_ms();
            if (source == AUDIO_SOURCE_FM) s_listen_due_ms = player_now_ms() + PLAYER_FM_LISTEN_AFTER_MS;
        }
    }
    if (strncmp(icon, s_icon_shown, sizeof(s_icon_shown)) != 0 || new_station) {
        snprintf(s_icon_shown, sizeof(s_icon_shown), "%s", icon);
        /* A new picture saved for the station while a cover is up waits for
         * the cover to go; a new station's goes up at once. */
        if (!s_cover_shown) player_show_station_icon();
    }
    if (station_like) player_sync_radio_cover();
}

/* A preset with no name takes the one its station sends over RDS while it is
 * listened to - see player_fm_name_watch_step(). Run from this task and not
 * the tuner's own, because it writes a file, and a task whose stack is in
 * PSRAM must never be the one the flash is written under. */
static void player_fm_learn_name(void)
{
    static player_fm_name_watch_t watch;
    char name[PLAYER_FM_NAME_WATCH_MAX] = "";
    bool eligible = false;
    uint32_t khz = 0U;
    size_t index = PLAYER_ITEM_NONE;
    if (atomic_load_explicit(&s_active_source, memory_order_acquire) == AUDIO_SOURCE_FM &&
        atomic_load_explicit(&s_fm_on, memory_order_acquire) && s_fm_presets != NULL &&
        !player_fm_scanning() && !atomic_load_explicit(&s_fm_seeking, memory_order_acquire)) {
        khz = atomic_load_explicit(&s_fm_khz, memory_order_acquire);
        index = player_fm_preset_index(khz);
    }
    char heard[RDS_PS_TEXT_MAX] = "";
    if (index != PLAYER_ITEM_NONE) {
        xSemaphoreTake(s_fm_lock, portMAX_DELAY);
        eligible = s_fm_presets->presets[index].name[0] == '\0' && rds_decoder_heard(&s_fm_rds);
        snprintf(heard, sizeof(heard), "%s", s_fm_rds.ps_text);
        xSemaphoreGive(s_fm_lock);
    }
    if (!player_fm_name_watch_step(&watch, heard, khz, eligible, player_now_ms(), name,
                                   sizeof(name))) {
        return;
    }
    // Looked at again under the lock: the list may have been replaced meanwhile.
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const bool still = index < s_fm_presets->count && s_fm_presets->presets[index].khz == khz &&
                       s_fm_presets->presets[index].name[0] == '\0';
    if (still) {
        snprintf(s_fm_presets->presets[index].name, sizeof(s_fm_presets->presets[index].name),
                 "%s", name);
    }
    xSemaphoreGive(s_fm_lock);
    if (!still) return;
    if (player_fm_presets_save()) {
        ESP_LOGI(TAG, "fm: %u kHz is called \"%s\"", (unsigned)khz, name);
        // The lists, on the panel and in the browser, read the names afresh.
        atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
    } else {
        ESP_LOGW(TAG, "fm: could not save the name \"%s\" for %u kHz", name, (unsigned)khz);
    }
}

/* A frequency the listener tuned to and kept. Saved at once, as the web page
 * saves its list; a file that will not take it puts the list back as it was
 * on disk, so the panel never shows a preset that the next boot would lose. */
static void player_fm_preset_add(uint32_t khz)
{
    if (s_fm_presets == NULL) return;
    xSemaphoreTake(s_fm_lock, portMAX_DELAY);
    const fm_presets_add_result_t result = fm_presets_add(s_fm_presets, khz, NULL);
    xSemaphoreGive(s_fm_lock);
    if (result != FM_PRESETS_ADDED) {
        ESP_LOGI(TAG, "fm: %u kHz not added (%d)", (unsigned)khz, (int)result);
        return;
    }
    if (player_fm_presets_save()) {
        ESP_LOGI(TAG, "fm: %u kHz added as a preset", (unsigned)khz);
        atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
    } else {
        ESP_LOGW(TAG, "fm: could not save %u kHz as a preset", (unsigned)khz);
        player_control_fm_presets_reload();
    }
}

static void player_control_task(void *arg)
{
    (void)arg;
    audio_source_manager_init(&s_manager);

    player_command_t command;
    for (;;) {
        /* The tuner's preset changes without a command - a seek ends on one
         * - so on FM the wait has an end, to look at the picture again. */
        const audio_source_t waiting =
            atomic_load_explicit(&s_active_source, memory_order_acquire);
        TickType_t wait = portMAX_DELAY;
        if (waiting == AUDIO_SOURCE_FM) {
            wait = pdMS_TO_TICKS(PLAYER_FM_ICON_POLL_MS);
        } else if (waiting == AUDIO_SOURCE_INTERNET_RADIO &&
                   (device_settings_published_radio_covers() ||
                    device_settings_published_song_id() != DEVICE_SONG_ID_OFF ||
                    s_cover_shown || s_listen_open)) {
            /* A song changes nothing but the title, and switching covers off
             * on the page sends no command either. */
            wait = pdMS_TO_TICKS(PLAYER_COVER_POLL_MS);
        } else if (audio_source_is_files(waiting) &&
                   (device_settings_published_song_id() != DEVICE_SONG_ID_OFF ||
                    s_file_listen_open || s_file_heard_title[0] != '\0')) {
            // A new track sends no command, and neither does an answer.
            wait = pdMS_TO_TICKS(PLAYER_COVER_POLL_MS);
        }
        if (xQueueReceive(s_command_queue, &command, wait) != pdTRUE) {
            player_sync_station_icon();
            player_fm_learn_name();
            continue;
        }

        if (s_stop_unfinished) {
            /* By now the decoder has normally ended, and the stop returns at
             * once; if it is still going, this waits for it as a stop does. */
            const audio_source_t active =
                atomic_load_explicit(&s_active_source, memory_order_acquire);
            if (!audio_source_is_stations(active) && active != AUDIO_SOURCE_DLNA) {
                s_stop_unfinished = false;
            } else if (player_stop_active_source(active)) {
                ESP_LOGI(TAG, "the stop that timed out is finished");
            }
        }

        player_snapshot_t snapshot;
        player_control_get_snapshot(&snapshot);
        // Named rather than switched on directly: the two track keys share one
        // branch and have to ask which of them they are.
        const player_operation_t operation = player_control_decide(&snapshot, &command);
        if (operation == PLAYER_OPERATION_SELECT_SOURCE) {
            atomic_store_explicit(&s_selecting, true, memory_order_release);
        }
        // Before the operation: its stream may start before it returns.
        if (player_operation_swells(operation, snapshot.active_source)) {
            board_audio_swell_arm();
        }
        switch (operation) {
        case PLAYER_OPERATION_SELECT_SOURCE: {
            /* The card is tried before what plays is stopped, the way the
             * drive is judged before it is chosen: the drive's presence is
             * known all along, the card's only from a mount, and choosing an
             * empty slot used to silence the radio under "insert a card"
             * (Ден, 2026-11-22). Out of memory is not an answer about the
             * slot - the mount is tried again once the source is stopped.
             * With nothing playing there is nothing to keep, and the card
             * stays the source, as before. */
            bool sd_mounted_early = false;
            if (command.source == AUDIO_SOURCE_SD &&
                snapshot.active_source != AUDIO_SOURCE_NONE &&
                snapshot.active_source != AUDIO_SOURCE_SD) {
                const esp_err_t mounted = sd_storage_mount();
                if (mounted != ESP_OK && mounted != ESP_ERR_NO_MEM) {
                    ESP_LOGW(TAG, "sd card not available, source %d plays on: %s",
                             (int)snapshot.active_source, esp_err_to_name(mounted));
                    atomic_fetch_add_explicit(&s_sd_refusals, 1U, memory_order_release);
                    break;
                }
                sd_mounted_early = mounted == ESP_OK;
            }
            // Re-selecting the same source (retry after an error) also lands
            // here, so the previous source must actually be stopped before
            // the manager is told a new one is starting; otherwise the
            // manager and s_active_source would disagree about what is
            // active, wedging future start attempts.
            bool ready_to_start = snapshot.active_source == AUDIO_SOURCE_NONE;
            if (!ready_to_start) {
                ready_to_start = player_stop_active_source(snapshot.active_source);
            }
            if (!ready_to_start) {
                ESP_LOGW(TAG, "select source deferred: previous source did not stop");
                if (sd_mounted_early) (void)sd_storage_unmount();
                break;
            }
            if (audio_source_manager_start(&s_manager, command.source) != AUDIO_SOURCE_OK) {
                ESP_LOGW(TAG, "audio source start failed: source=%d", (int)command.source);
                break;
            }
            atomic_store_explicit(&s_active_source, command.source, memory_order_release);
            /* A new source is a stranger to the levelling: the files are not
             * the station that was on. A station of the radio's, or a chain,
             * says where it starts again as it opens. */
            board_audio_level_begin(0.0f, false, false);
            /* The listing changed with the source, and the revision is the
             * only way to say so: the radio and the rotor share one list kind
             * ("stations") and can happen to have the same number of rows.
             * Without this the browser kept the previous source's stations on
             * screen, and a click on a row selected that index in the new
             * catalogue instead. */
            atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
            /* The rotor's station list is not stored anywhere: it lives in
             * memory and is fetched by whoever is about to show it. On the
             * device the screen does that as it opens; the web page only draws
             * what is there, so after a reboot it saw an empty list until
             * someone pressed "Обновить станции" in the settings. Selecting the
             * source is the same gesture as opening the screen, so the request
             * goes out here: it costs one call to the API and disturbs nothing
             * when the list has not changed. */
            if (command.source == AUDIO_SOURCE_YANDEX) {
                (void)yandex_catalog_request_refresh();
            }
            /* The one source that plays on being chosen: there is nothing to
             * pick after it - no list, no phone - so choosing FM is choosing
             * to hear it. A tuner that does not answer stays the source, in
             * ERROR, so the screen says why and a second choice retries. */
            if (command.source == AUDIO_SOURCE_FM) (void)player_fm_open();
            if (command.source == AUDIO_SOURCE_BLUETOOTH && !player_bt_open()) {
                /* The module refused or went quiet: the source is not open,
                 * and saying so here is what keeps the manager and the bus in
                 * agreement. */
                (void)audio_source_manager_stop(&s_manager, command.source);
                atomic_store_explicit(&s_active_source, AUDIO_SOURCE_NONE, memory_order_release);
                break;
            }
            /* Selecting a source never starts anything, the radio included.
             * It used to resume the last station here, which made every
             * arrival at the station list start playing whatever was on last -
             * the user was picking a station and the box had already chosen
             * one. Autoplay wants that resume, and asks for it by posting
             * PLAY after this; nothing else does. */
            if (command.source == AUDIO_SOURCE_DLNA) {
                /* The search happens here and nowhere else, for the reason the
                 * card is mounted here: nothing tells the device a server has
                 * appeared, so the user asking for the source *is* the
                 * detection. It blocks for the couple of seconds a search
                 * listens - on this task, which is the one that already blocks
                 * to open a station.
                 *
                 * A search that finds nothing is not an error to recover from:
                 * the listing is empty, and the browser screen turns that into
                 * a line the user can act on. */
                const esp_err_t opened = dlna_source_open();
                if (opened != ESP_OK) {
                    ESP_LOGW(TAG, "no media server to browse: %s", esp_err_to_name(opened));
                }
                atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
            }
            if (audio_source_is_files(command.source)) {
                /* The card is mounted here and nowhere else. It is the only
                 * moment that can: nothing detects it being inserted, so the
                 * user asking for it *is* the detection - and mounting costs
                 * internal SRAM that the radio wants back the moment this
                 * source is left again. */
                if (command.source == AUDIO_SOURCE_SD) {
                    const esp_err_t mounted = sd_storage_mount();
                    if (mounted != ESP_OK) {
                        // Not an error to recover from here: the snapshot now
                        // reports what the slot holds, and the browser screen
                        // turns that into a line the user can act on.
                        ESP_LOGW(TAG, "sd card not available: %s", esp_err_to_name(mounted));
                    }
                }
                /* Selecting the source only opens the volume's root; nothing
                 * plays until an entry is chosen, because there is no
                 * equivalent of the radio's "last station".
                 *
                 * A root that will not open leaves the listing pointing at it
                 * and empty, rather than at whatever was browsed last: the
                 * browser screen would otherwise show the drive's files under
                 * the card's name. */
                const char *root = command.source == AUDIO_SOURCE_SD
                                       ? SD_STORAGE_ROOT_PATH
                                       : USB_STORAGE_ROOT_PATH;
                if (file_storage_read_directory(root) != ESP_OK) {
                    file_storage_open_empty(root);
                }
                atomic_store_explicit(&s_files_item_index, PLAYER_ITEM_NONE,
                                      memory_order_release);
                atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
            }
            break;
        }
        case PLAYER_OPERATION_START_ITEM:
            if (audio_source_is_files(snapshot.active_source)) {
                player_file_select_item(command.item_index, snapshot.playback_state);
            } else if (snapshot.active_source == AUDIO_SOURCE_DLNA) {
                /* One row, two meanings, and the row decides - a container is
                 * opened, a track is played. Both replace what the browser is
                 * looking at, so both move the revision. */
                const dlna_activate_t activated = dlna_source_activate(command.item_index);
                if (activated == DLNA_ACTIVATE_BROWSE_FAILED) {
                    /* The revision moves anyway. Nothing about the listing has
                     * changed - which is the problem: both faces are waiting
                     * for it to move before they take their "opening…" down,
                     * and without this they wait out the full twenty seconds
                     * over rows that are already correct. */
                    atomic_store_explicit(&s_browse_failed_at_ms,
                                          (uint32_t)(esp_timer_get_time() / 1000),
                                          memory_order_release);
                }
                // Anything else answers the last failure: it is no longer the news.
                if (activated != DLNA_ACTIVATE_BROWSE_FAILED) {
                    atomic_store_explicit(&s_browse_failed_at_ms, 0U, memory_order_release);
                }
                if (activated == DLNA_ACTIVATE_BROWSED ||
                    activated == DLNA_ACTIVATE_BROWSE_FAILED) {
                    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
                }
            } else if (snapshot.active_source == AUDIO_SOURCE_YANDEX) {
                (void)player_yandex_start(command.item_index);
            } else if (snapshot.active_source == AUDIO_SOURCE_FM) {
                fm_preset_t preset;
                if (player_control_fm_preset_at(command.item_index, &preset)) {
                    /* Said here and not in the tune itself, which the
                     * encoder's every step goes through: a preset picked is
                     * one line, and without it a log shows the tuner coming
                     * on at the last frequency and nothing after. */
                    ESP_LOGI(TAG, "fm: preset %u, %u kHz", (unsigned)command.item_index + 1U,
                             (unsigned)preset.khz);
                    player_fm_tune(preset.khz);
                }
            } else if (player_adopt_internet_radio(snapshot.active_source)) {
                (void)internet_radio_start_station_index(command.item_index);
            }
            break;
        case PLAYER_OPERATION_START_SAVED: {
            /* "Play" on a stopped source means: start what this source would
             * come back to, and where there is no such point, start the
             * beginning of what it is showing.
             *
             * The second half is written here once, for every source, because
             * leaving it to each of them was the same bug three times. Each
             * resume returned false to a caller that discarded it, so the
             * press was accepted at the top, decided into this operation, and
             * died in silence - the screen went on saying "stopped" with every
             * control dead. It happened on the radio with no saved station
             * (a data flash rewrites settings.csv), on a media server that had
             * browsed but not played, and on the rotor with no remembered
             * station. Three sources, one rule, and now one place to change
             * it.
             *
             * Whether anything started is kept and answered for below: this is
             * the one operation that can be entirely valid and still start
             * nothing, and it has to say so rather than leave a dead panel. */
            /* A switch over every source with no default, so that the next
             * source added to audio_source_t cannot quietly inherit somebody
             * else's answer: -Wswitch, which this build treats as an error,
             * refuses to compile until it is named here.
             *
             * That is not hypothetical tidiness. The chain of ifs this
             * replaces ended in player_adopt_internet_radio(), which returns
             * true for *any* source already active - so a press on a stopped
             * media server started a radio station under the server's own
             * heading, and nobody had written a line of code intending it. */
            bool started = false;
            switch (snapshot.active_source) {
            case AUDIO_SOURCE_YANDEX:
                /* The radio's saved station belongs to a different source, so
                 * play again means the station last chosen here - by identity,
                 * because the row it sat on outlives neither a reordered
                 * dashboard nor a reboot. At boot the identity is the resume
                 * point, put here by autoplay before it asked for this; with
                 * none, the top of the account's own list. */
                started = player_yandex_start_remembered() || player_yandex_start(0U);
                break;
            case AUDIO_SOURCE_USB:
            case AUDIO_SOURCE_SD:
                started = player_file_start_saved() || player_file_start_first();
                break;
            case AUDIO_SOURCE_DLNA:
                started = dlna_source_start_saved();
                break;
            case AUDIO_SOURCE_NONE:
            case AUDIO_SOURCE_INTERNET_RADIO:
                /* No source chosen yet counts as the radio: the snapshot
                 * already describes its catalogue, and the executor adopts it
                 * here - which is what makes the very first press after a boot
                 * play something. */
                started = player_adopt_internet_radio(snapshot.active_source) &&
                          internet_radio_start_saved_station();
                break;
            case AUDIO_SOURCE_BLUETOOTH: {
                /* Play on the phone if one is here; otherwise open the door
                 * again, which is what a speaker's play button does with no
                 * phone around. */
                bt_link_brief_t brief;
                bt_link_brief(&brief);
                if (brief.status.connection == JBT_CONN_CONNECTED) {
                    started = bt_link_passthrough(JBT_KEY_PLAY) == ESP_OK;
                } else {
                    (void)bt_link_pairing(true);
                    started = true;
                }
                break;
            }
            case AUDIO_SOURCE_FM:
                started = player_fm_open();
                break;
            }
            atomic_store_explicit(&s_no_resume_at_ms,
                                  started ? 0U : (uint32_t)(esp_timer_get_time() / 1000),
                                  memory_order_release);
            if (!started) {
                atomic_fetch_add_explicit(&s_start_failures, 1U, memory_order_release);
                ESP_LOGW(TAG, "start saved: nothing to start on source %d",
                         (int)snapshot.active_source);
            }
            break;
        }
        case PLAYER_OPERATION_PAUSE:
            if (snapshot.active_source == AUDIO_SOURCE_BLUETOOTH) {
                (void)bt_link_passthrough(JBT_KEY_PAUSE);
            } else if (snapshot.active_source == AUDIO_SOURCE_FM) {
                player_fm_mute(true);
            } else if (audio_source_is_files(snapshot.active_source)) {
                (void)file_player_pause();
            } else {
                (void)internet_radio_pause();
            }
            break;
        case PLAYER_OPERATION_RESUME:
            if (snapshot.active_source == AUDIO_SOURCE_BLUETOOTH) {
                (void)bt_link_passthrough(JBT_KEY_PLAY);
            } else if (snapshot.active_source == AUDIO_SOURCE_FM) {
                player_fm_mute(false);
            } else if (audio_source_is_files(snapshot.active_source)) {
                (void)file_player_resume();
            } else {
                (void)internet_radio_resume();
            }
            break;
        case PLAYER_OPERATION_TEST_STREAM: {
            char url[STATION_CATALOG_URL_MAX_LEN + 1U];
            char name[STATION_CATALOG_NAME_MAX_LEN + 1U];
            taskENTER_CRITICAL(&s_test_lock);
            snprintf(url, sizeof(url), "%s", s_test_url);
            snprintf(name, sizeof(name), "%s", s_test_name);
            taskEXIT_CRITICAL(&s_test_lock);
            /* An empty address is the stop: the same button sends it, and a
             * test that cannot be stopped from where it started is a trap. */
            if (url[0] == '\0') {
                (void)internet_radio_stop();
                break;
            }
            /* A drive or the rotor has to let go of the output first; the
             * radio is already where the test wants to play. */
            audio_source_t active = snapshot.active_source;
            if (active != AUDIO_SOURCE_NONE && active != AUDIO_SOURCE_INTERNET_RADIO) {
                if (!player_stop_active_source(active)) break;
                active = AUDIO_SOURCE_NONE;
            }
            if (!player_adopt_internet_radio(active)) break;
            (void)internet_radio_test_stream(url, name);
            break;
        }
        case PLAYER_OPERATION_SEEK:
            // Nothing is resumed here: the file plays throughout scrubbing, so
            // a jump is only a jump. Asked for on a paused file - which only
            // the web UI can arrange - the request waits and lands on the pass
            // that resumes it.
            if (snapshot.active_source == AUDIO_SOURCE_DLNA) {
                if (!dlna_source_playing_byte_seek() ||
                    !internet_radio_seek_track(command.position_seconds,
                                               dlna_source_playing_seconds())) {
                    ESP_LOGW(TAG, "this track cannot be jumped in");
                }
                break;
            }
            (void)file_player_seek(command.position_seconds);
            break;
        case PLAYER_OPERATION_NEXT_TRACK:
            /* Told to the rotor before the skip is asked for: the decode task
             * acts on it almost at once, and a track left early has to be
             * reported as rejected rather than as heard to the end. */
            if (snapshot.active_source == AUDIO_SOURCE_BLUETOOTH) {
                (void)bt_link_passthrough(JBT_KEY_NEXT);
                break;
            }
            if (snapshot.active_source == AUDIO_SOURCE_YANDEX) {
                yandex_rotor_note_skip();
            }
            if (!internet_radio_skip_track()) {
                ESP_LOGW(TAG, "nothing to skip");
            }
            break;
        case PLAYER_OPERATION_ADVANCE_ITEM:
            player_file_advance();
            break;
        case PLAYER_OPERATION_CUE_TRACK:
            player_file_cue_track(command.item_index);
            break;
        case PLAYER_OPERATION_FM_TUNE:
            player_fm_tune(command.frequency_khz);
            break;
        case PLAYER_OPERATION_FM_PRESET_ADD:
            player_fm_preset_add(command.frequency_khz);
            break;
        case PLAYER_OPERATION_LISTEN:
            player_listen_now();
            break;
        case PLAYER_OPERATION_LEVEL_NUDGE:
            if (!internet_radio_set_level_nudge(command.level_nudge_db)) {
                ESP_LOGW(TAG, "level nudge: no station open");
            }
            break;
        case PLAYER_OPERATION_FM_SEEK_UP:
        case PLAYER_OPERATION_FM_SEEK_DOWN:
            player_fm_seek(operation == PLAYER_OPERATION_FM_SEEK_UP);
            break;
        case PLAYER_OPERATION_PREVIOUS_ITEM:
        case PLAYER_OPERATION_NEXT_ITEM: {
            const bool forward = operation == PLAYER_OPERATION_NEXT_ITEM;
            if (snapshot.active_source == AUDIO_SOURCE_BLUETOOTH) {
                (void)bt_link_passthrough(forward ? JBT_KEY_NEXT : JBT_KEY_PREV);
            } else if (snapshot.active_source == AUDIO_SOURCE_FM) {
                /* Along the presets when there are any; nothing wraps, as on
                 * the station list. Off a preset, forward goes to the first
                 * and back to the last. Without presets the chip seeks. */
                const size_t count = player_control_fm_preset_count();
                const size_t at = snapshot.active_item_index;
                size_t target = PLAYER_ITEM_NONE;
                if (count == 0U) {
                    player_fm_seek(forward);
                } else if (at == PLAYER_ITEM_NONE) {
                    target = forward ? 0U : count - 1U;
                } else if (forward ? at + 1U < count : at > 0U) {
                    target = forward ? at + 1U : at - 1U;
                }
                fm_preset_t preset;
                if (target != PLAYER_ITEM_NONE && player_control_fm_preset_at(target, &preset)) {
                    player_fm_tune(preset.khz);
                }
            } else if (audio_source_is_files(snapshot.active_source)) {
                player_file_step(forward);
            } else if (snapshot.active_source == AUDIO_SOURCE_DLNA) {
                /* The neighbouring playable row of the open container, which
                 * only the source can find: the rows between are containers
                 * and formats with no decoder. Forward is the chain's own
                 * "this track is done", so it costs no extra request. */
                (void)dlna_source_skip(forward);
            } else {
                /* The station either side of the one playing. The bounds were
                 * checked by player_control_decide(), which had the same
                 * count in front of it - and starting an index the catalog no
                 * longer holds is refused below anyway. */
                const size_t target = forward ? snapshot.active_item_index + 1U
                                              : snapshot.active_item_index - 1U;
                (void)internet_radio_start_station_index(target);
            }
            break;
        }
        case PLAYER_OPERATION_TOGGLE_LIKE:
        case PLAYER_OPERATION_TOGGLE_DISLIKE: {
            /* Blocks on one POST, on the task that already blocks on three of
             * them to open a station. The mark is only moved once the API has
             * taken it: a heart that fills in and then quietly disagrees with
             * the phone is worse than one that does not move.
             *
             * One request even when the marks cross. The two lists exclude
             * each other server-side in both directions - measured by reading
             * both libraries around each call - so disliking a liked track
             * needs no second POST to take the like off, and the rotor's copy
             * of the marks follows the same rule. */
            const bool dislike = operation == PLAYER_OPERATION_TOGGLE_DISLIKE;
            char track_id[YANDEX_TRACK_ID_MAX + 1U];
            bool liked = false;
            bool disliked = false;
            if (!yandex_rotor_playing_track(track_id, sizeof(track_id), &liked, &disliked)) {
                ESP_LOGW(TAG, "nothing playing to mark");
                break;
            }
            const bool set = dislike ? !disliked : !liked;
            if (yandex_likes_set(track_id, dislike ? YANDEX_MARK_DISLIKE : YANDEX_MARK_LIKE,
                                 set) != ESP_OK) {
                break;
            }
            if (dislike) yandex_rotor_set_playing_disliked(set);
            else yandex_rotor_set_playing_liked(set);
            break;
        }
        case PLAYER_OPERATION_BROWSE_UP:
            if (snapshot.active_source == AUDIO_SOURCE_DLNA) {
                if (dlna_source_leave() == ESP_OK) {
                    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
                }
            } else {
                player_file_browse_up();
            }
            break;
        case PLAYER_OPERATION_BROWSE_REVEAL:
            player_file_reveal_playing();
            break;
        case PLAYER_OPERATION_STOP:
            (void)player_stop_active_source(snapshot.active_source);
            break;
        case PLAYER_OPERATION_NONE:
            break;
        case PLAYER_OPERATION_INVALID:
            ESP_LOGW(TAG, "invalid player command kind=%d source=%d", (int)command.kind,
                     (int)command.source);
            break;
        }
        atomic_store_explicit(&s_selecting, false, memory_order_release);
        /* Once per command, which is every moment the playing station can have
         * changed - and one comparison when it has not. */
        player_sync_station_icon();
    }
}

/* A button on the Bluetooth speaker, while it is the output: the same
 * commands the panel's own buttons post, so whatever is playing - a
 * station, a file, the rotor - answers to the speaker's play/pause and
 * next/previous. Posted, not executed: this runs on the link's task. */
#define PLAYER_SPEAKER_VOLUME_STEP 5

static void player_speaker_key(jbt_key_t key)
{
    player_command_t command = {.item_index = PLAYER_ITEM_NONE};
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    command.source = snapshot.active_source;
    switch (key) {
    case JBT_KEY_PLAY:
    case JBT_KEY_PAUSE:
        command.kind = PLAYER_COMMAND_TOGGLE;
        break;
    case JBT_KEY_STOP:
        command.kind = PLAYER_COMMAND_PAUSE;
        break;
    case JBT_KEY_NEXT:
        command.kind = snapshot.active_source == AUDIO_SOURCE_YANDEX ? PLAYER_COMMAND_NEXT_TRACK
                                                                     : PLAYER_COMMAND_NEXT_ITEM;
        break;
    case JBT_KEY_PREV:
        command.kind = PLAYER_COMMAND_PREVIOUS_ITEM;
        break;
    case JBT_KEY_VOLUME_UP:
    case JBT_KEY_VOLUME_DOWN: {
        /* The wheel steps the board's volume like the knob does; the link's
         * tick then tells the speaker the new level, and the UI adopts it. */
        const int step = key == JBT_KEY_VOLUME_UP ? PLAYER_SPEAKER_VOLUME_STEP : -PLAYER_SPEAKER_VOLUME_STEP;
        int volume = (int)board_audio_volume() + step;
        if (volume < 0) volume = 0;
        if (volume > 100) volume = 100;
        board_audio_set_volume((uint8_t)volume);
        return;
    }
    default:
        return;
    }
    (void)player_control_post(&command);
}

/* The FM tasks' stacks are in PSRAM. Made at boot and never ended, they sat in
 * internal RAM whatever was playing, and with the tuner's I2S input on the
 * bench that left 14 KB free with the largest block 7 KB: the USB player
 * found no 8 KB for its task and Yandex Music no room for TLS. Neither task
 * touches flash, which is what a stack in external memory has to avoid; the
 * control blocks stay internal. */
static bool player_fm_task_start(TaskFunction_t task, const char *name, uint32_t stack_size,
                                 UBaseType_t priority, StaticTask_t *control)
{
    StackType_t *stack = heap_caps_malloc(stack_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (stack == NULL) return false;
    if (xTaskCreateStatic(task, name, stack_size, NULL, priority, stack, control) == NULL) {
        free(stack);
        return false;
    }
    return true;
}

esp_err_t player_control_init(void)
{
    s_bt_volume_lock = xSemaphoreCreateMutex();
    s_fm_lock = xSemaphoreCreateMutex();
    if (s_bt_volume_lock == NULL || s_fm_lock == NULL) return ESP_ERR_NO_MEM;
    if (board_has_fm_tuner()) {
        player_control_fm_presets_reload();
        rds_decoder_reset(&s_fm_rds);
        static StaticTask_t s_monitor_control;
        static StaticTask_t s_pipe_control;
        if (fm_tuner_present() &&
            !player_fm_task_start(player_fm_monitor_task, "fm_monitor", PLAYER_FM_RDS_STACK, 3,
                                  &s_monitor_control)) {
            ESP_LOGW(TAG, "fm: no monitor task");
        }
        /* Above the RDS reader: a late block is a click, a late group is not. */
        if (fm_tuner_present() && board_fm_captured() &&
            !player_fm_task_start(player_fm_pipe_task, "fm_pipe", PLAYER_FM_PIPE_STACK, 6,
                                  &s_pipe_control)) {
            ESP_LOGW(TAG, "fm: no I2S pipe task");
        }
    }
    if (board_bt_through_s3()) {
        static StaticTask_t s_bt_pipe_control;
        // As high as the tuner's: a late block is a click here too.
        if (!player_fm_task_start(player_bt_pipe_task, "bt_pipe", PLAYER_BT_PIPE_STACK, 6,
                                  &s_bt_pipe_control)) {
            ESP_LOGW(TAG, "bluetooth: no I2S pipe task");
        }
    }
    bt_link_set_key_listener(player_speaker_key);
    if (s_command_queue != NULL) {
        return ESP_OK;
    }

    atomic_store_explicit(&s_active_source, AUDIO_SOURCE_NONE, memory_order_release);
    atomic_store_explicit(&s_rssi_seen, false, memory_order_release);
    atomic_store_explicit(&s_rssi_updated_ms, 0U, memory_order_relaxed);
    atomic_store_explicit(&s_rssi_valid, false, memory_order_release);
    atomic_store_explicit(&s_rssi_dbm, 0, memory_order_relaxed);
    atomic_flag_clear_explicit(&s_rssi_refreshing, memory_order_release);
    s_playing_path_lock = xSemaphoreCreateMutex();
    if (s_playing_path_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    s_command_queue = xQueueCreate(PLAYER_COMMAND_QUEUE_LENGTH,
                                   sizeof(player_command_t));
    if (s_command_queue == NULL) {
        vSemaphoreDelete(s_playing_path_lock);
        s_playing_path_lock = NULL;
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(player_control_task, "player_control",
                    PLAYER_CONTROL_TASK_STACK_SIZE, NULL,
                    PLAYER_CONTROL_TASK_PRIORITY, NULL) != pdPASS) {
        vQueueDelete(s_command_queue);
        vSemaphoreDelete(s_playing_path_lock);
        s_command_queue = NULL;
        s_playing_path_lock = NULL;
        return ESP_ERR_NO_MEM;
    }
    file_player_set_finished_callback(player_file_track_finished);
    file_player_set_cue_track_callback(player_file_cue_track_changed);
    // PSRAM only: without it a .cue track plays its file from the start.
    s_cue_state = heap_caps_calloc(1U, sizeof(*s_cue_state), MALLOC_CAP_SPIRAM);
    if (s_cue_state == NULL) ESP_LOGW(TAG, "no memory for .cue playback");
    usb_storage_set_media_removing_callback(player_file_media_removing);
    return ESP_OK;
}

bool player_control_post_stream_test(const char *url, const char *name)
{
    if (url == NULL) return false;
    if (strlen(url) > STATION_CATALOG_URL_MAX_LEN) return false;
    taskENTER_CRITICAL(&s_test_lock);
    snprintf(s_test_url, sizeof(s_test_url), "%s", url);
    snprintf(s_test_name, sizeof(s_test_name), "%s", name == NULL ? "" : name);
    taskEXIT_CRITICAL(&s_test_lock);
    const player_command_t command = {
        .kind = PLAYER_COMMAND_TEST_STREAM,
        .source = AUDIO_SOURCE_INTERNET_RADIO,
        .item_index = PLAYER_ITEM_NONE,
    };
    return player_control_post(&command);
}

bool player_control_post(const player_command_t *command)
{
    return command != NULL && s_command_queue != NULL &&
           xQueueSend(s_command_queue, command, 0) == pdTRUE;
}

/* Says that the last "play" had nothing to start.
 *
 * Written before the per-source branches, so a source's own failure - a file
 * that would not open, an account without a subscription - still wins: those
 * describe what went wrong, this only says nothing was attempted.
 *
 * It exists because the alternative is a screen that says "stopped" and a
 * control that does nothing, which is the hardest kind of fault to report and
 * the easiest to mistake for a broken encoder. */
/* These lines travel in the snapshot and are drawn by the panel and the browser
 * alike, so the language comes from the copy the UI publishes rather than from
 * either face. Read per call: a snapshot is built a few times a second and the
 * setting can change between two of them. */
static const char *player_text(device_text_id_t id)
{
    return device_text(id, device_settings_published_language());
}

bool player_control_browse_failed(void)
{
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    const uint32_t failed =
        atomic_load_explicit(&s_browse_failed_at_ms, memory_order_acquire);
    return failed != 0U && (uint32_t)(now_ms - failed) < PLAYER_NO_RESUME_NOTICE_MS;
}

static void player_note_nothing_started(player_snapshot_t *snapshot)
{
    const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    const uint32_t bt_old = atomic_load_explicit(&s_bt_module_old_at_ms, memory_order_acquire);
    if ((bt_old != 0U && (uint32_t)(now_ms - bt_old) < PLAYER_NO_RESUME_NOTICE_MS) ||
        bt_link_output_needs_new_module()) {
        snprintf(snapshot->error, sizeof(snapshot->error), "%s",
                 player_text(DEVICE_TEXT_ERROR_BT_MODULE_OLD));
        return;
    }
    if (player_control_browse_failed()) {
        snprintf(snapshot->error, sizeof(snapshot->error), "%s",
                 player_text(DEVICE_TEXT_ERROR_FOLDER_FAILED));
        return;
    }
    const uint32_t at = atomic_load_explicit(&s_no_resume_at_ms, memory_order_acquire);
    if (at == 0U) return;
    if ((uint32_t)(now_ms - at) >= PLAYER_NO_RESUME_NOTICE_MS) return;
    snprintf(snapshot->error, sizeof(snapshot->error), "%s",
             player_text(DEVICE_TEXT_ERROR_NOTHING_TO_RESUME));
}

void player_control_get_snapshot(player_snapshot_t *snapshot)
{
    if (snapshot == NULL) {
        return;
    }

    memset(snapshot, 0, sizeof(*snapshot));
    snapshot->listening = atomic_load_explicit(&s_listen_pressed, memory_order_acquire) ||
                          atomic_load_explicit(&s_file_listen_pressed, memory_order_acquire);
    /* What the build has, before what the device currently sees. A part that
     * is not on this board must not be startable at all - not from the home
     * screen, which already leaves its row out, and not from the web or from
     * autoplay either, both of which come through here. player_control_decide()
     * refuses a source whose bit is missing, so this one test covers all
     * three. */
    snapshot->capabilities = PLAYER_CAP_INTERNET_RADIO;
    // Zero is a row; no source has a cursor row unless it says so below.
    snapshot->cursor_item_index = PLAYER_ITEM_NONE;
    snapshot->usb_media = usb_storage_media();
    snapshot->sd_media = sd_storage_media();
    /* The sum of the two counters that can change a list under the browser:
     * this module's, which covers directories and the station catalogue, and
     * the rotor's, which moves only when a refresh actually found different
     * stations. Both only ever increase, so the sum only ever increases -
     * which is what the browser relies on to ignore a reply that arrives out
     * of order. Which of the two moved does not matter: either means the names
     * it is holding may be stale, and re-fetching the list it is already
     * showing costs one GET. */
    snapshot->listing_revision =
        player_control_listing_revision() + yandex_catalog_revision();
    snapshot->files_entry_count = file_storage_entry_count();
    if (board_has_usb() && usb_storage_is_mounted()) {
        snapshot->capabilities |= PLAYER_CAP_USB;
    }
    // Always, when the socket exists: see PLAYER_CAP_SD. What is actually in
    // the slot is sd_media.
    if (board_has_sd_card()) {
        snapshot->capabilities |= PLAYER_CAP_SD;
    }
    /* The two sources Settings can switch off, and the switch is honoured
     * here rather than only on the panel's home screen. This is what makes it
     * mean the same thing everywhere: the browser builds its source tabs out
     * of these capabilities, and player_control_decide() refuses SELECT_SOURCE
     * for one that is absent. Hidden on the device but still offered - and
     * startable - from the web was the state before.
     *
     * Not the file on the card: this runs on every snapshot. The switches come
     * from the copy the UI publishes, and until it has published anything both
     * sources count as present - a source that vanishes for the first second
     * after boot is worse than one that appears. */
    bool yandex_enabled = true;
    bool dlna_enabled = true;
    (void)device_settings_published_switches(&yandex_enabled, &dlna_enabled);
    if (BOARD_HAS_YANDEX_MUSIC && yandex_enabled && yandex_auth_is_authorized()) {
        snapshot->capabilities |= PLAYER_CAP_YANDEX;
    }
    // Always, when the build has it and the switch is on: see PLAYER_CAP_DLNA.
    // Whether a server answered is discovered by selecting the source, not
    // before.
    if (BOARD_HAS_DLNA && dlna_enabled) {
        snapshot->capabilities |= PLAYER_CAP_DLNA;
    }
    if (board_has_bluetooth() && bt_link_alive()) {
        snapshot->capabilities |= PLAYER_CAP_BLUETOOTH;
    }
    if (board_has_fm_tuner() && fm_tuner_present()) {
        snapshot->capabilities |= PLAYER_CAP_FM;
    }
    snapshot->active_source =
        (audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire);

    /* Filled for every source, not just the radio. It used to live in the
     * radio branch on the grounds that nothing on the USB screen depends on
     * the network - but the player screen now carries one status strip for
     * both, and a strip reporting no signal while the device is plainly
     * connected is worse than one reporting nothing at all. */
    player_refresh_rssi_if_due();
    snapshot->wifi_rssi_valid =
        atomic_load_explicit(&s_rssi_valid, memory_order_acquire);
    snapshot->wifi_rssi_dbm =
        (int8_t)atomic_load_explicit(&s_rssi_dbm, memory_order_relaxed);
    const wifi_provisioning_status_t wifi = wifi_provisioning_status();
    const wifi_provisioning_mode_t wifi_mode = wifi.mode;
    snapshot->wifi_connected = wifi_mode == WIFI_PROVISIONING_STA_CONNECTED;
    snapshot->wired = wifi.wired;
    snapshot->wifi_setup_ap = wifi_mode == WIFI_PROVISIONING_AP_SETUP;

    player_note_nothing_started(snapshot);

    if (snapshot->active_source == AUDIO_SOURCE_FM) {
        /* The frequency takes the station's place and the reception the
         * track's, and the presets are the list. */
        snapshot->active_item_index = PLAYER_ITEM_NONE;
        snapshot->item_count = player_control_fm_preset_count();
        snprintf(snapshot->codec, sizeof(snapshot->codec), "FM");
        if (atomic_load_explicit(&s_fm_failed, memory_order_acquire)) {
            snapshot->playback_state = PLAYER_PLAYBACK_ERROR;
            snprintf(snapshot->error, sizeof(snapshot->error), "%s",
                     player_text(DEVICE_TEXT_ERROR_FM_TUNER));
            return;
        }
        if (!atomic_load_explicit(&s_fm_on, memory_order_acquire)) {
            snapshot->playback_state = PLAYER_PLAYBACK_STOPPED;
            return;
        }
        snapshot->playback_state = atomic_load_explicit(&s_fm_muted, memory_order_acquire)
                                       ? PLAYER_PLAYBACK_PAUSED
                                       : PLAYER_PLAYBACK_PLAYING;
        rda5807_status_t status;
        int bars = 0;
        const bool seen = player_fm_status(&status, &bars);
        const bool scanning = player_fm_scanning();
        const bool seeking =
            scanning || atomic_load_explicit(&s_fm_seeking, memory_order_acquire);
        const uint32_t settled = atomic_load_explicit(&s_fm_khz, memory_order_acquire);
        snapshot->fm_khz = settled;
        snapshot->active_item_index = player_fm_preset_index(settled);
        snapshot->track_tag_revision = player_fm_rds_revision();
        /* While a seek runs the chip's channel moves, and showing it move
         * is what says the seek is working. A scan says where it has got to
         * itself. */
        const uint32_t moving =
            scanning ? atomic_load_explicit(&s_fm_scan_khz, memory_order_acquire) : status.khz;
        char frequency[12];
        player_fm_frequency_text(seen && seeking ? moving : settled, frequency,
                                 sizeof(frequency));
        snprintf(snapshot->context, sizeof(snapshot->context), "%s %s", frequency,
                 player_text(DEVICE_TEXT_FM_MHZ));
        if (seen && !seeking) {
            snapshot->fm_stereo = status.stereo;
            snapshot->fm_signal = (uint8_t)(bars < 0 ? 0 : bars);
        }
        // The station the mark was about is not the one being passed.
        snapshot->fm_rds = !scanning && player_fm_rds_heard();
        snapshot->fm_scanning = scanning;
        if (seeking) {
            snprintf(snapshot->stream_title, sizeof(snapshot->stream_title), "%s",
                     player_text(scanning ? DEVICE_TEXT_FM_SCANNING : DEVICE_TEXT_FM_SEEKING));
        } else if (seen) {
            snprintf(snapshot->stream_title, sizeof(snapshot->stream_title), "%s, %s %d/%d",
                     player_text(status.stereo ? DEVICE_TEXT_FM_STEREO : DEVICE_TEXT_FM_MONO),
                     player_text(DEVICE_TEXT_FM_SIGNAL), bars, PLAYER_FM_SIGNAL_BARS);
        }
        return;
    }

    if (snapshot->active_source == AUDIO_SOURCE_BLUETOOTH) {
        /* What the module last said. The phone's name takes the place of a
         * station's, and "performer - track" the ICY line's, so both faces
         * draw it through the station derivation with no list behind it -
         * the way a media server's track is drawn. Nothing connected is
         * stopped with an empty name, which the panel turns into the
         * pairing hint. */
        player_bt_sync_volume();
        bt_link_brief_t state;
        bt_link_brief(&state);
        const bool connected = state.status.connection == JBT_CONN_CONNECTED;
        if (!bt_link_alive()) {
            snapshot->playback_state = PLAYER_PLAYBACK_ERROR;
            snprintf(snapshot->error, sizeof(snapshot->error), "%s",
                     player_text(DEVICE_TEXT_ERROR_BLUETOOTH_MODULE));
        } else if (!connected) {
            snapshot->playback_state = PLAYER_PLAYBACK_STOPPED;
        } else if (state.status.play == JBT_PLAY_PLAYING) {
            snapshot->playback_state = PLAYER_PLAYBACK_PLAYING;
        } else if (state.status.play == JBT_PLAY_PAUSED) {
            snapshot->playback_state = PLAYER_PLAYBACK_PAUSED;
        } else {
            snapshot->playback_state = PLAYER_PLAYBACK_STOPPED;
        }
        snapshot->active_item_index = PLAYER_ITEM_NONE;
        snapshot->item_count = 0U;
        if (connected) bt_link_peer_name(snapshot->context, sizeof(snapshot->context));
        /* The title alone here; the performer and the album travel as tags
         * (player_control_track_tags), because a performer with a dash in
         * their name - "Nora En Pure - Purified Radio", seen on the first
         * phone - is cut in two by the ICY split. */
        bt_link_track_text(snapshot->stream_title, sizeof(snapshot->stream_title), NULL, 0U,
                           NULL, 0U);
        snprintf(snapshot->codec, sizeof(snapshot->codec), "%s",
                 state.status.codec == JBT_CODEC_AAC ? "AAC" : state.status.codec == JBT_CODEC_SBC ? "SBC" : "");
        snapshot->sample_rate_hz = state.status.sample_rate;
        snapshot->track_tag_revision = state.track_revision;
        return;
    }

    if (audio_source_is_files(snapshot->active_source)) {
        file_player_status_t usb_status;
        file_player_get_status(&usb_status);
        snapshot->playback_state = player_playback_from_file(usb_status.state);
        snapshot->active_item_index =
            atomic_load_explicit(&s_files_item_index, memory_order_acquire);
        snapshot->cursor_item_index =
            atomic_load_explicit(&s_files_cursor_revision, memory_order_acquire) ==
                    player_control_listing_revision()
                ? atomic_load_explicit(&s_files_cursor_index, memory_order_acquire)
                : PLAYER_ITEM_NONE;
        snapshot->item_count = file_storage_entry_count();
        // The directory being browsed takes the place the radio gives the
        // station name, and the file name the place of the ICY title.
        (void)file_storage_current_path(snapshot->context, sizeof(snapshot->context));
        snprintf(snapshot->stream_title, sizeof(snapshot->stream_title), "%s",
                 usb_status.track);
        snprintf(snapshot->codec, sizeof(snapshot->codec), "%s", usb_status.codec);
        snapshot->bitrate_kbps = usb_status.bitrate_kbps;
        snapshot->sample_rate_hz = usb_status.sample_rate_hz;
        snapshot->track_tag_revision =
            usb_status.tags_revision +
            atomic_load_explicit(&s_file_heard_revision, memory_order_acquire);
        if (usb_status.state == FILE_PLAYER_STATE_ERROR) {
            snprintf(snapshot->error, sizeof(snapshot->error), "%s",
                     player_text(DEVICE_TEXT_ERROR_FILE_FAILED));
        }
        return;
    }

    internet_radio_status_t radio_status;
    internet_radio_get_status(&radio_status);
    snapshot->playback_state = player_playback_from_radio(radio_status.state);
    if (snapshot->active_source == AUDIO_SOURCE_YANDEX) {
        /* The rotor's list, and the row this task remembers starting: the
         * radio status reports SIZE_MAX for a chain by design. */
        size_t row = atomic_load_explicit(&s_yandex_item_index, memory_order_acquire);
        /* A station resumed at boot was started before the dashboard arrived,
         * so it began with no row at all. Looked up here, where the answer is
         * wanted, and only until it is found: without this the list showed
         * nothing marked while that very station played. */
        /* Only while something is on: stopping a station clears the row on
         * purpose, and looking it up again here would put the mark straight
         * back on a station that is no longer playing. */
        /* And looked up again whenever the list has been replaced: a station
         * is the row it was started from only until the next refresh, which
         * can put another wave there. The row then named the wrong station
         * under the player - a refresh took "Биг-бит" off row 8 while it
         * played, and the page called it what had moved in. */
        const unsigned int revision = yandex_catalog_revision();
        if (snapshot->playback_state != PLAYER_PLAYBACK_STOPPED &&
            (row == PLAYER_ITEM_NONE ||
             revision != atomic_load_explicit(&s_yandex_row_revision, memory_order_acquire))) {
            char id[YANDEX_STATION_ID_MAX + 1U];
            if (player_control_playing_yandex_station(id, sizeof(id), NULL, 0U, NULL, 0U)) {
                const size_t found = player_yandex_row_of(id);
                if (found != PLAYER_ITEM_NONE || row != PLAYER_ITEM_NONE) {
                    row = found;
                    atomic_store_explicit(&s_yandex_item_index, row, memory_order_release);
                }
            }
            atomic_store_explicit(&s_yandex_row_revision, revision, memory_order_release);
        }
        snapshot->active_item_index = row;
        snapshot->item_count = yandex_catalog_count();
        /* The like mark, which only this source has: a station and a file
         * belong to nobody's library. It travels in the snapshot because both
         * screens that draw it - the device's and the web's - already poll
         * for one, and it changes about as often as the track does. */
        char track_id[YANDEX_TRACK_ID_MAX + 1U];
        bool liked = false;
        bool disliked = false;
        if (yandex_rotor_playing_track(track_id, sizeof(track_id), &liked, &disliked)) {
            snapshot->track_likeable = true;
            snapshot->track_liked = liked;
            snapshot->track_disliked = disliked;
        }
    } else if (snapshot->active_source == AUDIO_SOURCE_DLNA) {
        /* The server's listing, and the row inside it that is playing. The
         * radio status reports SIZE_MAX for a chain by design, exactly as it
         * does for the rotor, so the row comes from the source instead.
         *
         * `context` is left to the radio's station name below: it holds the
         * album or folder handed to internet_radio_start_track_chain(), which
         * is what the player block should say a media server's tracks came
         * from. */
        const size_t row = dlna_source_playing_index();
        snapshot->active_item_index = row < DLNA_SOURCE_ENTRY_MAX ? row : PLAYER_ITEM_NONE;
        const size_t came_from = dlna_source_came_from_index();
        snapshot->cursor_item_index =
            came_from < DLNA_SOURCE_ENTRY_MAX ? came_from : PLAYER_ITEM_NONE;
        snapshot->item_count = dlna_source_entry_count();
        snapshot->browse_has_parent = !dlna_source_at_root();
    } else {
        snapshot->active_item_index = radio_status.station_index;
        snapshot->item_count = internet_radio_station_count();
    }
    if (snapshot->active_source == AUDIO_SOURCE_DLNA) {
        /* The container being browsed, which is what a volume puts here too:
         * on both, `context` is where the rows come from. The album a track
         * came from is not lost by this - it is the heading of the container
         * the track was started in, and browsing away from it is the same
         * gesture that changes a file browser's path under a playing file. */
        snprintf(snapshot->context, sizeof(snapshot->context), "%s", dlna_source_heading());
    } else {
        snprintf(snapshot->context, sizeof(snapshot->context), "%s", radio_status.station);
    }
    snprintf(snapshot->stream_title, sizeof(snapshot->stream_title), "%s",
             radio_status.title);
    // What was heard stands in for the title - on a station's source alone.
    if (snapshot->active_source == AUDIO_SOURCE_INTERNET_RADIO) {
        taskENTER_CRITICAL(&s_heard_lock);
        if (s_heard_line[0] != '\0') {
            snprintf(snapshot->stream_title, sizeof(snapshot->stream_title), "%s", s_heard_line);
        }
        taskEXIT_CRITICAL(&s_heard_lock);
    }
    snprintf(snapshot->codec, sizeof(snapshot->codec), "%s", radio_status.codec);
    snapshot->bitrate_kbps = radio_status.bitrate_kbps;
    snapshot->sample_rate_hz = radio_status.sample_rate_hz;
    if (radio_status.state == INTERNET_RADIO_STATE_ERROR) {
        /* An account without an active subscription gets preview variants only,
         * and that is worth saying: everything else about it looks exactly
         * like a station that would not open. */
        if (snapshot->active_source == AUDIO_SOURCE_YANDEX &&
            yandex_rotor_last_error() == ESP_ERR_NOT_SUPPORTED) {
            snprintf(snapshot->error, sizeof(snapshot->error), "%s",
                     player_text(DEVICE_TEXT_ERROR_YANDEX_SUBSCRIPTION));
        } else {
            snprintf(snapshot->error, sizeof(snapshot->error),
                     "%s", player_text(DEVICE_TEXT_ERROR_STATION_FAILED));
        }
    }
}

bool player_control_last_station(size_t *index)
{
    return internet_radio_saved_station_index(index);
}

bool player_control_input_fill(uint8_t *percent)
{
    if (percent == NULL) return false;
    const audio_source_t source =
        (audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire);
    uint8_t reported;
    if (audio_source_is_files(source)) {
        file_player_status_t status;
        file_player_get_status(&status);
        if (status.state != FILE_PLAYER_STATE_PLAYING &&
            status.state != FILE_PLAYER_STATE_PAUSED) {
            return false;
        }
        reported = status.buffer_percent;
    } else if (audio_source_is_stations(source)) {
        internet_radio_status_t status;
        internet_radio_get_status(&status);
        if (status.state != INTERNET_RADIO_STATE_PLAYING &&
            status.state != INTERNET_RADIO_STATE_PAUSED) {
            return false;
        }
        reported = status.buffer_percent;
    } else {
        return false;
    }
    if (reported == RADIO_PREBUFFER_PERCENT_NONE) return false;
    *percent = reported;
    return true;
}

bool player_control_track_progress(uint32_t *elapsed_seconds, uint32_t *total_seconds)
{
    if (elapsed_seconds == NULL || total_seconds == NULL) return false;
    const audio_source_t source =
        (audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire);
    if (source == AUDIO_SOURCE_BLUETOOTH) {
        /* The phone reports its position once a second and the track's
         * length with the track; a phone that reports neither shows no bar. */
        bt_link_brief_t brief;
        bt_link_brief(&brief);
        if (brief.status.connection != JBT_CONN_CONNECTED || brief.duration_ms == 0U) return false;
        *elapsed_seconds = brief.position_ms / 1000U;
        *total_seconds = brief.duration_ms / 1000U;
        return true;
    }
    if (source == AUDIO_SOURCE_DLNA) {
        /* Counted here rather than asked for: the server only hands out a file
         * and has no idea how far anybody is into it. */
        if (!internet_radio_track_elapsed(elapsed_seconds)) return false;
        *total_seconds = dlna_source_playing_seconds();
        return true;
    }
    if (!audio_source_is_files(source)) return false;

    file_player_status_t status;
    file_player_get_status(&status);
    if (status.state != FILE_PLAYER_STATE_PLAYING && status.state != FILE_PLAYER_STATE_PAUSED) {
        return false;
    }
    *elapsed_seconds = status.elapsed_seconds;
    *total_seconds = status.total_seconds;
    return true;
}

bool player_control_track_seekable(void)
{
    const audio_source_t source =
        (audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire);
    uint32_t elapsed = 0U;
    uint32_t total = 0U;
    if (!player_control_track_progress(&elapsed, &total) || total == 0U) return false;
    if (source == AUDIO_SOURCE_DLNA) {
        return dlna_source_playing_byte_seek() && internet_radio_track_seekable();
    }
    return audio_source_is_files(source);
}

bool player_control_track_tags(audio_tags_t *tags)
{
    if (tags == NULL) return false;
    audio_tags_clear(tags);
    const audio_source_t source =
        (audio_source_t)atomic_load_explicit(&s_active_source, memory_order_acquire);
    if (source == AUDIO_SOURCE_BLUETOOTH) {
        bt_link_track_text(tags->title, sizeof(tags->title), tags->artist, sizeof(tags->artist),
                           tags->album, sizeof(tags->album));
        return audio_tags_have_text(tags);
    }
    if (!audio_source_is_files(source)) return false;

    file_player_get_tags(tags);
    // An untagged file's song as a recognition heard it, or any file's the key asked about.
    taskENTER_CRITICAL(&s_heard_lock);
    if (s_file_heard_title[0] != '\0' && (s_file_heard_override || !audio_tags_have_text(tags))) {
        snprintf(tags->artist, sizeof(tags->artist), "%s", s_file_heard_artist);
        snprintf(tags->title, sizeof(tags->title), "%s", s_file_heard_title);
    }
    taskEXIT_CRITICAL(&s_heard_lock);
    // False for an untagged file, so the caller falls back to the file name
    // rather than clearing three rows it has nothing to put in. The player
    // clears these when it starts a track, so they never outlive their file.
    return audio_tags_have_text(tags);
}

const station_catalog_entry_t *player_control_station_at(size_t index)
{
    return internet_radio_station_at(index);
}

bool player_control_file_entry_at(size_t index, file_browser_entry_t *entry)
{
    return file_storage_entry_at(index, entry);
}

static bool copy_field(char *out, size_t out_size, const char *value)
{
    if (out == NULL) return true;  // the caller did not ask for this one
    const size_t length = strlen(value);
    if (length >= out_size) return false;
    memcpy(out, value, length + 1U);
    return true;
}

bool player_control_playing_yandex_station(char *id, size_t id_size, char *name,
                                           size_t name_size, char *from, size_t from_size)
{
    yandex_station_t station;
    taskENTER_CRITICAL(&s_yandex_station_lock);
    const bool known = s_yandex_station_known;
    station = s_yandex_station;
    taskEXIT_CRITICAL(&s_yandex_station_lock);
    if (!known || station.id[0] == '\0') return false;
    return copy_field(id, id_size, station.id) && copy_field(name, name_size, station.name) &&
           copy_field(from, from_size, station.from);
}

void player_control_set_yandex_station(const char *id, const char *name, const char *from)
{
    if (id == NULL || id[0] == '\0') return;
    yandex_station_t station;
    memset(&station, 0, sizeof(station));
    // Refused rather than truncated: half an id names no station, and half a
    // name would go on the screen.
    if (!copy_field(station.id, sizeof(station.id), id) ||
        !copy_field(station.name, sizeof(station.name), name == NULL ? "" : name) ||
        !copy_field(station.from, sizeof(station.from), from == NULL ? "" : from)) {
        ESP_LOGW(TAG, "the remembered yandex station does not fit; ignoring it");
        return;
    }
    player_yandex_remember(&station);
}

/* "/usb0/LP/album.cue#7": the sheet and the track's number in it - see
 * player_control_playing_file_path(). Opens the folder the sheet is in, where
 * its tracks are listed, and starts the track - or the sheet itself, when the
 * folder does not list them (its files are not beside it). False when the
 * sheet or the track is not there any more. */
static bool player_file_resume_cue(const char *path)
{
    const char *hash = strrchr(path, '#');
    if (hash == NULL || hash - path < 4 || strncasecmp(hash - 4, ".cue", 4) != 0) return false;
    char *end = NULL;
    const unsigned long number = strtoul(hash + 1, &end, 10);
    if (end == hash + 1 || *end != '\0' || number == 0UL || number > 99UL) return false;
    char sheet[FILE_BROWSER_PATH_MAX_LEN];
    const size_t length = (size_t)(hash - path);
    if (length >= sizeof(sheet)) return false;
    memcpy(sheet, path, length);
    sheet[length] = '\0';
    if (strncmp(sheet, SD_STORAGE_ROOT_PATH "/", sizeof(SD_STORAGE_ROOT_PATH)) == 0) {
        (void)sd_storage_mount();
    }
    if (!file_storage_path_mounted(sheet)) return false;
    // The folder is the sheet's path cut at its last slash, in place: a second
    // kilobyte of path is more than this stack should carry.
    char *slash = strrchr(sheet, '/');
    size_t row = SIZE_MAX;
    if (slash != NULL && slash != sheet) {
        *slash = '\0';
        const esp_err_t read = file_storage_read_directory(sheet);
        *slash = '/';
        if (read == ESP_OK) row = file_storage_find_cue_track(sheet, (uint8_t)number);
    }
    if (row == SIZE_MAX) {
        if (file_storage_read_playlist(sheet) != ESP_OK) return false;
        row = file_storage_find_cue_track(sheet, (uint8_t)number);
    }
    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
    if (row >= file_storage_entry_count()) return false;
    player_file_select_item(row, PLAYER_PLAYBACK_STOPPED);
    return true;
}

bool player_control_selecting(void)
{
    return atomic_load_explicit(&s_selecting, memory_order_acquire);
}

unsigned int player_control_start_failures(void)
{
    return atomic_load_explicit(&s_start_failures, memory_order_acquire);
}

unsigned int player_control_sd_refusals(void)
{
    return atomic_load_explicit(&s_sd_refusals, memory_order_acquire);
}

bool player_control_file_resume_path(const char *path)
{
    char parent[FILE_BROWSER_PATH_MAX_LEN];
    if (path == NULL || path[0] == '\0') return false;
    const char *hash = strrchr(path, '#');
    if (hash != NULL && hash - path >= 4 && strncasecmp(hash - 4, ".cue", 4) == 0) {
        return player_file_resume_cue(path);
    }
    if (!file_browser_path_parent(path, parent, sizeof(parent))) return false;
    /* Which volume the remembered path is on is in the path itself. The card
     * has to be mounted before it can be searched, and this is the one caller
     * that reaches it without going through a source selection - autoplay at
     * boot resumes the file directly. Mounting is idempotent, so a card that
     * a select has already brought up costs nothing here. */
    if (strncmp(path, SD_STORAGE_ROOT_PATH "/", sizeof(SD_STORAGE_ROOT_PATH)) == 0) {
        (void)sd_storage_mount();
    }
    if (!file_storage_path_mounted(path)) return false;

    /* Open the directory first: the remembered name is only meaningful inside
     * it, and if that fails there is nothing to search. */
    if (file_storage_read_directory(parent) != ESP_OK) {
        // Back to the volume's own root, whichever it is: the browser has to
        // open somewhere, and the root is the one directory always there.
        char root[FILE_BROWSER_PATH_MAX_LEN];
        (void)file_browser_path_volume_root(path, root, sizeof(root));
        (void)file_storage_read_directory(root);
        atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
        return false;
    }
    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);

    const char *name = strrchr(path, '/');
    name = name == NULL ? path : name + 1;
    const size_t index = file_storage_find_entry(name);
    if (index >= file_storage_entry_count()) return false;
    file_browser_entry_t entry;
    /* A directory - or a playlist - that took the file's name is not the track
     * we remembered. */
    if (!file_storage_entry_at(index, &entry) || entry.kind != FILE_BROWSER_ENTRY_FILE) {
        return false;
    }
    // Nothing is playing at start-up, so this can only be a fresh start.
    player_file_select_item(index, PLAYER_PLAYBACK_STOPPED);
    return true;
}

unsigned int player_control_listing_revision(void)
{
    return atomic_load_explicit(&s_listing_revision, memory_order_acquire);
}

void player_control_note_listing_changed(void)
{
    atomic_fetch_add_explicit(&s_listing_revision, 1U, memory_order_release);
}
