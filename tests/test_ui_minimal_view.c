#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "ui_minimal_view.h"

static void test_params_name_what_is_known_and_nothing_else(void)
{
    char text[64];
    ui_min_params_text(text, sizeof(text), "MP3", 256U, 44100U, false);
    assert(strcmp(text, "MP3 · 256 kbps · 44.1 kHz") == 0);

    /* A phone over Bluetooth has no bitrate; a dash in its place would hold
     * a place in a line with no shape to keep. */
    ui_min_params_text(text, sizeof(text), "SBC", 0U, 48000U, false);
    assert(strcmp(text, "SBC · 48 kHz") == 0);

    ui_min_params_text(text, sizeof(text), "", 0U, 0U, false);
    assert(text[0] == '\0');
    ui_min_params_text(text, sizeof(text), NULL, 128U, 0U, false);
    assert(strcmp(text, "128 kbps") == 0);
}

static void test_a_rate_has_as_many_decimals_as_it_needs(void)
{
    char text[64];
    ui_min_params_text(text, sizeof(text), NULL, 0U, 22050U, false);
    assert(strcmp(text, "22.05 kHz") == 0);
    ui_min_params_text(text, sizeof(text), NULL, 0U, 96000U, false);
    assert(strcmp(text, "96 kHz") == 0);
    ui_min_params_text(text, sizeof(text), NULL, 0U, 11025U, false);
    assert(strcmp(text, "11.025 kHz") == 0);
}

static void test_a_portrait_panel_breaks_before_the_rate(void)
{
    char text[64];
    ui_min_params_text(text, sizeof(text), "FLAC", 1411U, 44100U, true);
    assert(strcmp(text, "FLAC · 1411 kbps\n44.1 kHz") == 0);
    // Nothing above the rate, nothing to break from.
    ui_min_params_text(text, sizeof(text), NULL, 0U, 44100U, true);
    assert(strcmp(text, "44.1 kHz") == 0);
}

static void test_params_survive_a_short_buffer(void)
{
    char text[8];
    ui_min_params_text(text, sizeof(text), "MP3", 256U, 44100U, false);
    assert(strlen(text) < sizeof(text));
}

static void test_the_index_is_one_based_and_keeps_its_width(void)
{
    char text[32];
    ui_min_index_text(text, sizeof(text), 6U, 16U);
    assert(strcmp(text, "07 / 16") == 0);
    ui_min_index_text(text, sizeof(text), 0U, 3U);
    assert(strcmp(text, "01 / 03") == 0);
    ui_min_index_text(text, sizeof(text), 41U, 120U);
    assert(strcmp(text, "042 / 120") == 0);
    ui_min_index_text(text, sizeof(text), 0U, 0U);
    assert(text[0] == '\0');
    ui_min_index_text(text, sizeof(text), 16U, 16U);
    assert(text[0] == '\0');
}

static void test_source_labels(void)
{
    char text[64];
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_INTERNET_RADIO, NULL, false,
                        DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "ИНТЕРНЕТ-РАДИО") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_INTERNET_RADIO, NULL, true,
                        DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "РАДИО") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_YANDEX, NULL, false, DEVICE_LANGUAGE_EN);
    assert(strcmp(text, "YANDEX MUSIC") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_USB, NULL, false, DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "USB") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_SD, NULL, true, DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "SD") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_BLUETOOTH, NULL, true, DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "BT") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_NONE, NULL, false, DEVICE_LANGUAGE_RU);
    assert(text[0] == '\0');
}

static void test_dlna_is_named_by_its_server(void)
{
    char text[64];
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_DLNA, "Plex Media Server: den-pc", false,
                        DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "PLEX MEDIA SERVER: DEN-PC") == 0);
    // Only ASCII is raised; the Cyrillic bytes pass through untouched.
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_DLNA, "Медиа nas", false,
                        DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "Медиа NAS") == 0);
    ui_min_source_label(text, sizeof(text), AUDIO_SOURCE_DLNA, "", false, DEVICE_LANGUAGE_RU);
    assert(strcmp(text, "DLNA") == 0);
}

static void test_a_stream_line_is_its_buffer(void)
{
    ui_min_line_t line;
    ui_min_line(&line, AUDIO_SOURCE_INTERNET_RADIO, true, 62U, false, 0U, 0U, 0U,
                DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_BUFFER);
    assert(line.permille == 620U);
    assert(strcmp(line.left, "буфер") == 0);
    assert(strcmp(line.right, "62 %") == 0);

    // Before the decoder reports, an empty line and no figure.
    ui_min_line(&line, AUDIO_SOURCE_INTERNET_RADIO, false, 0U, false, 0U, 0U, 0U,
                DEVICE_LANGUAGE_EN);
    assert(line.kind == UI_MIN_LINE_BUFFER);
    assert(line.permille == 0U);
    assert(strcmp(line.left, "buffer") == 0);
    assert(line.right[0] == '\0');

    // Yandex is a stream too, and shows its buffer rather than the track's place.
    ui_min_line(&line, AUDIO_SOURCE_YANDEX, true, 99U, true, 30U, 200U, 0U, DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_BUFFER);
    assert(line.permille == 990U);
    assert(strcmp(line.right, "99 %") == 0);
}

static void test_a_track_line_is_its_position(void)
{
    ui_min_line_t line;
    ui_min_line(&line, AUDIO_SOURCE_USB, true, 50U, true, 101U, 241U, 0U, DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_PROGRESS);
    assert(line.permille == 419U);
    assert(strcmp(line.left, "1:41") == 0);
    assert(strcmp(line.right, "4:01") == 0);

    // A variable bitrate outlives its estimate; the line stops at the end.
    ui_min_line(&line, AUDIO_SOURCE_SD, false, 0U, true, 250U, 241U, 0U, DEVICE_LANGUAGE_RU);
    assert(line.permille == 1000U);

    // Length not known yet: the time, and no guess at the line.
    ui_min_line(&line, AUDIO_SOURCE_DLNA, false, 0U, true, 7U, 0U, 0U, DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_PROGRESS);
    assert(line.permille == 0U);
    assert(strcmp(line.left, "0:07") == 0);
    assert(line.right[0] == '\0');

    ui_min_line(&line, AUDIO_SOURCE_SD, false, 0U, false, 0U, 0U, 0U, DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_PROGRESS);
    assert(line.left[0] == '\0');
}

static void test_a_phone_has_no_line(void)
{
    ui_min_line_t line;
    ui_min_line(&line, AUDIO_SOURCE_BLUETOOTH, true, 80U, true, 10U, 100U, 0U,
                DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_NONE);
    assert(line.left[0] == '\0' && line.right[0] == '\0');
}

static void test_the_tuner_line_is_the_band(void)
{
    ui_min_line_t line;
    ui_min_line(&line, AUDIO_SOURCE_FM, false, 0U, false, 0U, 0U, 103400U, DEVICE_LANGUAGE_RU);
    assert(line.kind == UI_MIN_LINE_BAND);
    assert(line.permille == ui_min_fm_permille(103400U));

    assert(ui_min_fm_permille(87500U) == 0U);
    assert(ui_min_fm_permille(87000U) == 0U);
    assert(ui_min_fm_permille(108000U) == 1000U);
    assert(ui_min_fm_permille(120000U) == 1000U);
    // 15.9 of 20.5 MHz in: 775.6, rounded.
    assert(ui_min_fm_permille(103400U) == 776U);
}

static void test_fm_marks(void)
{
    uint32_t marks[8];
    assert(ui_min_fm_marks(marks, 8U, false) == 6U);
    assert(marks[0] == 88000U && marks[1] == 92000U && marks[5] == 108000U);
    assert(ui_min_fm_marks(marks, 8U, true) == 4U);
    assert(marks[1] == 96000U && marks[2] == 104000U && marks[3] == 108000U);
    assert(ui_min_fm_marks(marks, 2U, false) == 2U);
}

static void test_spectrum_rounds_to_the_nearest_cell(void)
{
    const uint8_t levels[] = {0U, 15U, 16U, 255U};
    uint8_t cells[4];
    ui_min_spectrum_cells(levels, 4U, cells, 4U, 8U);
    // 15/255 of 8 rows is under half a cell: dark, not a lit floor.
    assert(cells[0] == 0U && cells[1] == 0U && cells[2] == 1U && cells[3] == 8U);
}

static void test_spectrum_columns_take_the_loudest_band(void)
{
    // Eight bands into four columns: two each, and the louder one shows.
    const uint8_t levels[] = {0U, 255U, 128U, 0U, 0U, 0U, 64U, 192U};
    uint8_t cells[4];
    ui_min_spectrum_cells(levels, 8U, cells, 4U, 8U);
    assert(cells[0] == 8U && cells[1] == 4U && cells[2] == 0U && cells[3] == 6U);

    // Fewer bands than columns: a band feeds every column it covers.
    const uint8_t two[] = {255U, 0U};
    uint8_t six[6];
    ui_min_spectrum_cells(two, 2U, six, 6U, 6U);
    assert(six[0] == 6U && six[1] == 6U && six[2] == 6U);
    assert(six[3] == 0U && six[4] == 0U && six[5] == 0U);

    ui_min_spectrum_cells(NULL, 0U, six, 6U, 6U);
    for (size_t index = 0U; index < 6U; ++index) assert(six[index] == 0U);
}

static void test_a_steady_reading_shows_the_first_value_at_once(void)
{
    ui_min_steady_t steady = {0};
    assert(ui_min_steady(&steady, 3U, 1500U, 1000U) == 3U);
}

static void test_a_new_value_shows_once_it_has_lasted(void)
{
    ui_min_steady_t steady = {0};
    (void)ui_min_steady(&steady, 1U, 2000U, 0U);
    assert(ui_min_steady(&steady, 0U, 2000U, 100U) == 1U);
    assert(ui_min_steady(&steady, 0U, 2000U, 2000U) == 1U);
    assert(ui_min_steady(&steady, 0U, 2000U, 2100U) == 0U);
}

static void test_a_wobble_stays_on_the_shown_value(void)
{
    /* Stereo flipping every 300 ms at the edge of reception: never long
     * enough for mono to be believed. */
    ui_min_steady_t steady = {0};
    (void)ui_min_steady(&steady, 1U, 2000U, 0U);
    for (uint32_t now = 300U; now < 10000U; now += 600U) {
        assert(ui_min_steady(&steady, 0U, 2000U, now) == 1U);
        assert(ui_min_steady(&steady, 1U, 2000U, now + 300U) == 1U);
    }
    // Two values either side of the shown one restart the wait each time.
    steady = (ui_min_steady_t){0};
    (void)ui_min_steady(&steady, 3U, 1500U, 20000U);
    for (uint32_t now = 20400U; now < 30000U; now += 800U) {
        assert(ui_min_steady(&steady, 2U, 1500U, now) == 3U);
        assert(ui_min_steady(&steady, 4U, 1500U, now + 400U) == 3U);
    }
}

static void test_a_steady_reading_survives_the_clock_wrapping(void)
{
    ui_min_steady_t steady = {0};
    (void)ui_min_steady(&steady, 2U, 1500U, UINT32_MAX - 500U);
    assert(ui_min_steady(&steady, 5U, 1500U, UINT32_MAX - 400U) == 2U);
    assert(ui_min_steady(&steady, 5U, 1500U, 1200U) == 5U);
}

int main(void)
{
    test_params_name_what_is_known_and_nothing_else();
    test_a_rate_has_as_many_decimals_as_it_needs();
    test_a_portrait_panel_breaks_before_the_rate();
    test_params_survive_a_short_buffer();
    test_the_index_is_one_based_and_keeps_its_width();
    test_source_labels();
    test_dlna_is_named_by_its_server();
    test_a_stream_line_is_its_buffer();
    test_a_track_line_is_its_position();
    test_a_phone_has_no_line();
    test_the_tuner_line_is_the_band();
    test_fm_marks();
    test_spectrum_rounds_to_the_nearest_cell();
    test_spectrum_columns_take_the_loudest_band();
    test_a_steady_reading_shows_the_first_value_at_once();
    test_a_new_value_shows_once_it_has_lasted();
    test_a_wobble_stays_on_the_shown_value();
    test_a_steady_reading_survives_the_clock_wrapping();
    puts("ui_minimal_view tests passed");
    return 0;
}
