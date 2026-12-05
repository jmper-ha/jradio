#include "internet_radio_state.h"

#include <stddef.h>

bool internet_radio_state_apply(internet_radio_state_t *state, internet_radio_event_t event)
{
    if (state == NULL) {
        return false;
    }

    switch (event) {
    case INTERNET_RADIO_EVENT_START:
        if (*state != INTERNET_RADIO_STATE_STOPPED && *state != INTERNET_RADIO_STATE_ERROR) return false;
        *state = INTERNET_RADIO_STATE_CONNECTING;
        return true;
    case INTERNET_RADIO_EVENT_PLAYER_RUNNING:
        if (*state != INTERNET_RADIO_STATE_CONNECTING && *state != INTERNET_RADIO_STATE_RECONNECTING) return false;
        *state = INTERNET_RADIO_STATE_PLAYING;
        return true;
    case INTERNET_RADIO_EVENT_PAUSE:
        if (*state != INTERNET_RADIO_STATE_PLAYING) return false;
        *state = INTERNET_RADIO_STATE_PAUSED;
        return true;
    case INTERNET_RADIO_EVENT_RESUME:
        if (*state != INTERNET_RADIO_STATE_PAUSED) return false;
        *state = INTERNET_RADIO_STATE_PLAYING;
        return true;
    case INTERNET_RADIO_EVENT_STOP:
        *state = INTERNET_RADIO_STATE_STOPPED;
        return true;
    case INTERNET_RADIO_EVENT_FAILURE:
        if (*state == INTERNET_RADIO_STATE_STOPPED || *state == INTERNET_RADIO_STATE_ERROR) return false;
        *state = INTERNET_RADIO_STATE_RECONNECTING;
        return true;
    case INTERNET_RADIO_EVENT_RETRY:
        if (*state != INTERNET_RADIO_STATE_RECONNECTING) return false;
        *state = INTERNET_RADIO_STATE_CONNECTING;
        return true;
    case INTERNET_RADIO_EVENT_FATAL:
        *state = INTERNET_RADIO_STATE_ERROR;
        return true;
    }
    return false;
}

bool internet_radio_state_output_enabled(internet_radio_state_t state)
{
    return state == INTERNET_RADIO_STATE_PLAYING;
}

bool internet_radio_output_start_once(bool *output_started)
{
    if (output_started == NULL || *output_started) {
        return false;
    }
    *output_started = true;
    return true;
}

bool internet_radio_output_needs_restart(uint32_t current_sample_rate,
                                         uint32_t next_sample_rate,
                                         bool output_started)
{
    return output_started && current_sample_rate > 0U && next_sample_rate > 0U &&
           current_sample_rate != next_sample_rate;
}

bool internet_radio_rate_settled(internet_radio_rate_guard_t *guard, uint32_t current,
                                 uint32_t reported)
{
    if (current == 0U || reported == 0U || reported == current) {
        guard->candidate = 0U;
        return true;
    }
    if (guard->candidate == reported) {
        guard->candidate = 0U;
        return true;
    }
    guard->candidate = reported;
    return false;
}

internet_radio_read_action_t internet_radio_read_classify(int result, int try_again_result)
{
    if (result > 0) {
        return INTERNET_RADIO_READ_DATA;
    }
    if (result == try_again_result) {
        return INTERNET_RADIO_READ_RETRY;
    }
    return result == 0 ? INTERNET_RADIO_READ_CLOSED : INTERNET_RADIO_READ_ERROR;
}

bool internet_radio_input_buffer_stalled(bool need_input, size_t available, size_t capacity)
{
    return need_input && capacity > 0U && available >= capacity;
}

bool internet_radio_decode_stalled(uint32_t elapsed_ms, size_t available, uint32_t limit_ms)
{
    /* No input is ordinary starvation, which the backlog accounting already
     * covers; only a decoder that had something to work on and still produced
     * nothing counts as stalled. A zero limit disables the check outright. */
    return available > 0U && limit_ms > 0U && elapsed_ms >= limit_ms;
}

bool internet_radio_decoder_starved(size_t consumed, size_t remaining)
{
    return consumed == 0U || remaining == 0U;
}

uint32_t internet_radio_decode_stall_limit(bool decoder_synced, uint32_t running_limit_ms,
                                           uint32_t sync_limit_ms)
{
    return decoder_synced ? running_limit_ms : sync_limit_ms;
}

uint32_t internet_radio_live_quiet_limit(uint32_t backlog_ms, uint32_t limit_ms,
                                         uint32_t reserve_ms)
{
    return backlog_ms > reserve_ms ? UINT32_MAX : limit_ms;
}

uint32_t internet_radio_average_kbps(uint64_t compressed_bytes, uint64_t pcm_frames,
                                     uint32_t sample_rate)
{
    if (pcm_frames == 0U || sample_rate == 0U) return 0U;
    const uint64_t bits_per_second_x_frames = compressed_bytes * 8U * sample_rate;
    return (uint32_t)((bits_per_second_x_frames + pcm_frames * 500U) / (pcm_frames * 1000U));
}

uint32_t internet_radio_reconnect_delay_ms(uint32_t attempt)
{
    if (attempt < 10U) return 1000U;
    if (attempt < 12U) return 10000U;
    if (attempt < 14U) return 30000U;
    return 60000U;
}
