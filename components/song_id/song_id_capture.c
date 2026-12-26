#include "song_id_capture.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "song_id.h"

/* Taken on the first capture and kept: freeing it under a radio task that
 * may be writing into it at that moment would want a lock on every block. */
static int16_t *s_samples;
static song_id_resampler_t *s_resampler;
static atomic_size_t s_count;
static atomic_size_t s_wanted;
static atomic_bool s_armed;
/* Raised by the radio task for the length of a block, so a stop can wait out
 * a block already under way before the buffer is started over. */
static atomic_bool s_feeding;
// The radio task's alone once armed.
static uint32_t s_rate;

void song_id_feed(const int16_t *stereo, size_t frames, uint32_t rate)
{
    if (!atomic_load_explicit(&s_armed, memory_order_relaxed) || stereo == NULL || rate == 0U) {
        return;
    }
    atomic_store(&s_feeding, true);
    if (!atomic_load(&s_armed)) {
        atomic_store(&s_feeding, false);
        return;
    }
    // A station that changes its rate mid-capture costs a click in the sound, nothing more.
    if (rate != s_rate) {
        song_id_resampler_init(s_resampler, rate);
        s_rate = rate;
    }
    const size_t count = atomic_load_explicit(&s_count, memory_order_relaxed);
    const size_t wanted = atomic_load_explicit(&s_wanted, memory_order_relaxed);
    const size_t added =
        song_id_resample(s_resampler, stereo, frames, s_samples + count, wanted - count);
    atomic_store_explicit(&s_count, count + added, memory_order_release);
    if (count + added >= wanted) atomic_store_explicit(&s_armed, false, memory_order_release);
    atomic_store(&s_feeding, false);
}

bool song_id_capture_start(size_t samples)
{
    song_id_capture_stop();
    if (samples > SONG_ID_CAPTURE_MAX) samples = SONG_ID_CAPTURE_MAX;
    if (s_samples == NULL) {
        s_samples = heap_caps_malloc(SONG_ID_CAPTURE_MAX * sizeof(*s_samples), MALLOC_CAP_SPIRAM);
        if (s_samples == NULL) return false;
    }
    if (s_resampler == NULL) {
        s_resampler = heap_caps_malloc(song_id_resampler_size(), MALLOC_CAP_SPIRAM);
        if (s_resampler == NULL) return false;
    }
    // The resampler is set up afresh by the first block, at its rate.
    s_rate = 0U;
    atomic_store_explicit(&s_count, 0U, memory_order_relaxed);
    atomic_store_explicit(&s_wanted, samples, memory_order_relaxed);
    atomic_store_explicit(&s_armed, true, memory_order_release);
    return true;
}

size_t song_id_capture_count(void)
{
    return atomic_load_explicit(&s_count, memory_order_acquire);
}

const int16_t *song_id_capture_samples(void)
{
    return s_samples;
}

void song_id_capture_stop(void)
{
    atomic_store(&s_armed, false);
    /* A block takes well under a millisecond to resample; the wait yields,
     * for a radio task of lower priority on this core. */
    while (atomic_load(&s_feeding)) vTaskDelay(1);
}
