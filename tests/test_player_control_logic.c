#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "audio_level.h"
#include "player_control.h"

/* Every fixture below is a device that is on a network: the two sources that
   stream from the internet are refused without one, which is its own test at
   the end rather than something every other case has to think about. */

static void test_toggle_maps_playing_to_pause(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_TOGGLE};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_PAUSE);
}

/* A lost station is tried for as long as it takes, so the press is how it
   ends; a station still connecting for the first time is left to finish. */
static void test_toggle_stops_a_station_being_reconnected(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_RECONNECTING};
    player_command_t command = {.kind = PLAYER_COMMAND_TOGGLE};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_STOP);
    state.playback_state = PLAYER_PLAYBACK_CONNECTING;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_NONE);
}

static void test_active_station_is_not_restarted(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 2, .item_count = 7};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_NONE);
}

/* The same reboot, seen from the player screen rather than the list: autoplay
   opens it, the start it asked for never happens, and what is left is a screen
   saying "stopped" with no source. A press of the encoder is a TOGGLE, and it
   has to start something - the executor adopts the radio when nothing has been
   chosen. ui.c used to drop the press before it got this far, which is what
   made that screen a dead end. */
static void test_toggle_starts_the_saved_station_without_a_selected_source(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_NONE,
                               .playback_state = PLAYER_PLAYBACK_STOPPED};
    player_command_t command = {.kind = PLAYER_COMMAND_TOGGLE};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_SAVED);
    /* And after a failed attempt, which is the other way that screen is
       reached. */
    state.playback_state = PLAYER_PLAYBACK_ERROR;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_SAVED);
    /* Accepted even with no network, unlike a press on a row in the list. The
       asymmetry is deliberate: the row press has a station to refuse, while
       this one is the only control on a screen that is otherwise doing
       nothing. Started, the radio reports a connection error - which is an
       answer. Refusing in silence is the fault this test exists for. */
    state.wifi_connected = false;
    state.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_SAVED);
}

/* After a reboot no source is selected, yet both screens already show the
   station list: a press on a row must start the station rather than vanish. */
static void test_station_starts_without_a_selected_source(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_NONE,
                               .playback_state = PLAYER_PLAYBACK_STOPPED,
                               .active_item_index = PLAYER_ITEM_NONE,
                               .item_count = 7};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_ITEM);
}

/* The catalogue's bounds still hold here: with no source the index comes from
   that same list, and there is no row past its end. */
static void test_station_index_past_the_catalog_is_refused_without_a_source(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_NONE,
                               .playback_state = PLAYER_PLAYBACK_STOPPED,
                               .item_count = 7};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 7};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

/* Trying a station from the playlist editor interrupts whatever plays: one
   output cannot do both, and the button says what it will do. */
static void test_a_stream_test_is_always_accepted(void)
{
    player_snapshot_t idle = {.wifi_connected = true, .active_source = AUDIO_SOURCE_NONE,
                              .playback_state = PLAYER_PLAYBACK_STOPPED};
    player_snapshot_t busy = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                              .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_TEST_STREAM,
                                .source = AUDIO_SOURCE_INTERNET_RADIO,
                                .item_index = PLAYER_ITEM_NONE};
    assert(player_control_decide(&idle, &command) == PLAYER_OPERATION_TEST_STREAM);
    assert(player_control_decide(&busy, &command) == PLAYER_OPERATION_TEST_STREAM);
}

static void test_failed_active_station_can_be_retried(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_ERROR,
                               .active_item_index = 2, .item_count = 7};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_ITEM);
}

static void test_healthy_active_source_reselect_is_noop(void)
{
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_INTERNET_RADIO,
                               .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                .source = AUDIO_SOURCE_INTERNET_RADIO};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_NONE);
}

static void test_failed_active_source_can_be_reselected(void)
{
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_INTERNET_RADIO,
                               .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_ERROR};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                .source = AUDIO_SOURCE_INTERNET_RADIO};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_SELECT_SOURCE);
}

static void test_unavailable_source_is_rejected(void)
{
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_INTERNET_RADIO};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                .source = AUDIO_SOURCE_BLUETOOTH};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

static void test_radio_state_maps_to_public_playback_state(void)
{
    assert(player_playback_from_radio(INTERNET_RADIO_STATE_CONNECTING) ==
           PLAYER_PLAYBACK_CONNECTING);
    assert(player_playback_from_radio(INTERNET_RADIO_STATE_RECONNECTING) ==
           PLAYER_PLAYBACK_RECONNECTING);
}

static void test_snapshot_equality_detects_bitrate_change(void)
{
    player_snapshot_t left = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                              .playback_state = PLAYER_PLAYBACK_PLAYING,
                              .active_item_index = 1};
    player_snapshot_t right = left;
    assert(player_snapshot_equal(&left, &right));
    right.bitrate_kbps = 128;
    assert(!player_snapshot_equal(&left, &right));
    right = left;
    right.sample_rate_hz = 44100;
    assert(!player_snapshot_equal(&left, &right));
}

static void test_rssi_refresh_is_limited_to_once_per_second(void)
{
    assert(player_rssi_refresh_due(false, 0, 5));
    assert(!player_rssi_refresh_due(true, 100, 1099));
    assert(player_rssi_refresh_due(true, 100, 1100));
    assert(!player_rssi_refresh_due(true, UINT32_MAX - 499, 499));
    assert(player_rssi_refresh_due(true, UINT32_MAX - 499, 500));
}

static void test_usb_source_requires_a_mounted_drive(void)
{
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_INTERNET_RADIO,
                               .active_source = AUDIO_SOURCE_NONE};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                .source = AUDIO_SOURCE_USB};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);

    state.capabilities |= PLAYER_CAP_USB;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_SELECT_SOURCE);
}

static void test_usb_reselecting_the_same_entry_still_acts(void)
{
    /* On USB the entry under the cursor may be a directory, and re-entering the
     * directory you are already in has to work; only the radio may treat a
     * repeated selection as a no-op. */
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 2, .item_count = 7};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_ITEM);
}

static void test_track_finished_advances_only_on_usb(void)
{
    player_command_t command = {.kind = PLAYER_COMMAND_TRACK_FINISHED};
    player_snapshot_t usb = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                             .playback_state = PLAYER_PLAYBACK_STOPPED,
                             .item_count = 4};
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_ADVANCE_ITEM);

    /* A radio stream that ends has failed; jumping to another station would
     * hide the failure. */
    player_snapshot_t radio = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_STOPPED,
                               .item_count = 4};
    assert(player_control_decide(&radio, &command) == PLAYER_OPERATION_NONE);

    player_snapshot_t idle = {.wifi_connected = true, .active_source = AUDIO_SOURCE_NONE};
    assert(player_control_decide(&idle, &command) == PLAYER_OPERATION_NONE);
}

/* A .cue track beginning inside the playing file is news only while a file
 * source is still the one playing - posted a moment before the source was
 * changed, it is stale and changes nothing. */
static void test_a_cue_track_moves_the_row_only_on_a_file_source(void)
{
    player_command_t command = {.kind = PLAYER_COMMAND_CUE_TRACK, .item_index = 3};
    player_snapshot_t sd = {.wifi_connected = true, .active_source = AUDIO_SOURCE_SD,
                            .playback_state = PLAYER_PLAYBACK_PLAYING, .item_count = 12};
    assert(player_control_decide(&sd, &command) == PLAYER_OPERATION_CUE_TRACK);
    player_snapshot_t radio = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO};
    assert(player_control_decide(&radio, &command) == PLAYER_OPERATION_NONE);
}

static void test_reveal_needs_files_with_something_playing(void)
{
    /* Opening the browser asks for the playing file's directory. Paused counts
     * as playing here - the track is still the one on screen. */
    player_snapshot_t usb = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                             .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_BROWSE_REVEAL,
                                .source = AUDIO_SOURCE_USB};
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_BROWSE_REVEAL);
    usb.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_BROWSE_REVEAL);

    /* Stopped, or failed: the listing stays where the user left it rather than
     * jumping back to a file the drive is no longer playing. */
    usb.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_NONE);
    usb.playback_state = PLAYER_PLAYBACK_ERROR;
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_NONE);

    /* The station list is flat and has no directory to reveal. */
    player_snapshot_t radio = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    assert(player_control_decide(&radio, &command) == PLAYER_OPERATION_INVALID);
}

static void test_seek_belongs_to_a_file_that_is_running(void)
{
    /* Playing is the state a seek normally arrives in - the file keeps
     * playing while the encoder scrubs it. Paused is accepted too: the file is
     * still open at a position, and the jump waits for the resume. */
    player_snapshot_t usb = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                             .playback_state = PLAYER_PLAYBACK_PAUSED};
    player_command_t command = {.kind = PLAYER_COMMAND_SEEK,
                                .source = AUDIO_SOURCE_USB,
                                .position_seconds = 90U};
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_SEEK);
    usb.playback_state = PLAYER_PLAYBACK_PLAYING;
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_SEEK);

    /* Nothing is decoding, so there is no position to move. Refused rather
     * than treated as a no-op: a seek that silently did nothing would leave
     * the screen showing a place the file never went to. */
    usb.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_INVALID);
    usb.playback_state = PLAYER_PLAYBACK_ERROR;
    assert(player_control_decide(&usb, &command) == PLAYER_OPERATION_INVALID);

    /* A stream has no length and no position - seeking one is meaningless
     * whatever it is doing. */
    player_snapshot_t radio = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    assert(player_control_decide(&radio, &command) == PLAYER_OPERATION_INVALID);

    /* A media server's track is reopened at a byte, which only a playing
     * track has a connection for: paused, the resume owns the byte. */
    player_snapshot_t dlna = {.wifi_connected = true, .active_source = AUDIO_SOURCE_DLNA,
                              .playback_state = PLAYER_PLAYBACK_PLAYING};
    assert(player_control_decide(&dlna, &command) == PLAYER_OPERATION_SEEK);
    dlna.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&dlna, &command) == PLAYER_OPERATION_INVALID);
    dlna.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&dlna, &command) == PLAYER_OPERATION_INVALID);
}

static void test_choosing_the_playing_file_again_does_not_restart_it(void)
{
    /* How the user gets back to the player from the browser: press the row the
     * track is on. Starting it over there loses the position they were at. */
    const char *playing = "/usb0/Album/03 track.mp3";
    assert(player_file_same_file_playing(playing, playing, PLAYER_PLAYBACK_PLAYING));
    assert(player_file_same_file_playing(playing, playing, PLAYER_PLAYBACK_PAUSED));
    /* Still opening counts too - a second press must not restart what has not
     * finished starting. */
    assert(player_file_same_file_playing(playing, playing, PLAYER_PLAYBACK_CONNECTING));

    /* A different file in the same directory is a different file. */
    assert(!player_file_same_file_playing("/usb0/Album/04 track.mp3", playing,
                                         PLAYER_PLAYBACK_PLAYING));
    /* And so is the same name in another directory. */
    assert(!player_file_same_file_playing("/usb0/Other/03 track.mp3", playing,
                                         PLAYER_PLAYBACK_PLAYING));

    /* A failed track has to stay restartable: the path outlives the decoder
     * that gave up on it. */
    assert(!player_file_same_file_playing(playing, playing, PLAYER_PLAYBACK_ERROR));
    assert(!player_file_same_file_playing(playing, playing, PLAYER_PLAYBACK_STOPPED));

    /* Nothing has played yet, so nothing can be the file that is playing. */
    assert(!player_file_same_file_playing(playing, "", PLAYER_PLAYBACK_PLAYING));
    assert(!player_file_same_file_playing(NULL, playing, PLAYER_PLAYBACK_PLAYING));
    assert(!player_file_same_file_playing(playing, NULL, PLAYER_PLAYBACK_PLAYING));
}

static void test_usb_state_maps_to_public_playback_state(void)
{
    assert(player_playback_from_file(FILE_PLAYER_STATE_STOPPED) == PLAYER_PLAYBACK_STOPPED);
    assert(player_playback_from_file(FILE_PLAYER_STATE_STARTING) == PLAYER_PLAYBACK_CONNECTING);
    assert(player_playback_from_file(FILE_PLAYER_STATE_PLAYING) == PLAYER_PLAYBACK_PLAYING);
    assert(player_playback_from_file(FILE_PLAYER_STATE_PAUSED) == PLAYER_PLAYBACK_PAUSED);
    assert(player_playback_from_file(FILE_PLAYER_STATE_ERROR) == PLAYER_PLAYBACK_ERROR);
}

static void test_each_volume_answers_for_itself(void)
{
    /* A mounted drive says nothing about the card slot, and one capability for
     * both would have let the card be selected whenever a stick happened to be
     * plugged in - and refused it whenever one was not. */
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_INTERNET_RADIO | PLAYER_CAP_USB,
                               .active_source = AUDIO_SOURCE_NONE};
    player_command_t card = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                             .source = AUDIO_SOURCE_SD};
    assert(player_control_decide(&state, &card) == PLAYER_OPERATION_INVALID);

    state.capabilities |= PLAYER_CAP_SD;
    assert(player_control_decide(&state, &card) == PLAYER_OPERATION_SELECT_SOURCE);

    // And the other way round: the card slot does not stand in for a drive.
    player_snapshot_t no_drive = {.wifi_connected = true, .capabilities = PLAYER_CAP_SD,
                                  .active_source = AUDIO_SOURCE_NONE};
    player_command_t drive = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                              .source = AUDIO_SOURCE_USB};
    assert(player_control_decide(&no_drive, &drive) == PLAYER_OPERATION_INVALID);
}

static void test_every_file_operation_works_on_the_card_too(void)
{
    /* The browser, track advance and seeking are one implementation for both
     * volumes; these used to name AUDIO_SOURCE_USB and would have silently
     * refused everything on the card. */
    player_snapshot_t card = {.wifi_connected = true, .active_source = AUDIO_SOURCE_SD,
                              .playback_state = PLAYER_PLAYBACK_PLAYING,
                              .active_item_index = 1, .item_count = 5};
    player_command_t up = {.kind = PLAYER_COMMAND_BROWSE_UP};
    assert(player_control_decide(&card, &up) == PLAYER_OPERATION_BROWSE_UP);

    player_command_t reveal = {.kind = PLAYER_COMMAND_BROWSE_REVEAL};
    assert(player_control_decide(&card, &reveal) == PLAYER_OPERATION_BROWSE_REVEAL);

    player_command_t seek = {.kind = PLAYER_COMMAND_SEEK, .position_seconds = 30U};
    assert(player_control_decide(&card, &seek) == PLAYER_OPERATION_SEEK);

    player_snapshot_t ended = {.wifi_connected = true, .active_source = AUDIO_SOURCE_SD,
                               .playback_state = PLAYER_PLAYBACK_STOPPED,
                               .item_count = 5};
    player_command_t finished = {.kind = PLAYER_COMMAND_TRACK_FINISHED};
    assert(player_control_decide(&ended, &finished) == PLAYER_OPERATION_ADVANCE_ITEM);
}

static void test_yandex_needs_a_linked_account(void)
{
    /* The capability is set only while an account is linked, and without one
     * every request would fail identically - so the source is refused here
     * rather than opening a screen that can only show an error. */
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_INTERNET_RADIO | PLAYER_CAP_SD};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                .source = AUDIO_SOURCE_YANDEX};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);

    state.capabilities |= PLAYER_CAP_YANDEX;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_SELECT_SOURCE);
}

static void test_a_yandex_station_starts_and_is_not_restarted(void)
{
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_YANDEX,
                               .active_source = AUDIO_SOURCE_YANDEX,
                               .playback_state = PLAYER_PLAYBACK_STOPPED,
                               .active_item_index = PLAYER_ITEM_NONE,
                               .item_count = 4U};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2U};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_ITEM);

    /* Playing already: picking the same row again is the same no-op it is on
     * the radio, not a restart of the chain. */
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    state.active_item_index = 2U;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_NONE);

    /* And a row that is not in the list is refused rather than clamped. */
    command.item_index = 4U;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

static void test_a_yandex_chain_never_advances_by_itself(void)
{
    /* The end of a track is handled inside the audio path, which opens the
     * next link without telling anyone. If a TRACK_FINISHED ever did arrive
     * here it must not be read as "play the next station". */
    player_snapshot_t state = {.wifi_connected = true, .capabilities = PLAYER_CAP_YANDEX,
                               .active_source = AUDIO_SOURCE_YANDEX,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_TRACK_FINISHED};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_NONE);
}

static void test_the_track_keys_stop_at_the_ends_of_the_catalog(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 1U,
                               .item_count = 3U};
    player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);

    /* At the last station forward does nothing - and does *not* wrap round to
     * the first, which would hide the fact that the list has an end. */
    state.active_item_index = 2U;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NONE);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);

    state.active_item_index = 0U;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_NONE);

    /* Nothing playing: the keys move what is on the air, they do not choose
     * something to put there. */
    state.active_item_index = PLAYER_ITEM_NONE;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NONE);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_NONE);
}

static void test_the_track_keys_leave_the_ends_of_a_directory_to_the_executor(void)
{
    /* A listing holds directories as well as files, and this function cannot
     * see which is which - so both directions come back as work to do, and
     * whether there is a file to move to is settled where the entries are. */
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 0U,
                               .item_count = 1U};
    player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);

    state.active_source = AUDIO_SOURCE_SD;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
}

static void test_the_rotor_has_no_track_keys_of_this_kind(void)
{
    /* It is a station source, but its chain has no previous track and no index
     * in any list: on that source the same two buttons mean the next track and
     * the like mark instead. */
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_YANDEX,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 1U,
                               .item_count = 4U};
    player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_INVALID);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_INVALID);
}

static void test_the_like_mark_belongs_to_a_playing_rotor_track(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_YANDEX,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_TOGGLE_LIKE};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_TOGGLE_LIKE);

    /* Paused counts: the track is still the one being listened to. */
    state.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_TOGGLE_LIKE);

    /* Stopped there is no track to mark ... */
    state.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);

    /* ... and a station or a file is in nobody's library. */
    state.active_source = AUDIO_SOURCE_INTERNET_RADIO;
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
    state.active_source = AUDIO_SOURCE_USB;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

static void test_a_stopped_file_source_can_be_started_again(void)
{
    /* What the play button means once a track has stopped - including the way
     * a directory ends, which is a stop like any other from here.
     *
     * The pure answer was always START_SAVED, for every source. The executor
     * was the half that disagreed: its START_SAVED branch restarted the radio
     * and the rotor and had `else if (!audio_source_is_files(...))` around it,
     * so on a file source the press was accepted and dropped. The end of a
     * directory then left a screen naming a track with every button doing
     * nothing, and the only way out was the list.
     *
     * This test cannot reach the executor - player_control.c is device-only -
     * so it pins the contract the executor has to honour, and the comment
     * above is the other half of the fix. */
    player_command_t toggle = {.kind = PLAYER_COMMAND_TOGGLE};
    const audio_source_t sources[] = {AUDIO_SOURCE_USB, AUDIO_SOURCE_SD};
    for (size_t index = 0U; index < sizeof(sources) / sizeof(sources[0]); ++index) {
        player_snapshot_t state = {.wifi_connected = true, .active_source = sources[index],
                                   .playback_state = PLAYER_PLAYBACK_STOPPED};
        assert(player_control_decide(&state, &toggle) == PLAYER_OPERATION_START_SAVED);
        /* A file that failed to decode is startable too - the same rule the
         * radio follows, and the reason a broken file is not a dead end. */
        state.playback_state = PLAYER_PLAYBACK_ERROR;
        assert(player_control_decide(&state, &toggle) == PLAYER_OPERATION_START_SAVED);
    }
}

static void test_the_track_keys_still_work_at_the_end_of_a_directory(void)
{
    /* The row the last track played from is kept rather than cleared, so the
     * keys have a place in the list to move from. Both are answered here; only
     * the executor knows whether a neighbouring *file* exists, since a listing
     * holds directories too. */
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_USB,
                               .playback_state = PLAYER_PLAYBACK_STOPPED,
                               .active_item_index = 3U, .item_count = 4U};
    player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);

    /* Cleared, they do nothing - which is what browsing away from the playing
     * directory leaves behind, and there is no row there to step from. */
    state.active_item_index = PLAYER_ITEM_NONE;
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_NONE);
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NONE);
}

static void test_the_rejection_answers_to_the_same_conditions(void)
{
    /* Its own command and its own operation, but the same question about
     * whether there is a track to mark at all - so the two are decided
     * together and only the answer differs. */
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_YANDEX,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t command = {.kind = PLAYER_COMMAND_TOGGLE_DISLIKE};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_TOGGLE_DISLIKE);

    state.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_TOGGLE_DISLIKE);

    /* The mark the track already carries changes nothing here: whether this
     * press sets the rejection or takes it off is the executor's to work out,
     * from the state at the moment the queue reaches it rather than the one
     * the button was drawn from. */
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    state.track_likeable = true;
    state.track_disliked = true;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_TOGGLE_DISLIKE);

    state.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    state.active_source = AUDIO_SOURCE_INTERNET_RADIO;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
    state.active_source = AUDIO_SOURCE_SD;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

static void test_snapshot_equality_notices_the_like_mark(void)
{
    /* The web transport sends a section only when the snapshot differs, so a
     * mark that does not register here would never reach the browser. */
    player_snapshot_t left = {.wifi_connected = true, .active_source = AUDIO_SOURCE_YANDEX,
                              .track_likeable = true};
    player_snapshot_t right = left;
    assert(player_snapshot_equal(&left, &right));
    right.track_liked = true;
    assert(!player_snapshot_equal(&left, &right));

    /* And the other mark, which travels the same way and would otherwise
     * change on the device without the browser ever hearing about it. */
    right = left;
    right.track_disliked = true;
    assert(!player_snapshot_equal(&left, &right));
}

/* Without a network there is nothing to stream, and the only thing further
   down the road is a connection attempt that ends in "Connection error" on the
   screen. Refused here rather than only on the two faces, because a page
   loaded while the network was still up keeps its buttons live - a browser
   left open on the player is how this was found. */
static void test_streaming_sources_are_refused_without_a_network(void)
{
    player_command_t select = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                               .source = AUDIO_SOURCE_INTERNET_RADIO};
    player_snapshot_t offline = {.capabilities = PLAYER_CAP_INTERNET_RADIO |
                                                 PLAYER_CAP_YANDEX | PLAYER_CAP_USB,
                                 .active_source = AUDIO_SOURCE_NONE,
                                 .playback_state = PLAYER_PLAYBACK_STOPPED,
                                 .active_item_index = PLAYER_ITEM_NONE,
                                 .item_count = 7};
    assert(player_control_decide(&offline, &select) == PLAYER_OPERATION_INVALID);
    select.source = AUDIO_SOURCE_YANDEX;
    assert(player_control_decide(&offline, &select) == PLAYER_OPERATION_INVALID);
    /* The drive is not on the network and never was. */
    select.source = AUDIO_SOURCE_USB;
    assert(player_control_decide(&offline, &select) == PLAYER_OPERATION_SELECT_SOURCE);

    /* The row on the station list is a stream too, including on the list the
       snapshot describes before any source has been chosen. */
    const player_command_t station = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2};
    assert(player_control_decide(&offline, &station) == PLAYER_OPERATION_INVALID);

    /* And so is the play key, which would otherwise restart the last station
       from a screen that offers nothing else to press. */
    const player_command_t play = {.kind = PLAYER_COMMAND_PLAY};
    const player_command_t toggle = {.kind = PLAYER_COMMAND_TOGGLE};
    player_snapshot_t stopped_radio = {.active_source = AUDIO_SOURCE_INTERNET_RADIO,
                                       .playback_state = PLAYER_PLAYBACK_STOPPED};
    assert(player_control_decide(&stopped_radio, &play) == PLAYER_OPERATION_INVALID);
    assert(player_control_decide(&stopped_radio, &toggle) == PLAYER_OPERATION_INVALID);
    player_snapshot_t paused_rotor = {.active_source = AUDIO_SOURCE_YANDEX,
                                      .playback_state = PLAYER_PLAYBACK_PAUSED};
    assert(player_control_decide(&paused_rotor, &play) == PLAYER_OPERATION_INVALID);
    assert(player_control_decide(&paused_rotor, &toggle) == PLAYER_OPERATION_INVALID);

    /* Stopping is always allowed - that is the way out - and so is pausing
       something that is somehow still going. */
    player_snapshot_t playing_radio = {.active_source = AUDIO_SOURCE_INTERNET_RADIO,
                                       .playback_state = PLAYER_PLAYBACK_PLAYING};
    assert(player_control_decide(&playing_radio, &toggle) == PLAYER_OPERATION_PAUSE);
    const player_command_t stop = {.kind = PLAYER_COMMAND_STOP_SOURCE};
    assert(player_control_decide(&playing_radio, &stop) == PLAYER_OPERATION_STOP);

    /* A file on the drive is none of the network's business. */
    player_snapshot_t paused_files = {.active_source = AUDIO_SOURCE_USB,
                                      .playback_state = PLAYER_PLAYBACK_PAUSED};
    assert(player_control_decide(&paused_files, &play) == PLAYER_OPERATION_RESUME);
}

/* A media server is on the LAN, not on the internet - but it is still reached
   over the network, and the whole source is a search followed by HTTP. Without
   a join there is nothing to find and nothing to stream, so it is refused the
   way the radio is rather than opened onto an empty list the user cannot act
   on. */
static void test_dlna_needs_the_network(void)
{
    player_snapshot_t state = {.wifi_connected = true,
                               .capabilities = PLAYER_CAP_INTERNET_RADIO | PLAYER_CAP_DLNA,
                               .active_source = AUDIO_SOURCE_NONE,
                               .playback_state = PLAYER_PLAYBACK_STOPPED};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                .source = AUDIO_SOURCE_DLNA};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_SELECT_SOURCE);

    /* No join: refused, like the radio and the rotor. */
    state.wifi_connected = false;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);

    /* A build without DLNA at all. Not the same statement as "no server
       answered": that one is discovered by searching, which is what selecting
       the source does, and it comes back as a line on the browser screen. */
    state.wifi_connected = true;
    state.capabilities = PLAYER_CAP_INTERNET_RADIO;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);

    /* And the capability is its own: a linked Yandex account is not a media
       server on the LAN. */
    state.capabilities = PLAYER_CAP_INTERNET_RADIO | PLAYER_CAP_YANDEX;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

/* A media server is a tree, so the browser needs the same way out of it that a
   folder has. Only the sources that have somewhere above them get it: a flat
   list of stations has no "up", and offering one there would put a row on the
   screen that does nothing. */
static void test_browsing_up_works_on_a_server_and_not_on_a_station_list(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_DLNA,
                               .playback_state = PLAYER_PLAYBACK_STOPPED};
    player_command_t command = {.kind = PLAYER_COMMAND_BROWSE_UP};
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_BROWSE_UP);

    /* Still the volumes' answer, unchanged. */
    state.active_source = AUDIO_SOURCE_USB;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_BROWSE_UP);
    state.active_source = AUDIO_SOURCE_SD;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_BROWSE_UP);

    state.active_source = AUDIO_SOURCE_INTERNET_RADIO;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
    state.active_source = AUDIO_SOURCE_YANDEX;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

/* A row on a media server means what a row in a directory means: it opens or
   it plays, and which one is the row's business, not this function's. So the
   press has to reach the executor - including a press on the row the cursor is
   already on, because re-entering a container is navigation and not a repeat
   of what is already playing. */
static void test_a_row_on_a_server_always_reaches_the_executor(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_DLNA,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 2U, .item_count = 8U};
    player_command_t command = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 2U};
    /* The same row, while something from it is playing: a station list would
       call this a no-op, and a tree must not. */
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_ITEM);

    command.item_index = 5U;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_START_ITEM);

    /* Past the end of the listing is nothing to select. */
    command.item_index = 8U;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);

    /* And the tracks come over the network, so with no join there is nothing
       to fetch - refused like a station rather than attempted like a file. */
    command.item_index = 1U;
    state.wifi_connected = false;
    assert(player_control_decide(&state, &command) == PLAYER_OPERATION_INVALID);
}

/* The track keys on a media server work the way they do on a drive: they step
   to the neighbouring *track*, and which row that is cannot be decided here -
   the listing holds containers, and rows this build has no decoder for, and
   this function sees neither. It used to answer INVALID, so both keys were
   dead on the source. */
static void test_the_track_keys_step_through_a_server_listing(void)
{
    player_snapshot_t state = {.wifi_connected = true, .active_source = AUDIO_SOURCE_DLNA,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = 3U, .item_count = 15U};
    player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);

    /* The ends are the executor's to refuse, exactly as on a volume: the row
       above the first track may be a container rather than the top of the
       list. */
    state.active_item_index = 0U;
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);
    state.active_item_index = 14U;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);

    /* With nothing playing there is no place in the listing to step from. */
    state.active_item_index = PLAYER_ITEM_NONE;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NONE);
}

/* Pulling a drive out must not take somebody else's picture with it.
 *
 * The fault was one unconditional call: the removal handler cleared the cover
 * whatever was playing, so a stick pulled while the radio, Yandex Music or a
 * media server was on the air wiped the icon those had put on the screen. */
static void test_only_a_volume_loses_its_cover_when_a_drive_goes(void)
{
    assert(player_media_removal_clears_cover(AUDIO_SOURCE_USB));
    assert(player_media_removal_clears_cover(AUDIO_SOURCE_SD));

    assert(!player_media_removal_clears_cover(AUDIO_SOURCE_INTERNET_RADIO));
    assert(!player_media_removal_clears_cover(AUDIO_SOURCE_YANDEX));
    assert(!player_media_removal_clears_cover(AUDIO_SOURCE_DLNA));
    assert(!player_media_removal_clears_cover(AUDIO_SOURCE_NONE));
    assert(!player_media_removal_clears_cover(AUDIO_SOURCE_FM));
    assert(!player_media_removal_clears_cover(AUDIO_SOURCE_BLUETOOTH));
}

static void test_a_change_of_station_swells_and_a_track_does_not(void)
{
    assert(player_operation_swells(PLAYER_OPERATION_SELECT_SOURCE, AUDIO_SOURCE_USB));
    assert(player_operation_swells(PLAYER_OPERATION_START_SAVED, AUDIO_SOURCE_NONE));
    assert(player_operation_swells(PLAYER_OPERATION_TEST_STREAM, AUDIO_SOURCE_INTERNET_RADIO));
    assert(player_operation_swells(PLAYER_OPERATION_START_ITEM, AUDIO_SOURCE_INTERNET_RADIO));
    assert(player_operation_swells(PLAYER_OPERATION_NEXT_ITEM, AUDIO_SOURCE_INTERNET_RADIO));
    assert(player_operation_swells(PLAYER_OPERATION_PREVIOUS_ITEM, AUDIO_SOURCE_INTERNET_RADIO));
    assert(player_operation_swells(PLAYER_OPERATION_START_ITEM, AUDIO_SOURCE_YANDEX));

    // Tracks: a file's, a media server's, a wave's.
    assert(!player_operation_swells(PLAYER_OPERATION_START_ITEM, AUDIO_SOURCE_USB));
    assert(!player_operation_swells(PLAYER_OPERATION_NEXT_ITEM, AUDIO_SOURCE_SD));
    assert(!player_operation_swells(PLAYER_OPERATION_START_ITEM, AUDIO_SOURCE_DLNA));
    assert(!player_operation_swells(PLAYER_OPERATION_NEXT_TRACK, AUDIO_SOURCE_YANDEX));
    assert(!player_operation_swells(PLAYER_OPERATION_ADVANCE_ITEM, AUDIO_SOURCE_USB));
    // Sound that runs on without the output starting again.
    assert(!player_operation_swells(PLAYER_OPERATION_START_ITEM, AUDIO_SOURCE_FM));
    assert(!player_operation_swells(PLAYER_OPERATION_NEXT_ITEM, AUDIO_SOURCE_BLUETOOTH));
    assert(!player_operation_swells(PLAYER_OPERATION_RESUME, AUDIO_SOURCE_INTERNET_RADIO));
    assert(!player_operation_swells(PLAYER_OPERATION_PAUSE, AUDIO_SOURCE_INTERNET_RADIO));
}

static void test_the_phone_is_a_source_only_while_the_module_answers(void)
{
    /* The capability is the module's heartbeat: a board built for one that
     * is unplugged offers nothing, and no network is needed either way. */
    player_snapshot_t state = {.wifi_connected = false, .capabilities = PLAYER_CAP_INTERNET_RADIO};
    const player_command_t select = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                     .source = AUDIO_SOURCE_BLUETOOTH};
    assert(player_control_decide(&state, &select) == PLAYER_OPERATION_INVALID);
    state.capabilities |= PLAYER_CAP_BLUETOOTH;
    assert(player_control_decide(&state, &select) == PLAYER_OPERATION_SELECT_SOURCE);
}

static void test_the_phones_queue_takes_both_keys_and_the_skip(void)
{
    /* No list on this side, so the keys are not bounded by an index: they
     * go to the phone whenever a track is on, paused included, and do
     * nothing with no phone playing. The skip key the rotor has works here
     * too - a queue is a chain. */
    player_snapshot_t state = {.active_source = AUDIO_SOURCE_BLUETOOTH,
                               .playback_state = PLAYER_PLAYBACK_PLAYING,
                               .active_item_index = PLAYER_ITEM_NONE};
    const player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    const player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    const player_command_t skip = {.kind = PLAYER_COMMAND_NEXT_TRACK};
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);
    assert(player_control_decide(&state, &skip) == PLAYER_OPERATION_NEXT_TRACK);
    state.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    state.playback_state = PLAYER_PLAYBACK_STOPPED;
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NONE);
    assert(player_control_decide(&state, &skip) == PLAYER_OPERATION_INVALID);
    /* And a stopped phone source still starts on play - that is the pairing
     * window, or the phone's own play, which the executor decides. */
    const player_command_t play = {.kind = PLAYER_COMMAND_PLAY};
    assert(player_control_decide(&state, &play) == PLAYER_OPERATION_START_SAVED);
}

static void test_the_tuner_is_a_source_while_it_answers_and_seeks_on_the_keys(void)
{
    player_snapshot_t state = {.wifi_connected = false, .capabilities = PLAYER_CAP_INTERNET_RADIO};
    const player_command_t select = {.kind = PLAYER_COMMAND_SELECT_SOURCE,
                                     .source = AUDIO_SOURCE_FM};
    assert(player_control_decide(&state, &select) == PLAYER_OPERATION_INVALID);
    // No network needed: the air is not the Wi-Fi.
    state.capabilities |= PLAYER_CAP_FM;
    assert(player_control_decide(&state, &select) == PLAYER_OPERATION_SELECT_SOURCE);

    state.active_source = AUDIO_SOURCE_FM;
    state.active_item_index = PLAYER_ITEM_NONE;
    state.playback_state = PLAYER_PLAYBACK_STOPPED;
    const player_command_t play = {.kind = PLAYER_COMMAND_PLAY};
    const player_command_t toggle = {.kind = PLAYER_COMMAND_TOGGLE};
    const player_command_t next = {.kind = PLAYER_COMMAND_NEXT_ITEM};
    const player_command_t previous = {.kind = PLAYER_COMMAND_PREVIOUS_ITEM};
    assert(player_control_decide(&state, &play) == PLAYER_OPERATION_START_SAVED);
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NONE);
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    assert(player_control_decide(&state, &toggle) == PLAYER_OPERATION_PAUSE);
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    assert(player_control_decide(&state, &previous) == PLAYER_OPERATION_PREVIOUS_ITEM);
    state.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&state, &toggle) == PLAYER_OPERATION_RESUME);
    assert(player_control_decide(&state, &next) == PLAYER_OPERATION_NEXT_ITEM);
    // The rotor's skip is not a seek.
    const player_command_t skip = {.kind = PLAYER_COMMAND_NEXT_TRACK};
    assert(player_control_decide(&state, &skip) == PLAYER_OPERATION_INVALID);
}

static void test_the_paused_station_chosen_again_plays(void)
{
    player_snapshot_t state = {.wifi_connected = true,
                               .active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PAUSED, .item_count = 3U,
                               .active_item_index = 1U};
    const player_command_t row = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 1U};
    // The alarm's station, left paused by the sleep timer: it has to ring.
    assert(player_control_decide(&state, &row) == PLAYER_OPERATION_START_ITEM);
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    assert(player_control_decide(&state, &row) == PLAYER_OPERATION_NONE);
}

static void test_a_preset_is_chosen_without_a_network(void)
{
    player_snapshot_t state = {.wifi_connected = false, .active_source = AUDIO_SOURCE_FM,
                               .playback_state = PLAYER_PLAYBACK_PAUSED, .item_count = 3U,
                               .active_item_index = 1U};
    player_command_t row = {.kind = PLAYER_COMMAND_SELECT_ITEM, .item_index = 1U};
    // The same preset again, paused: it has to be heard, so it is not a no-op.
    assert(player_control_decide(&state, &row) == PLAYER_OPERATION_START_ITEM);
    row.item_index = 2U;
    assert(player_control_decide(&state, &row) == PLAYER_OPERATION_START_ITEM);
    row.item_index = 3U;
    assert(player_control_decide(&state, &row) == PLAYER_OPERATION_INVALID);
}

static void test_tuning_by_hand_is_the_tuners_alone(void)
{
    player_snapshot_t state = {.active_source = AUDIO_SOURCE_FM,
                               .playback_state = PLAYER_PLAYBACK_PAUSED};
    player_command_t tune = {.kind = PLAYER_COMMAND_FM_TUNE, .frequency_khz = 101300U};
    assert(player_control_decide(&state, &tune) == PLAYER_OPERATION_FM_TUNE);
    tune.frequency_khz = 76000U;
    assert(player_control_decide(&state, &tune) == PLAYER_OPERATION_INVALID);
    tune.frequency_khz = 108100U;
    assert(player_control_decide(&state, &tune) == PLAYER_OPERATION_INVALID);
    const player_command_t up = {.kind = PLAYER_COMMAND_FM_SEEK_UP};
    const player_command_t down = {.kind = PLAYER_COMMAND_FM_SEEK_DOWN};
    assert(player_control_decide(&state, &up) == PLAYER_OPERATION_FM_SEEK_UP);
    assert(player_control_decide(&state, &down) == PLAYER_OPERATION_FM_SEEK_DOWN);
    state.active_source = AUDIO_SOURCE_INTERNET_RADIO;
    tune.frequency_khz = 101300U;
    assert(player_control_decide(&state, &tune) == PLAYER_OPERATION_INVALID);
    assert(player_control_decide(&state, &up) == PLAYER_OPERATION_INVALID);
}

static void test_a_preset_is_added_on_the_tuner_alone(void)
{
    player_snapshot_t state = {.active_source = AUDIO_SOURCE_FM,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    player_command_t add = {.kind = PLAYER_COMMAND_FM_PRESET_ADD, .frequency_khz = 101300U};
    assert(player_control_decide(&state, &add) == PLAYER_OPERATION_FM_PRESET_ADD);
    add.frequency_khz = 86900U;
    assert(player_control_decide(&state, &add) == PLAYER_OPERATION_INVALID);
    add.frequency_khz = 101300U;
    state.active_source = AUDIO_SOURCE_INTERNET_RADIO;
    assert(player_control_decide(&state, &add) == PLAYER_OPERATION_INVALID);
}

static void test_a_nudge_is_a_stations_alone(void)
{
    player_snapshot_t state = {.active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_RECONNECTING};
    player_command_t nudge = {.kind = PLAYER_COMMAND_LEVEL_NUDGE, .level_nudge_db = -6};
    assert(player_control_decide(&state, &nudge) == PLAYER_OPERATION_LEVEL_NUDGE);
    nudge.level_nudge_db = AUDIO_LEVEL_NUDGE_LIMIT_DB + 1;
    assert(player_control_decide(&state, &nudge) == PLAYER_OPERATION_INVALID);
    nudge.level_nudge_db = 2;
    state.active_source = AUDIO_SOURCE_YANDEX;
    assert(player_control_decide(&state, &nudge) == PLAYER_OPERATION_INVALID);
    state.active_source = AUDIO_SOURCE_USB;
    assert(player_control_decide(&state, &nudge) == PLAYER_OPERATION_INVALID);
}

static void test_listening_is_for_a_station_the_tuner_or_a_file_playing(void)
{
    player_snapshot_t state = {.active_source = AUDIO_SOURCE_INTERNET_RADIO,
                               .playback_state = PLAYER_PLAYBACK_PLAYING};
    const player_command_t listen = {.kind = PLAYER_COMMAND_LISTEN};
    assert(player_control_decide(&state, &listen) == PLAYER_OPERATION_LISTEN);
    state.playback_state = PLAYER_PLAYBACK_PAUSED;
    assert(player_control_decide(&state, &listen) == PLAYER_OPERATION_NONE);
    state.playback_state = PLAYER_PLAYBACK_PLAYING;
    state.active_source = AUDIO_SOURCE_YANDEX;
    assert(player_control_decide(&state, &listen) == PLAYER_OPERATION_NONE);
    state.active_source = AUDIO_SOURCE_FM;
    assert(player_control_decide(&state, &listen) == PLAYER_OPERATION_LISTEN);
    state.active_source = AUDIO_SOURCE_USB;
    assert(player_control_decide(&state, &listen) == PLAYER_OPERATION_LISTEN);
    state.active_source = AUDIO_SOURCE_SD;
    assert(player_control_decide(&state, &listen) == PLAYER_OPERATION_LISTEN);
}

static void test_a_frequency_reads_with_one_decimal(void)
{
    char text[12];
    player_fm_frequency_text(101200U, text, sizeof(text));
    assert(strcmp(text, "101.2") == 0);
    player_fm_frequency_text(87500U, text, sizeof(text));
    assert(strcmp(text, "87.5") == 0);
    player_fm_frequency_text(108000U, text, sizeof(text));
    assert(strcmp(text, "108.0") == 0);
    // A 50 kHz step rounds to the nearest tenth.
    player_fm_frequency_text(99950U, text, sizeof(text));
    assert(strcmp(text, "100.0") == 0);
}

static void test_a_list_row_leads_with_the_frequency(void)
{
    char text[64];
    player_fm_list_label(88300U, "Radio One", text, sizeof(text));
    assert(strcmp(text, "88.3 Radio One") == 0);
    player_fm_list_label(106200U, "", text, sizeof(text));
    assert(strcmp(text, "106.2") == 0);
    player_fm_list_label(87900U, NULL, text, sizeof(text));
    assert(strcmp(text, "87.9") == 0);
    // Cut to the room there is, never past it.
    player_fm_list_label(88300U, "Radio One", text, 7U);
    assert(strcmp(text, "88.3 R") == 0);
}

static void test_a_preset_takes_the_name_that_holds_still(void)
{
    player_fm_name_watch_t watch = {0};
    char name[32] = "";
    // Held for the whole of the hold, and then once.
    assert(!player_fm_name_watch_step(&watch, "RADIO 7", 104700U, true, 1000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "RADIO 7", 104700U, true, 1000U + PLAYER_FM_NAME_HOLD_MS - 1U,
                                      name, sizeof(name)));
    assert(player_fm_name_watch_step(&watch, "RADIO 7", 104700U, true, 1000U + PLAYER_FM_NAME_HOLD_MS, name,
                                     sizeof(name)));
    assert(strcmp(name, "RADIO 7") == 0);
    // Taken: the next look starts over rather than answering again.
    assert(!player_fm_name_watch_step(&watch, "RADIO 7", 104700U, true, 9000U, name, sizeof(name)));

    // A station that rotates its messages is not caught on one of them.
    assert(!player_fm_name_watch_step(&watch, "ZVEZDA", 95600U, true, 20000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "ZVEZDA", 95600U, true, 23000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "WEATHER", 95600U, true, 24000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "WEATHER", 95600U, true, 27999U, name, sizeof(name)));
    assert(player_fm_name_watch_step(&watch, "WEATHER", 95600U, true, 28000U, name, sizeof(name)));

    // Not on a preset with a name, nor before the station's code is clean: the
    // clock does not run, and a name that arrives later is held from then.
    assert(!player_fm_name_watch_step(&watch, "KULTURA", 91600U, false, 30000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "KULTURA", 91600U, true, 36000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "KULTURA", 91600U, true, 36000U + PLAYER_FM_NAME_HOLD_MS - 1U,
                                      name, sizeof(name)));
    // Nothing sent, or only the frequency repeated, is no name.
    assert(!player_fm_name_watch_step(&watch, "", 91600U, true, 50000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "*95.6FM*", 95600U, true, 60000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(&watch, "*95.6FM*", 95600U, true, 90000U, name, sizeof(name)));
    assert(!player_fm_name_watch_step(NULL, "A", 1U, true, 0U, name, sizeof(name)));
}

static void test_the_signal_is_a_scale_that_does_not_flicker(void)
{
    assert(player_fm_signal_bars(0U, -1) == 0);
    assert(player_fm_signal_bars(17U, -1) == 0);
    assert(player_fm_signal_bars(18U, -1) == 1);
    assert(player_fm_signal_bars(56U, -1) == 4);
    assert(player_fm_signal_bars(127U, -1) == 5);
    // On the boundary between 3 and 4 (48): a reading either side of it
    // does not move the scale until it is 3 clear.
    assert(player_fm_signal_bars(49U, 3) == 3);
    assert(player_fm_signal_bars(50U, 3) == 3);
    assert(player_fm_signal_bars(51U, 3) == 4);
    assert(player_fm_signal_bars(47U, 4) == 4);
    assert(player_fm_signal_bars(46U, 4) == 4);
    assert(player_fm_signal_bars(45U, 4) == 3);
    // A real change goes straight through.
    assert(player_fm_signal_bars(10U, 4) == 0);
    assert(player_fm_signal_bars(60U, 1) == 5);
}

static void test_a_name_that_is_only_the_frequency(void)
{
    assert(player_fm_name_is_frequency("*95.6FM*", 95600U));
    assert(player_fm_name_is_frequency("105.0 FM", 105000U));
    assert(player_fm_name_is_frequency("FM 88,3", 88300U));
    assert(!player_fm_name_is_frequency("*ZVEZDA*", 95600U));
    assert(!player_fm_name_is_frequency("RADIO 1", 95600U));
    assert(!player_fm_name_is_frequency("95.6FM", 101200U));
    assert(!player_fm_name_is_frequency("", 95600U));
    assert(!player_fm_name_is_frequency(NULL, 95600U));
}

static void test_fm_through_the_adc_is_doubled_and_clipped(void)
{
    int16_t samples[] = {0, 1, -1, 11000, -11000, 16383, 16384, -16384, -16385, INT16_MAX, INT16_MIN};
    // The level at 0 dB: the ADC's doubling alone, as before there was a level.
    assert(player_fm_gain_q12(0, true) == 8192);
    player_fm_apply_gain(samples, sizeof(samples) / sizeof(samples[0]), player_fm_gain_q12(0, true));
    const int16_t want[] = {0, 2, -2, 22000, -22000, 32766, INT16_MAX, INT16_MIN, INT16_MIN, INT16_MAX, INT16_MIN};
    assert(memcmp(samples, want, sizeof(want)) == 0);
    player_fm_apply_gain(NULL, 4U, 8192);
}

/* The listener's level: a decibel a step, clamped to its range, and 0 dB on
 * the tuner's own I2S leaves the samples alone. */
static void test_fm_level_steps_a_decibel_and_clamps(void)
{
    assert(player_fm_gain_q12(0, false) == 4096);
    assert(player_fm_gain_q12(6, false) == 8173);
    assert(player_fm_gain_q12(-6, false) == 2053);
    assert(player_fm_gain_q12(12, false) == 16306);
    assert(player_fm_gain_q12(12, true) == 32612);
    assert(player_fm_gain_q12(40, false) == player_fm_gain_q12(PLAYER_FM_GAIN_DB_MAX, false));
    assert(player_fm_gain_q12(-40, false) == player_fm_gain_q12(PLAYER_FM_GAIN_DB_MIN, false));
    for (int db = PLAYER_FM_GAIN_DB_MIN; db < PLAYER_FM_GAIN_DB_MAX; ++db) {
        assert(player_fm_gain_q12(db, false) < player_fm_gain_q12(db + 1, false));
    }

    int16_t samples[] = {0, 1000, -1000, INT16_MAX, INT16_MIN};
    int16_t same[sizeof(samples) / sizeof(samples[0])];
    memcpy(same, samples, sizeof(samples));
    player_fm_apply_gain(samples, 5U, player_fm_gain_q12(0, false));
    assert(memcmp(samples, same, sizeof(same)) == 0);
    player_fm_apply_gain(samples, 5U, player_fm_gain_q12(-6, false));
    const int16_t half[] = {0, 501, -501, 16423, -16424};
    assert(memcmp(samples, half, sizeof(half)) == 0);
    int16_t loud[] = {3000, -3000, 9000, -9000};
    player_fm_apply_gain(loud, 4U, player_fm_gain_q12(12, false));
    const int16_t want_loud[] = {11943, -11943, INT16_MAX, INT16_MIN};
    assert(memcmp(loud, want_loud, sizeof(want_loud)) == 0);
}

static void test_a_station_on_the_next_channel_is_the_same_one(void)
{
    // The first stop, and one further up than the next channel, are new.
    assert(player_fm_scan_merge(0U, 0U, 88300U, 40U) == PLAYER_FM_SCAN_NEW);
    assert(player_fm_scan_merge(88300U, 40U, 89500U, 30U) == PLAYER_FM_SCAN_NEW);
    assert(player_fm_scan_merge(104700U, 40U, 105000U, 50U) == PLAYER_FM_SCAN_NEW);
    // One channel up: the stronger of the two is kept.
    assert(player_fm_scan_merge(93900U, 30U, 94000U, 45U) == PLAYER_FM_SCAN_REPLACE);
    assert(player_fm_scan_merge(104100U, 45U, 104200U, 30U) == PLAYER_FM_SCAN_DROP);
    assert(player_fm_scan_merge(104100U, 45U, 104200U, 45U) == PLAYER_FM_SCAN_DROP);
}

static void test_snapshot_equality_notices_the_frequency(void)
{
    player_snapshot_t left = {.active_source = AUDIO_SOURCE_FM, .fm_khz = 101200U};
    player_snapshot_t right = left;
    assert(player_snapshot_equal(&left, &right));
    right.fm_khz = 101300U;
    assert(!player_snapshot_equal(&left, &right));
}

int main(void)
{
    test_a_change_of_station_swells_and_a_track_does_not();
    test_the_tuner_is_a_source_while_it_answers_and_seeks_on_the_keys();
    test_a_frequency_reads_with_one_decimal();
    test_a_list_row_leads_with_the_frequency();
    test_a_preset_takes_the_name_that_holds_still();
    test_tuning_by_hand_is_the_tuners_alone();
    test_a_preset_is_added_on_the_tuner_alone();
    test_a_nudge_is_a_stations_alone();
    test_listening_is_for_a_station_the_tuner_or_a_file_playing();
    test_the_paused_station_chosen_again_plays();
    test_a_preset_is_chosen_without_a_network();
    test_snapshot_equality_notices_the_frequency();
    test_the_signal_is_a_scale_that_does_not_flicker();
    test_a_name_that_is_only_the_frequency();
    test_fm_through_the_adc_is_doubled_and_clipped();
    test_fm_level_steps_a_decibel_and_clamps();
    test_a_station_on_the_next_channel_is_the_same_one();
    test_the_phone_is_a_source_only_while_the_module_answers();
    test_the_phones_queue_takes_both_keys_and_the_skip();
    test_the_track_keys_stop_at_the_ends_of_the_catalog();
    test_the_track_keys_leave_the_ends_of_a_directory_to_the_executor();
    test_the_rotor_has_no_track_keys_of_this_kind();
    test_the_like_mark_belongs_to_a_playing_rotor_track();
    test_a_stopped_file_source_can_be_started_again();
    test_the_track_keys_still_work_at_the_end_of_a_directory();
    test_the_rejection_answers_to_the_same_conditions();
    test_snapshot_equality_notices_the_like_mark();
    test_each_volume_answers_for_itself();
    test_every_file_operation_works_on_the_card_too();
    test_yandex_needs_a_linked_account();
    test_dlna_needs_the_network();
    test_browsing_up_works_on_a_server_and_not_on_a_station_list();
    test_a_row_on_a_server_always_reaches_the_executor();
    test_the_track_keys_step_through_a_server_listing();
    test_a_yandex_station_starts_and_is_not_restarted();
    test_a_yandex_chain_never_advances_by_itself();
    test_toggle_maps_playing_to_pause();
    test_toggle_stops_a_station_being_reconnected();
    test_usb_source_requires_a_mounted_drive();
    test_usb_reselecting_the_same_entry_still_acts();
    test_track_finished_advances_only_on_usb();
    test_a_cue_track_moves_the_row_only_on_a_file_source();
    test_reveal_needs_files_with_something_playing();
    test_seek_belongs_to_a_file_that_is_running();
    test_choosing_the_playing_file_again_does_not_restart_it();
    test_usb_state_maps_to_public_playback_state();
    test_active_station_is_not_restarted();
    test_failed_active_station_can_be_retried();
    test_toggle_starts_the_saved_station_without_a_selected_source();
    test_station_starts_without_a_selected_source();
    test_station_index_past_the_catalog_is_refused_without_a_source();
    test_a_stream_test_is_always_accepted();
    test_healthy_active_source_reselect_is_noop();
    test_failed_active_source_can_be_reselected();
    test_unavailable_source_is_rejected();
    test_radio_state_maps_to_public_playback_state();
    test_snapshot_equality_detects_bitrate_change();
    test_rssi_refresh_is_limited_to_once_per_second();
    test_streaming_sources_are_refused_without_a_network();
    test_only_a_volume_loses_its_cover_when_a_drive_goes();
    puts("player_control_logic tests passed");
    return 0;
}
