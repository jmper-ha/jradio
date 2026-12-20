#include "audio_spectrum.h"

#include <math.h>
#include <string.h>

#define AUDIO_SPECTRUM_PI 3.14159265358979f
#define AUDIO_SPECTRUM_LOG2_N 10U
_Static_assert((1U << AUDIO_SPECTRUM_LOG2_N) == AUDIO_SPECTRUM_SAMPLES,
               "the transform's size and its log disagree");

void audio_spectrum_init(audio_spectrum_t *spectrum)
{
    if (spectrum == NULL) return;
    memset(spectrum, 0, sizeof(*spectrum));
    const float n = (float)AUDIO_SPECTRUM_SAMPLES;
    // Hann: the band edges stay clean, where a bare cut smears every tone across the strip.
    for (size_t i = 0; i < AUDIO_SPECTRUM_SAMPLES; ++i) {
        spectrum->window[i] = 0.5f - 0.5f * cosf(2.0f * AUDIO_SPECTRUM_PI * (float)i / n);
    }
    for (size_t i = 0; i < AUDIO_SPECTRUM_SAMPLES / 2U; ++i) {
        spectrum->cos_table[i] = cosf(2.0f * AUDIO_SPECTRUM_PI * (float)i / n);
        spectrum->sin_table[i] = -sinf(2.0f * AUDIO_SPECTRUM_PI * (float)i / n);
    }
}

/* Where the bands fall for this rate. A band narrower than a bin - the low
 * ones are - takes the bin its middle is in, so every column has something. */
static void audio_spectrum_place_bands(audio_spectrum_t *spectrum, uint32_t rate)
{
    spectrum->rate = rate;
    const float bin_hz = (float)rate / (float)AUDIO_SPECTRUM_SAMPLES;
    float high = AUDIO_SPECTRUM_HIGH_HZ;
    if (high > (float)rate * 0.45f) high = (float)rate * 0.45f;
    const float ratio = powf(high / AUDIO_SPECTRUM_LOW_HZ, 1.0f / (float)AUDIO_SPECTRUM_BANDS);
    float low = AUDIO_SPECTRUM_LOW_HZ;
    for (size_t band = 0; band < AUDIO_SPECTRUM_BANDS; ++band) {
        const float top = low * ratio;
        int first = (int)ceilf(low / bin_hz);
        int end = (int)ceilf(top / bin_hz);
        if (end <= first) {
            first = (int)lroundf(sqrtf(low * top) / bin_hz);
            end = first + 1;
        }
        if (first < 1) first = 1;
        if (end > (int)AUDIO_SPECTRUM_SAMPLES / 2) end = (int)AUDIO_SPECTRUM_SAMPLES / 2;
        if (end <= first) end = first + 1;
        spectrum->first_bin[band] = (uint16_t)first;
        spectrum->end_bin[band] = (uint16_t)end;
        low = top;
    }
}

// In place, radix 2, on re/im.
static void audio_spectrum_fft(audio_spectrum_t *spectrum)
{
    float *re = spectrum->re;
    float *im = spectrum->im;
    const size_t n = AUDIO_SPECTRUM_SAMPLES;
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            const float r = re[i];
            re[i] = re[j];
            re[j] = r;
            const float m = im[i];
            im[i] = im[j];
            im[j] = m;
        }
    }
    for (size_t length = 2; length <= n; length <<= 1) {
        const size_t half = length >> 1;
        const size_t step = n / length;
        for (size_t start = 0; start < n; start += length) {
            for (size_t k = 0; k < half; ++k) {
                const float wr = spectrum->cos_table[k * step];
                const float wi = spectrum->sin_table[k * step];
                const size_t a = start + k;
                const size_t b = a + half;
                const float tr = re[b] * wr - im[b] * wi;
                const float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
        }
    }
}

static uint8_t audio_spectrum_level(float db_above_floor)
{
    const float span = -AUDIO_SPECTRUM_FLOOR_DB;
    if (db_above_floor <= 0.0f) return 0U;
    if (db_above_floor >= span) return 255U;
    return (uint8_t)(db_above_floor * 255.0f / span + 0.5f);
}

void audio_spectrum_fall(audio_spectrum_t *spectrum, uint32_t elapsed_ms, uint8_t *levels)
{
    if (spectrum == NULL) return;
    const float fall = AUDIO_SPECTRUM_FALL_DB_PER_S * (float)elapsed_ms / 1000.0f;
    for (size_t band = 0; band < AUDIO_SPECTRUM_BANDS; ++band) {
        float shown = spectrum->shown_db[band] - fall;
        if (shown < 0.0f) shown = 0.0f;
        spectrum->shown_db[band] = shown;
        if (levels != NULL) levels[band] = audio_spectrum_level(shown);
    }
}

void audio_spectrum_run(audio_spectrum_t *spectrum, const int16_t *samples, uint32_t rate,
                        uint32_t elapsed_ms, uint8_t *levels)
{
    if (spectrum == NULL || samples == NULL || rate == 0U) return;
    if (rate != spectrum->rate) audio_spectrum_place_bands(spectrum, rate);
    for (size_t i = 0; i < AUDIO_SPECTRUM_SAMPLES; ++i) {
        spectrum->re[i] = (float)samples[i] * spectrum->window[i];
        spectrum->im[i] = 0.0f;
    }
    audio_spectrum_fft(spectrum);

    /* Full scale is a full-scale sine: under the Hann window its bin reads a
     * quarter of the length times its amplitude. Squared, so the root is only
     * taken once per band. */
    const float full = (float)AUDIO_SPECTRUM_SAMPLES / 4.0f * 32768.0f;
    const float full_power = full * full;
    const float fall = AUDIO_SPECTRUM_FALL_DB_PER_S * (float)elapsed_ms / 1000.0f;
    const float bin_hz = (float)rate / (float)AUDIO_SPECTRUM_SAMPLES;
    for (size_t band = 0; band < AUDIO_SPECTRUM_BANDS; ++band) {
        float peak = 0.0f;
        for (uint16_t bin = spectrum->first_bin[band]; bin < spectrum->end_bin[band]; ++bin) {
            const float power = spectrum->re[bin] * spectrum->re[bin] +
                                spectrum->im[bin] * spectrum->im[bin];
            if (power > peak) peak = power;
        }
        float db = peak > 0.0f ? 10.0f * log10f(peak / full_power) : -200.0f;
        const float middle_hz =
            bin_hz * 0.5f * (float)(spectrum->first_bin[band] + spectrum->end_bin[band]);
        db += AUDIO_SPECTRUM_TILT_DB_PER_OCTAVE * log2f(middle_hz / 1000.0f);
        float above = db - AUDIO_SPECTRUM_FLOOR_DB;
        // Up at once, down no faster than the fall.
        float shown = spectrum->shown_db[band] - fall;
        if (above > shown) shown = above;
        if (shown < 0.0f) shown = 0.0f;
        // Held at the top, or a loud passage would take seconds to come down from.
        if (shown > -AUDIO_SPECTRUM_FLOOR_DB) shown = -AUDIO_SPECTRUM_FLOOR_DB;
        spectrum->shown_db[band] = shown;
        if (levels != NULL) levels[band] = audio_spectrum_level(shown);
    }
}
