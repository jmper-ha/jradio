#include "ui_minimal_view.h"

#include <stdio.h>
#include <string.h>

#include "device_text.h"
#include "file_track_progress.h"

/* "44.1", "48", "22.05": kHz with as many decimals as the rate needs and no
 * trailing zeros, which is how a rate is said aloud and printed on a sleeve. */
static void ui_min_rate_text(char *text, size_t text_size, uint32_t sample_rate_hz)
{
    const unsigned int whole = (unsigned int)(sample_rate_hz / 1000U);
    unsigned int fraction = (unsigned int)(sample_rate_hz % 1000U);
    if (fraction == 0U) {
        snprintf(text, text_size, "%u kHz", whole);
        return;
    }
    int digits = 3;
    while (fraction % 10U == 0U) {
        fraction /= 10U;
        --digits;
    }
    snprintf(text, text_size, "%u.%0*u kHz", whole, digits, fraction);
}

void ui_min_params_text(char *text, size_t text_size, const char *codec, uint16_t bitrate_kbps,
                        uint32_t sample_rate_hz, bool two_lines)
{
    if (text == NULL || text_size == 0U) return;
    text[0] = '\0';

    char fields[3][24];
    size_t count = 0U;
    if (codec != NULL && codec[0] != '\0') snprintf(fields[count++], sizeof(fields[0]), "%s", codec);
    if (bitrate_kbps > 0U) {
        snprintf(fields[count++], sizeof(fields[0]), "%u kbps", (unsigned int)bitrate_kbps);
    }
    const size_t before_rate = count;
    if (sample_rate_hz > 0U) ui_min_rate_text(fields[count++], sizeof(fields[0]), sample_rate_hz);

    size_t used = 0U;
    for (size_t index = 0U; index < count && used < text_size; ++index) {
        // The break goes before the rate, and only when there is a line above it.
        const char *separator = index == 0U                              ? ""
                                : two_lines && index == before_rate ? "\n"
                                                                    : " · ";
        const int written =
            snprintf(text + used, text_size - used, "%s%s", separator, fields[index]);
        if (written < 0) break;
        used += (size_t)written;
    }
}

void ui_min_index_text(char *text, size_t text_size, size_t index, size_t count)
{
    if (text == NULL || text_size == 0U) return;
    text[0] = '\0';
    // No list here runs to a million entries; the cap keeps the format bounded.
    if (count == 0U || index >= count || count > 999999U) return;
    const unsigned int number = (unsigned int)index + 1U;
    const unsigned int total = (unsigned int)count;
    char number_text[16];
    char total_text[16];
    snprintf(total_text, sizeof(total_text), "%02u", total);
    snprintf(number_text, sizeof(number_text), "%0*u", (int)strlen(total_text), number);
    snprintf(text, text_size, "%s / %s", number_text, total_text);
}

void ui_min_source_label(char *text, size_t text_size, audio_source_t source,
                         const char *dlna_server, bool narrow, device_language_t language)
{
    if (text == NULL || text_size == 0U) return;
    const char *label = "";
    switch (source) {
    case AUDIO_SOURCE_INTERNET_RADIO:
        label = device_text(narrow ? DEVICE_TEXT_MIN_SOURCE_RADIO_SHORT
                                   : DEVICE_TEXT_MIN_SOURCE_RADIO,
                            language);
        break;
    case AUDIO_SOURCE_YANDEX:
        label = device_text(narrow ? DEVICE_TEXT_MIN_SOURCE_YANDEX_SHORT
                                   : DEVICE_TEXT_MIN_SOURCE_YANDEX,
                            language);
        break;
    case AUDIO_SOURCE_BLUETOOTH:
        label = device_text(narrow ? DEVICE_TEXT_MIN_SOURCE_BLUETOOTH_SHORT
                                   : DEVICE_TEXT_MIN_SOURCE_BLUETOOTH,
                            language);
        break;
    case AUDIO_SOURCE_USB:
        label = "USB";
        break;
    case AUDIO_SOURCE_SD:
        label = "SD";
        break;
    case AUDIO_SOURCE_FM:
        label = "FM";
        break;
    case AUDIO_SOURCE_DLNA:
        /* The server is what the listener chose, so it is the label (Ден,
         * 2026-12-14). Only its ASCII letters are raised: a Cyrillic name
         * would need a case table for one label, and reads well as it is. */
        if (dlna_server == NULL || dlna_server[0] == '\0') {
            label = "DLNA";
            break;
        }
        snprintf(text, text_size, "%s", dlna_server);
        for (char *at = text; *at != '\0'; ++at) {
            if (*at >= 'a' && *at <= 'z') *at = (char)(*at - 'a' + 'A');
        }
        return;
    case AUDIO_SOURCE_NONE:
    default:
        break;
    }
    snprintf(text, text_size, "%s", label);
}

uint16_t ui_min_fm_permille(uint32_t khz)
{
    if (khz <= UI_MIN_FM_BAND_LOW_KHZ) return 0U;
    if (khz >= UI_MIN_FM_BAND_HIGH_KHZ) return 1000U;
    return (uint16_t)(((uint64_t)(khz - UI_MIN_FM_BAND_LOW_KHZ) * 1000U +
                       (UI_MIN_FM_BAND_HIGH_KHZ - UI_MIN_FM_BAND_LOW_KHZ) / 2U) /
                      (UI_MIN_FM_BAND_HIGH_KHZ - UI_MIN_FM_BAND_LOW_KHZ));
}

size_t ui_min_fm_marks(uint32_t *khz, size_t capacity, bool narrow)
{
    static const uint32_t wide[] = {88000U, 92000U, 96000U, 100000U, 104000U, 108000U};
    static const uint32_t slim[] = {88000U, 96000U, 104000U, 108000U};
    const uint32_t *marks = narrow ? slim : wide;
    const size_t count = narrow ? sizeof(slim) / sizeof(slim[0]) : sizeof(wide) / sizeof(wide[0]);
    size_t written = 0U;
    for (; khz != NULL && written < count && written < capacity; ++written) {
        khz[written] = marks[written];
    }
    return written;
}

void ui_min_line(ui_min_line_t *line, audio_source_t source, bool have_fill, uint8_t fill,
                 bool have_progress, uint32_t elapsed_s, uint32_t total_s, uint32_t fm_khz,
                 device_language_t language)
{
    if (line == NULL) return;
    memset(line, 0, sizeof(*line));

    switch (source) {
    case AUDIO_SOURCE_FM:
        line->kind = UI_MIN_LINE_BAND;
        line->permille = ui_min_fm_permille(fm_khz);
        return;
    /* The rotor is a stream like a station, and its buffer is what is worth
     * watching on it - the track's place was asked out for it (Ден,
     * 2026-12-17). */
    case AUDIO_SOURCE_INTERNET_RADIO:
    case AUDIO_SOURCE_YANDEX:
        line->kind = UI_MIN_LINE_BUFFER;
        snprintf(line->left, sizeof(line->left), "%s", device_text(DEVICE_TEXT_MIN_BUFFER, language));
        if (have_fill) {
            const unsigned int percent = fill > 100U ? 100U : fill;
            line->permille = (uint16_t)(percent * 10U);
            snprintf(line->right, sizeof(line->right), "%u %%", percent);
        }
        return;
    case AUDIO_SOURCE_USB:
    case AUDIO_SOURCE_SD:
    case AUDIO_SOURCE_DLNA:
        line->kind = UI_MIN_LINE_PROGRESS;
        if (!have_progress) return;
        file_track_time_text(line->left, sizeof(line->left), elapsed_s);
        if (total_s > 0U) {
            file_track_time_text(line->right, sizeof(line->right), total_s);
            const uint32_t held = elapsed_s > total_s ? total_s : elapsed_s;
            line->permille = (uint16_t)((uint64_t)held * 1000U / total_s);
        }
        return;
    case AUDIO_SOURCE_BLUETOOTH:
    case AUDIO_SOURCE_NONE:
    default:
        return;
    }
}

void ui_min_spectrum_cells(const uint8_t *levels, size_t band_count, uint8_t *cells,
                           size_t columns, uint8_t rows)
{
    if (cells == NULL) return;
    for (size_t column = 0U; column < columns; ++column) {
        if (levels == NULL || band_count == 0U) {
            cells[column] = 0U;
            continue;
        }
        const size_t first = column * band_count / columns;
        size_t end = ((column + 1U) * band_count + columns - 1U) / columns;
        if (end <= first) end = first + 1U;
        uint8_t loudest = 0U;
        for (size_t band = first; band < end && band < band_count; ++band) {
            if (levels[band] > loudest) loudest = levels[band];
        }
        cells[column] = (uint8_t)(((unsigned int)loudest * rows + 127U) / 255U);
    }
}

uint8_t ui_min_steady(ui_min_steady_t *steady, uint8_t value, uint32_t hold_ms, uint32_t now_ms)
{
    if (steady == NULL) return value;
    if (!steady->started) {
        steady->started = true;
        steady->shown = value;
        steady->candidate = value;
        steady->since_ms = now_ms;
        return value;
    }
    if (value == steady->shown) {
        steady->candidate = value;
        return steady->shown;
    }
    if (value != steady->candidate) {
        steady->candidate = value;
        steady->since_ms = now_ms;
    }
    // Unsigned, so a clock that wraps still measures the wait.
    if ((uint32_t)(now_ms - steady->since_ms) >= hold_ms) steady->shown = steady->candidate;
    return steady->shown;
}

