#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "icy_metadata.h"

typedef struct {
    char title[ICY_METADATA_TITLE_MAX_LEN];
    unsigned int calls;
} title_capture_t;

static void capture_title(void *context, const char *title)
{
    title_capture_t *capture = context;

    capture->calls++;
    snprintf(capture->title, sizeof(capture->title), "%s", title);
}

static void test_passthrough_without_metadata(void)
{
    icy_metadata_t parser;
    uint8_t audio[8] = {0};
    size_t audio_length = 0;
    const uint8_t input[] = {1, 2, 3, 4, 5};

    icy_metadata_init(&parser, 0, NULL, NULL);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(audio_length == sizeof(input));
    assert(memcmp(audio, input, sizeof(input)) == 0);
}

static void test_extracts_title_across_network_chunks(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    uint8_t audio[16] = {0};
    size_t audio_length = 0;
    const uint8_t first_chunk[] = {0x11, 0x22, 0x33, 2, 'S', 't', 'r', 'e', 'a'};
    const uint8_t second_chunk[] = {
        'm', 'T', 'i', 't', 'l', 'e', '=', '\'', 'A', 'r', 't', 'i', 's', 't',
        ' ', '-', ' ', 'T', 'r', 'a', 'c', 'k', '\'', ';', 0, 0, 0,
        0x44, 0x55, 0x66,
    };

    icy_metadata_init(&parser, 3, capture_title, &capture);

    assert(icy_metadata_feed(&parser, first_chunk, sizeof(first_chunk), audio,
                             sizeof(audio), &audio_length) == ICY_METADATA_OK);
    assert(audio_length == 3);
    assert(memcmp(audio, first_chunk, 3) == 0);
    assert(capture.calls == 0);

    assert(icy_metadata_feed(&parser, second_chunk, sizeof(second_chunk), audio,
                             sizeof(audio), &audio_length) == ICY_METADATA_OK);
    assert(audio_length == 3);
    assert(audio[0] == 0x44 && audio[1] == 0x55 && audio[2] == 0x66);
    assert(capture.calls == 1);
    assert(strcmp(capture.title, "Artist - Track") == 0);
}

static void test_empty_metadata_keeps_audio_alignment(void)
{
    icy_metadata_t parser;
    uint8_t audio[8] = {0};
    size_t audio_length = 0;
    const uint8_t input[] = {0xa1, 0xa2, 0, 0xa3, 0xa4};

    icy_metadata_init(&parser, 2, NULL, NULL);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(audio_length == 4);
    assert(audio[0] == 0xa1 && audio[1] == 0xa2);
    assert(audio[2] == 0xa3 && audio[3] == 0xa4);
}

/* What one server put where the song should be: its backend's JSON reply
 * and a chunked terminator. That is not a title, and the line ends are not
 * part of one either. */
static void test_a_json_title_is_no_title(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    uint8_t audio[16] = {0};
    size_t audio_length = 0;
    static const char block[] =
        "StreamTitle='{\"status\":1,\"message\":\"Ok\",\"result\":\"Ok\",\"errorCode\":0}\r\n0\r\n\r\n';";
    /* One audio byte, then the block: the interval is 1. */
    uint8_t input[2 + 5 * 16];
    memset(input, 0, sizeof(input));
    input[0] = 0xAA;
    input[1] = 5;
    memcpy(&input[2], block, sizeof(block) - 1U);

    icy_metadata_init(&parser, 1, capture_title, &capture);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    /* Not published at all: whatever was on the screen is better than
     * nothing, and the screen is cleared when the station changes. */
    assert(capture.calls == 0);

    /* A real title with a stray line end keeps its words. */
    static const char ok[] = "StreamTitle='Artist - Track\r\n';";
    uint8_t input2[2 + 2 * 16];
    memset(input2, 0, sizeof(input2));
    input2[0] = 0xAA;
    input2[1] = 2;
    memcpy(&input2[2], ok, sizeof(ok) - 1U);
    icy_metadata_init(&parser, 1, capture_title, &capture);
    assert(icy_metadata_feed(&parser, input2, sizeof(input2), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(strcmp(capture.title, "Artist - Track") == 0);
}

/* Two things a station does that used to cost the listener the song title:
   an apostrophe in the name, and empty metadata between the real blocks. */
static void test_an_apostrophe_belongs_to_the_song(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    uint8_t audio[16] = {0};
    size_t audio_length = 0;
    static const char block[] =
        "StreamTitle='Status Quo - I Know You're Leaving';StreamUrl='http://x/';";
    uint8_t input[2 + 5 * 16];
    memset(input, 0, sizeof(input));
    input[0] = 0xAA;
    input[1] = 5;
    memcpy(&input[2], block, sizeof(block) - 1U);

    icy_metadata_init(&parser, 1, capture_title, &capture);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(strcmp(capture.title, "Status Quo - I Know You're Leaving") == 0);

    /* The same title as the block's last field, with no semicolon after it:
       the closing quote is then the last one in the block. */
    static const char tail[] = "StreamTitle='Rock'n'Roll';";
    uint8_t input2[2 + 2 * 16];
    memset(input2, 0, sizeof(input2));
    input2[0] = 0xAA;
    input2[1] = 2;
    memcpy(&input2[2], tail, sizeof(tail) - 1U);
    icy_metadata_init(&parser, 1, capture_title, &capture);
    assert(icy_metadata_feed(&parser, input2, sizeof(input2), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(strcmp(capture.title, "Rock'n'Roll") == 0);
}

/* hostingradio.ru sends an empty StreamTitle every few seconds between the
   real ones. Publishing it wiped the track a second after it appeared. */
static void test_an_empty_title_is_not_an_update(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    uint8_t audio[16] = {0};
    size_t audio_length = 0;
    static const char song[] = "StreamTitle='Artist - Track';";
    static const char nothing[] = "StreamTitle='';";
    uint8_t input[2 + 2 * 16];

    memset(input, 0, sizeof(input));
    input[0] = 0xAA;
    input[1] = 2;
    memcpy(&input[2], song, sizeof(song) - 1U);
    icy_metadata_init(&parser, 1, capture_title, &capture);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(capture.calls == 1);
    assert(strcmp(capture.title, "Artist - Track") == 0);

    memset(input, 0, sizeof(input));
    input[0] = 0xAA;
    input[1] = 2;
    memcpy(&input[2], nothing, sizeof(nothing) - 1U);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(capture.calls == 1);
    assert(strcmp(capture.title, "Artist - Track") == 0);

    /* And the next real one still gets through. */
    static const char next[] = "StreamTitle='Artist - Other';";
    memset(input, 0, sizeof(input));
    input[0] = 0xAA;
    input[1] = 2;
    memcpy(&input[2], next, sizeof(next) - 1U);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(capture.calls == 2);
    assert(strcmp(capture.title, "Artist - Other") == 0);
}

/* Bytes off the wire from online.olimpfm.ru:8000/olimp_mp3 on 2026-11-24: its
 * titles are UTF-8 and its icy-name header Windows-1251, on one connection. */
static void test_text_keeps_utf8_and_reads_cp1251(void)
{
    char out[64];
    static const char utf8[] = "\xd0\x9d\xd0\xb0\xd0\xbf\xd0\xbe\xd0\xb8 "
                               "\xd0\x9c\xd0\xb5\xd0\xbd\xd1\x8f";
    assert(icy_metadata_text_to_utf8(utf8, out, sizeof(out)) == strlen(utf8));
    assert(strcmp(out, utf8) == 0);

    static const char cp1251[] = "\xd0\xe0\xe4\xe8\xee \xce\xeb\xe8\xec\xef";
    (void)icy_metadata_text_to_utf8(cp1251, out, sizeof(out));
    assert(strcmp(out, "Радио Олимп") == 0);

    /* Too short to be Russian - Latin-1, as an ID3v1 tag would be read. */
    (void)icy_metadata_text_to_utf8("Caf\xe9", out, sizeof(out));
    assert(strcmp(out, "Café") == 0);

    (void)icy_metadata_text_to_utf8("Plain ASCII", out, sizeof(out));
    assert(strcmp(out, "Plain ASCII") == 0);

    /* The station name is 32 bytes on the device: a cut keeps whole letters. */
    char small[6];
    (void)icy_metadata_text_to_utf8(cp1251, small, sizeof(small));
    assert(strcmp(small, "Ра") == 0);
    (void)icy_metadata_text_to_utf8(utf8, small, sizeof(small));
    assert(strcmp(small, "На") == 0);
}

static void feed_title(icy_metadata_t *parser, const char *block)
{
    uint8_t input[1 + 1 + 16 * 16] = {0};
    uint8_t audio[4];
    size_t audio_length = 0;
    const size_t length = strlen(block);
    assert(length <= 16U * 16U);
    input[0] = 0xAA;
    input[1] = (uint8_t)((length + 15U) / 16U);
    memcpy(&input[2], block, length);
    assert(icy_metadata_feed(parser, input, 2U + (size_t)input[1] * 16U, audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
}

static void test_a_cp1251_title_reaches_the_screen_as_utf8(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    icy_metadata_init(&parser, 1, capture_title, &capture);
    feed_title(&parser, "StreamTitle='\xca\xe8\xed\xee - \xc3\xf0\xf3\xef\xef\xe0 "
                        "\xea\xf0\xee\xe2\xe8';");
    assert(capture.calls == 1);
    assert(strcmp(capture.title, "Кино - Группа крови") == 0);
}

/* A title longer than the buffer is cut through a letter before it is read;
 * the cut must not make the whole UTF-8 line look like Latin-1. */
static void test_a_long_utf8_title_stays_utf8(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    char block[16 * 16];
    size_t used = (size_t)snprintf(block, sizeof(block), "StreamTitle='x");
    while (used + 2U < 240U) {
        block[used++] = '\xd0';
        block[used++] = '\xaf';
    }
    block[used++] = '\'';
    block[used++] = ';';
    block[used] = '\0';
    icy_metadata_init(&parser, 1, capture_title, &capture);
    feed_title(&parser, block);
    assert(capture.calls == 1);
    assert(strncmp(capture.title, "x\xd0\xaf\xd0\xaf", 5) == 0);
    for (size_t index = 1U; capture.title[index] != '\0'; index += 2U) {
        assert(capture.title[index] == '\xd0' && capture.title[index + 1U] == '\xaf');
    }
}

static void test_the_stream_url_comes_with_the_title(void)
{
    icy_metadata_t parser;
    title_capture_t capture = {0};
    uint8_t audio[16] = {0};
    size_t audio_length = 0;
    static const char block[] =
        "StreamTitle='Pink Floyd - Have A Cigar';"
        "StreamUrl='http://img.radioparadise.com/covers/l/9815.jpg';";
    uint8_t input[1 + 1 + 112] = {0};
    input[0] = 0x11;
    input[1] = (uint8_t)((sizeof(input) - 2U) / 16U);
    memcpy(input + 2, block, sizeof(block) - 1U);
    icy_metadata_init(&parser, 1, capture_title, &capture);
    assert(icy_metadata_feed(&parser, input, sizeof(input), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(capture.calls == 1);
    assert(strcmp(capture.title, "Pink Floyd - Have A Cigar") == 0);
    assert(strcmp(parser.stream_url, "http://img.radioparadise.com/covers/l/9815.jpg") == 0);
    // A block without one leaves none behind.
    static const char plain[] = "StreamTitle='Kino - Krov';";
    uint8_t second[1 + 1 + 32] = {0};
    second[0] = 0x22;
    second[1] = 2;
    memcpy(second + 2, plain, sizeof(plain) - 1U);
    assert(icy_metadata_feed(&parser, second, sizeof(second), audio, sizeof(audio),
                             &audio_length) == ICY_METADATA_OK);
    assert(capture.calls == 2 && parser.stream_url[0] == '\0');
}

int main(void)
{
    test_the_stream_url_comes_with_the_title();
    test_passthrough_without_metadata();
    test_extracts_title_across_network_chunks();
    test_a_json_title_is_no_title();
    test_an_apostrophe_belongs_to_the_song();
    test_an_empty_title_is_not_an_update();
    test_empty_metadata_keeps_audio_alignment();
    test_text_keeps_utf8_and_reads_cp1251();
    test_a_cp1251_title_reaches_the_screen_as_utf8();
    test_a_long_utf8_title_stays_utf8();
    puts("icy_metadata tests passed");
    return 0;
}
