#include <assert.h>
#include <stdio.h>

#include "internet_radio_state.h"

static void test_start_pause_resume_stop(void)
{
    internet_radio_state_t state = INTERNET_RADIO_STATE_STOPPED;

    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_START));
    assert(state == INTERNET_RADIO_STATE_CONNECTING);
    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_PLAYER_RUNNING));
    assert(state == INTERNET_RADIO_STATE_PLAYING);
    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_PAUSE));
    assert(state == INTERNET_RADIO_STATE_PAUSED);
    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_RESUME));
    assert(state == INTERNET_RADIO_STATE_PLAYING);
    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_STOP));
    assert(state == INTERNET_RADIO_STATE_STOPPED);
}

static void test_error_and_reconnect_paths(void)
{
    internet_radio_state_t state = INTERNET_RADIO_STATE_CONNECTING;

    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_FAILURE));
    assert(state == INTERNET_RADIO_STATE_RECONNECTING);
    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_RETRY));
    assert(state == INTERNET_RADIO_STATE_CONNECTING);
    assert(internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_FATAL));
    assert(state == INTERNET_RADIO_STATE_ERROR);
    assert(!internet_radio_state_apply(&state, INTERNET_RADIO_EVENT_RESUME));
}

static void test_audio_output_gate_follows_state(void)
{
    assert(!internet_radio_state_output_enabled(INTERNET_RADIO_STATE_STOPPED));
    assert(!internet_radio_state_output_enabled(INTERNET_RADIO_STATE_CONNECTING));
    assert(internet_radio_state_output_enabled(INTERNET_RADIO_STATE_PLAYING));
    assert(!internet_radio_state_output_enabled(INTERNET_RADIO_STATE_PAUSED));
    assert(!internet_radio_state_output_enabled(INTERNET_RADIO_STATE_RECONNECTING));
    assert(!internet_radio_state_output_enabled(INTERNET_RADIO_STATE_ERROR));
}

static void test_first_pcm_starts_output_once(void)
{
    bool output_started = false;

    assert(internet_radio_output_start_once(&output_started));
    assert(output_started);
    assert(!internet_radio_output_start_once(&output_started));
    assert(!internet_radio_output_start_once(NULL));
}

static void test_running_output_restarts_when_decoder_sample_rate_changes(void)
{
    assert(internet_radio_output_needs_restart(22050U, 44100U, true));
    assert(!internet_radio_output_needs_restart(44100U, 44100U, true));
    assert(!internet_radio_output_needs_restart(22050U, 44100U, false));
    assert(!internet_radio_output_needs_restart(0U, 44100U, true));
}

static void test_a_lone_block_at_another_rate_does_not_restart_the_output(void)
{
    internet_radio_rate_guard_t guard = {0};

    // The user's log: one 32 kHz block after a splice, then the station's 44.1 again.
    assert(internet_radio_rate_settled(&guard, 44100U, 44100U));
    assert(!internet_radio_rate_settled(&guard, 44100U, 32000U));
    assert(internet_radio_rate_settled(&guard, 44100U, 44100U));
    assert(!internet_radio_rate_settled(&guard, 44100U, 32000U));
    // A real change is taken on its second block.
    assert(!internet_radio_rate_settled(&guard, 44100U, 48000U));
    assert(internet_radio_rate_settled(&guard, 44100U, 48000U));
    // Two different strays in a row are not one change.
    assert(!internet_radio_rate_settled(&guard, 48000U, 32000U));
    assert(!internet_radio_rate_settled(&guard, 48000U, 22050U));
    // Nothing playing yet: the first rate is the rate.
    internet_radio_rate_guard_t fresh = {0};
    assert(internet_radio_rate_settled(&fresh, 0U, 32000U));
}

static void test_http_read_results_are_classified(void)
{
    const int try_again = -1234;

    assert(internet_radio_read_classify(128, try_again) == INTERNET_RADIO_READ_DATA);
    assert(internet_radio_read_classify(try_again, try_again) == INTERNET_RADIO_READ_RETRY);
    assert(internet_radio_read_classify(0, try_again) == INTERNET_RADIO_READ_CLOSED);
    assert(internet_radio_read_classify(-1, try_again) == INTERNET_RADIO_READ_ERROR);
}

static void test_full_input_buffer_is_fatal_only_when_decoder_needs_more_data(void)
{
    assert(internet_radio_input_buffer_stalled(true, 16384U, 16384U));
    assert(!internet_radio_input_buffer_stalled(false, 16384U, 16384U));
    assert(!internet_radio_input_buffer_stalled(true, 8192U, 16384U));
}

static void test_a_decoder_that_eats_input_without_producing_is_a_stall(void)
{
    /* The failure this exists for: a station whose intro is spliced onto the
     * live stream leaves the MP3 bit reservoir broken across the join, so every
     * following frame is rejected. The decoder keeps consuming a frame per call
     * and emitting nothing, which reads as healthy from the buffer's point of
     * view and sounds like permanent silence. */
    assert(internet_radio_decode_stalled(2000U, 65536U, 2000U));
    assert(internet_radio_decode_stalled(5000U, 208U, 2000U));

    /* Below the limit is just a decoder between frames. */
    assert(!internet_radio_decode_stalled(1999U, 65536U, 2000U));

    /* Nothing to decode is ordinary starvation, counted elsewhere; calling it a
     * decoder stall would blame the decoder for a slow network. */
    assert(!internet_radio_decode_stalled(60000U, 0U, 2000U));

    /* A zero limit turns the check off rather than firing on every pass. */
    assert(!internet_radio_decode_stalled(60000U, 65536U, 0U));
}

static void test_the_stall_limit_leaves_room_for_a_decoder_still_finding_a_frame(void)
{
    /* The two measured regimes, 2026-09-02, eleven stations across MP3, AAC and
     * FLAC: 41 ms was the longest gap during playback, while finding the first
     * frame of a fresh stream took up to 430 ms. */
    assert(internet_radio_decode_stall_limit(true, 400U, 2000U) == 400U);
    assert(internet_radio_decode_stall_limit(false, 400U, 2000U) == 2000U);

    /* Which is the whole point: at 430 ms a decoder that has yet to produce is
     * doing its job, and resetting it there would fire on every station change.
     * The same 430 ms from a decoder that was playing is the fault this
     * watchdog exists for. */
    assert(!internet_radio_decode_stalled(
        430U, 65536U, internet_radio_decode_stall_limit(false, 400U, 2000U)));
    assert(internet_radio_decode_stalled(
        430U, 65536U, internet_radio_decode_stall_limit(true, 400U, 2000U)));

    /* A reset sends the decoder back to hunting, so the long limit covers the
     * second wait too - otherwise a reset that was about to work would be cut
     * short into a reconnect. */
    assert(!internet_radio_decode_stalled(
        1999U, 65536U, internet_radio_decode_stall_limit(false, 400U, 2000U)));

    /* Nothing to decode is still ordinary starvation under either limit. */
    assert(!internet_radio_decode_stalled(
        60000U, 0U, internet_radio_decode_stall_limit(true, 400U, 2000U)));
}

static void test_a_quiet_station_with_seconds_in_hand_is_not_reconnected_yet(void)
{
    // Down to the reserve, or of unknown length: the short limit, as before.
    assert(internet_radio_live_quiet_limit(0U, 1500U, 1000U) == 1500U);
    assert(internet_radio_live_quiet_limit(1000U, 1500U, 1000U) == 1500U);
    /* Four seconds of a CDN's silence with six in hand is its rhythm, not a
     * dead station: waited on while more than the reserve is left. */
    assert(internet_radio_live_quiet_limit(1001U, 1500U, 1000U) == UINT32_MAX);
    assert(internet_radio_live_quiet_limit(6000U, 1500U, 1000U) == UINT32_MAX);
}

/* Which "need more data" means the network and which means "call me again".
 *
 * The distinction is the whole reason a station that opens mid-frame used to
 * take twenty seconds to start: the decoder was walking to the first frame
 * header a byte at a time, and every one of those bytes cost a network round
 * trip. */
static void test_a_resyncing_decoder_is_not_a_starved_one(void)
{
    // Consumed nothing out of a full backlog: it genuinely cannot proceed.
    assert(internet_radio_decoder_starved(0U, 163725U));
    // Walked one byte forward looking for a frame header, with plenty left.
    assert(!internet_radio_decoder_starved(1U, 163724U));
    // A whole bad frame skipped, which is the other shape resync takes.
    assert(!internet_radio_decoder_starved(418U, 1000U));
    /* Consumed everything there was. Progress, but there is nothing left to
     * walk through, so the network is the only place to go. */
    assert(internet_radio_decoder_starved(2048U, 0U));
    assert(internet_radio_decoder_starved(0U, 0U));
}

static void test_the_bitrate_is_what_the_stream_sent(void)
{
    // Ten seconds of a 96 kbps stream at 44.1 kHz: 120000 bytes.
    assert(internet_radio_average_kbps(120000U, 441000U, 44100U) == 96U);
    // Record 1980 as the PC measured it: 11978 bytes a second.
    assert(internet_radio_average_kbps(119780U, 441000U, 44100U) == 96U);
    assert(internet_radio_average_kbps(119300U, 441000U, 44100U) == 95U);
    // A 320 kbps MP3 at 48 kHz, an hour of it, does not overflow.
    assert(internet_radio_average_kbps(144000000ULL, 172800000ULL, 48000U) == 320U);
    // Nothing decoded yet, or no rate: no answer rather than a wrong one.
    assert(internet_radio_average_kbps(4000U, 0U, 44100U) == 0U);
    assert(internet_radio_average_kbps(4000U, 1152U, 0U) == 0U);
}

static void test_a_lost_station_is_tried_ever_more_slowly(void)
{
    // Ten seconds of tries while a backlog plays out.
    uint32_t quick = 0U;
    for (uint32_t attempt = 0U; attempt < 10U; ++attempt) quick += internet_radio_reconnect_delay_ms(attempt);
    assert(quick == 10000U);
    assert(internet_radio_reconnect_delay_ms(10U) == 10000U);
    assert(internet_radio_reconnect_delay_ms(12U) == 30000U);
    assert(internet_radio_reconnect_delay_ms(14U) == 60000U);
    // And never stops: an hour in, still once a minute.
    assert(internet_radio_reconnect_delay_ms(UINT32_MAX) == 60000U);
    for (uint32_t attempt = 1U; attempt < 20U; ++attempt) {
        assert(internet_radio_reconnect_delay_ms(attempt) >=
               internet_radio_reconnect_delay_ms(attempt - 1U));
    }
}

int main(void)
{
    test_start_pause_resume_stop();
    test_error_and_reconnect_paths();
    test_audio_output_gate_follows_state();
    test_first_pcm_starts_output_once();
    test_running_output_restarts_when_decoder_sample_rate_changes();
    test_http_read_results_are_classified();
    test_full_input_buffer_is_fatal_only_when_decoder_needs_more_data();
    test_a_decoder_that_eats_input_without_producing_is_a_stall();
    test_the_stall_limit_leaves_room_for_a_decoder_still_finding_a_frame();
    test_a_quiet_station_with_seconds_in_hand_is_not_reconnected_yet();
    test_a_resyncing_decoder_is_not_a_starved_one();
    test_a_lost_station_is_tried_ever_more_slowly();
    test_a_lone_block_at_another_rate_does_not_restart_the_output();
    test_the_bitrate_is_what_the_stream_sent();
    puts("internet_radio_state tests passed");
    return 0;
}
