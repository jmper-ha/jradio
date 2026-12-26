#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "song_id.h"

/* The prebuilt library (components/song_id/lib/host) links and answers; its
 * own tests are kept with its sources. */
int main(void)
{
    song_id_resampler_t *resampler = malloc(song_id_resampler_size());
    song_id_signature_t *signature = calloc(1U, song_id_signature_size());
    assert(resampler != NULL && signature != NULL);

    // Two seconds of a tone at 44.1 kHz, brought to 16 kHz and signed.
    song_id_resampler_init(resampler, 44100U);
    song_id_signature_init(signature);
    int16_t stereo[2U * 441U];
    int16_t mono[441U];
    for (uint32_t block = 0U; block < 200U; ++block) {
        for (size_t i = 0U; i < 441U; ++i) {
            const double t = (double)(block * 441U + i) / 44100.0;
            const int16_t v = (int16_t)(12000.0 * sin(2.0 * 3.14159265358979 * 880.0 * t));
            stereo[2U * i] = stereo[2U * i + 1U] = v;
        }
        const size_t count = song_id_resample(resampler, stereo, 441U, mono, 441U);
        song_id_signature_feed(signature, mono, count);
    }
    assert(song_id_signature_ms(signature) > 1900U);
    uint8_t *encoded = malloc(65536U);
    assert(encoded != NULL);
    const size_t length = song_id_signature_encode(signature, encoded, 65536U);
    assert(length > 0U);

    uint8_t random[16] = {0};
    char url[400];
    assert(song_id_request_url(random, url, sizeof(url)) > 0U);
    assert(strncmp(url, "https://", 8U) == 0);
    const char *name = NULL;
    const char *value = NULL;
    assert(song_id_request_header(0U, &name, &value) && name[0] != '\0');
    char *body = malloc(131072U);
    assert(body != NULL);
    assert(song_id_request_body(encoded, length, 2000U, 1798264851388ULL, body, 131072U) > length);

    song_id_answer_t answer;
    assert(!song_id_read_answer("{}", 2U, &answer));

    free(body);
    free(encoded);
    free(signature);
    free(resampler);
    puts("song_id tests passed");
    return 0;
}
