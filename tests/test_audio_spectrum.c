#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio_spectrum.h"

static int16_t samples[AUDIO_SPECTRUM_SAMPLES];

static void sine(float hz, float amplitude, uint32_t rate)
{
    for (size_t i = 0; i < AUDIO_SPECTRUM_SAMPLES; ++i) {
        samples[i] = (int16_t)lroundf(amplitude * 32767.0f *
                                      sinf(2.0f * 3.14159265f * hz * (float)i / (float)rate));
    }
}

static size_t loudest(const uint8_t *levels)
{
    size_t best = 0;
    for (size_t band = 1; band < AUDIO_SPECTRUM_BANDS; ++band) {
        if (levels[band] > levels[best]) best = band;
    }
    return best;
}

int main(void)
{
    audio_spectrum_t *spectrum = malloc(sizeof(*spectrum));
    assert(spectrum != NULL);
    audio_spectrum_init(spectrum);
    uint8_t levels[AUDIO_SPECTRUM_BANDS];

    // Silence lights nothing.
    memset(samples, 0, sizeof(samples));
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    for (size_t band = 0; band < AUDIO_SPECTRUM_BANDS; ++band) assert(levels[band] == 0U);

    // A tone lights its own column, and a higher tone one further right.
    sine(100.0f, 0.5f, 44100U);
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    const size_t low = loudest(levels);
    assert(levels[low] > 150U);
    audio_spectrum_init(spectrum);
    sine(1000.0f, 0.5f, 44100U);
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    const size_t middle = loudest(levels);
    audio_spectrum_init(spectrum);
    sine(8000.0f, 0.5f, 44100U);
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    const size_t high = loudest(levels);
    assert(low < middle && middle < high);
    // A column far from the tone stays dark.
    assert(levels[0] < 40U);

    // An octave is about the same number of columns anywhere on the band.
    audio_spectrum_init(spectrum);
    sine(2000.0f, 0.5f, 44100U);
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    const size_t octave_up = loudest(levels);
    assert(octave_up > middle && octave_up - middle >= 3U && octave_up - middle <= 6U);

    // Quieter is lower.
    audio_spectrum_init(spectrum);
    sine(1000.0f, 0.05f, 44100U);
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    const uint8_t quiet = levels[middle];
    audio_spectrum_init(spectrum);
    sine(1000.0f, 0.5f, 44100U);
    audio_spectrum_run(spectrum, samples, 44100U, 40U, levels);
    assert(levels[middle] > quiet);

    // Gone, the band falls at its rate rather than at once.
    const uint8_t lit = levels[middle];
    memset(samples, 0, sizeof(samples));
    audio_spectrum_run(spectrum, samples, 44100U, 100U, levels);
    assert(levels[middle] < lit && levels[middle] > 0U);
    audio_spectrum_fall(spectrum, 3000U, levels);
    assert(levels[middle] == 0U);

    // Another rate places the bands again: the tone stays in its column.
    audio_spectrum_init(spectrum);
    sine(1000.0f, 0.5f, 48000U);
    audio_spectrum_run(spectrum, samples, 48000U, 40U, levels);
    const size_t at_48 = loudest(levels);
    assert(at_48 + 1U >= middle && at_48 <= middle + 1U);

    free(spectrum);
    puts("audio_spectrum: ok");
    return 0;
}
