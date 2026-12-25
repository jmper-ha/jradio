#include "icy_metadata.h"

#include <stdbool.h>
#include <string.h>

#include "audio_tags.h"

/* Whether `text` reads as UTF-8. Overlong forms and surrogates fail it: a
 * Windows-1251 string can pass a looser check and would then stay garbled,
 * and so does a sequence the end cuts short: "Caf\xe9" is Latin-1, not a
 * UTF-8 letter with its tail missing. */
static bool icy_text_is_utf8(const uint8_t *text, size_t length)
{
    size_t index = 0U;
    while (index < length) {
        const uint8_t lead = text[index];
        size_t width;
        uint32_t code_point;
        if (lead < 0x80U) {
            ++index;
            continue;
        } else if (lead >= 0xC2U && lead <= 0xDFU) {
            width = 2U;
            code_point = lead & 0x1FU;
        } else if (lead >= 0xE0U && lead <= 0xEFU) {
            width = 3U;
            code_point = lead & 0x0FU;
        } else if (lead >= 0xF0U && lead <= 0xF4U) {
            width = 4U;
            code_point = lead & 0x07U;
        } else {
            return false;
        }
        for (size_t extra = 1U; extra < width; ++extra) {
            if (index + extra == length) return false;
            if ((text[index + extra] & 0xC0U) != 0x80U) return false;
            code_point = (code_point << 6) | (text[index + extra] & 0x3FU);
        }
        if ((width == 3U && code_point < 0x800U) || (width == 4U && code_point < 0x10000U) ||
            (code_point >= 0xD800U && code_point <= 0xDFFFU) || code_point > 0x10FFFFU) {
            return false;
        }
        index += width;
    }
    return true;
}

size_t icy_metadata_text_to_utf8(const char *input, char *output, size_t capacity)
{
    if (output == NULL || capacity == 0U) return 0U;
    output[0] = '\0';
    if (input == NULL) return 0U;
    const uint8_t *text = (const uint8_t *)input;
    const size_t length = strlen(input);
    return audio_tags_text_to_utf8(icy_text_is_utf8(text, length)
                                       ? AUDIO_TAGS_ENCODING_UTF8
                                       : AUDIO_TAGS_ENCODING_ISO8859_1,
                                   text, length, output, capacity);
}

// StreamUrl='...'; into the parser's own field, or nothing.
static void icy_metadata_take_url(icy_metadata_t *parser)
{
    static const char url_prefix[] = "StreamUrl='";
    parser->stream_url[0] = '\0';
    const char *url = strstr(parser->metadata, url_prefix);
    if (url == NULL) return;
    url += sizeof(url_prefix) - 1U;
    const char *end = strchr(url, '\'');
    if (end == NULL) return;
    const size_t length = (size_t)(end - url);
    if (length == 0U || length >= sizeof(parser->stream_url)) return;
    memcpy(parser->stream_url, url, length);
    parser->stream_url[length] = '\0';
}

static void icy_metadata_publish_title(icy_metadata_t *parser)
{
    static const char prefix[] = "StreamTitle='";
    char *value;
    const char *end;
    size_t length;
    char title[ICY_METADATA_TITLE_MAX_LEN];

    parser->metadata[parser->metadata_length] = '\0';
    // Before the title is cut out of the block in place, which ends it there.
    icy_metadata_take_url(parser);
    value = strstr(parser->metadata, prefix);
    if (value == NULL) {
        return;
    }
    value += sizeof(prefix) - 1U;
    /* The value ends at the apostrophe that closes it - the one the next
     * field's semicolon follows - and not at the first apostrophe in the
     * song's own name: strchr() here turned "I Know You're Leaving" into
     * "I Know You". A block whose StreamTitle is last carries no semicolon,
     * so the closing quote is then the last one in it; a title that itself
     * contains "';" is the one case this still cuts short. */
    end = strstr(value, "';");
    if (end == NULL) {
        end = strrchr(value, '\'');
    }
    if (end == NULL) {
        end = value + strlen(value);
    }

    length = (size_t)(end - value);
    if (length >= sizeof(title)) {
        length = sizeof(title) - 1U;
        /* Back to the start of a character, should the cut land inside a
         * UTF-8 one: a broken last letter would fail the check below and
         * read the whole line as Latin-1. In Windows-1251 the bytes stepped
         * over are Ё and ё at most, and only at the very end. */
        while (length > 0U && ((uint8_t)value[length] & 0xC0U) == 0x80U) {
            --length;
        }
    }
    /* Cut in the block itself, which is the parser's own and is filled
     * afresh for the next one, rather than in a second copy on the radio
     * task's stack. A Windows-1251 title doubles in UTF-8; the conversion
     * cuts it again, on a character. */
    value[length] = '\0';
    length = icy_metadata_text_to_utf8(value, title, sizeof(title));
    /* Trimmed of the line ends a broken server leaves in it, and dropped
     * when what is left is not a title at all: 101.ru sends
     * StreamTitle='{"status":1,"message":"Ok",...}\r\n0\r\n\r\n' - its
     * backend's own reply and a chunked terminator where the song should
     * be - and that is not something to put on a screen. A title never
     * begins with a brace or a bracket. */
    while (length > 0U && (title[length - 1U] == '\r' || title[length - 1U] == '\n' ||
                           title[length - 1U] == ' ')) {
        title[--length] = '\0';
    }
    const char *start = title;
    while (*start == ' ' || *start == '\r' || *start == '\n') ++start;
    if (*start == '{' || *start == '[') return;
    /* Nothing to say is not the same as "no song": hostingradio.ru sends an
     * empty StreamTitle every few seconds between the real ones, and
     * publishing it wiped the track off the screen a second after it
     * appeared, leaving the station's name. The last title stands until a
     * real one replaces it; the screen is cleared where it should be, when
     * a station starts or stops. */
    if (*start == '\0') return;
    if (parser->title_callback != NULL) {
        parser->title_callback(parser->title_context, start);
    }
}

void icy_metadata_init(icy_metadata_t *parser, size_t interval,
                       icy_metadata_title_callback_t title_callback, void *title_context)
{
    if (parser == NULL) {
        return;
    }

    memset(parser, 0, sizeof(*parser));
    parser->interval = interval;
    parser->audio_remaining = interval;
    parser->title_callback = title_callback;
    parser->title_context = title_context;
}

icy_metadata_result_t icy_metadata_feed(icy_metadata_t *parser, const uint8_t *input,
                                        size_t input_length, uint8_t *audio_output,
                                        size_t audio_capacity, size_t *audio_length)
{
    size_t input_index;
    size_t output_index = 0;

    if (parser == NULL || input == NULL || audio_output == NULL || audio_length == NULL) {
        return ICY_METADATA_INVALID_ARG;
    }

    for (input_index = 0; input_index < input_length; ++input_index) {
        uint8_t byte = input[input_index];

        if (parser->interval == 0U) {
            if (output_index == audio_capacity) {
                return ICY_METADATA_OUTPUT_TOO_SMALL;
            }
            audio_output[output_index++] = byte;
            continue;
        }

        if (parser->audio_remaining > 0U) {
            if (output_index == audio_capacity) {
                return ICY_METADATA_OUTPUT_TOO_SMALL;
            }
            audio_output[output_index++] = byte;
            parser->audio_remaining--;
            continue;
        }

        if (parser->metadata_remaining == 0U) {
            parser->metadata_remaining = (size_t)byte * 16U;
            parser->metadata_length = 0U;
            if (parser->metadata_remaining == 0U) {
                parser->audio_remaining = parser->interval;
            }
            continue;
        }

        if (parser->metadata_length < ICY_METADATA_BLOCK_MAX_LEN) {
            parser->metadata[parser->metadata_length++] = (char)byte;
        }
        parser->metadata_remaining--;
        if (parser->metadata_remaining == 0U) {
            icy_metadata_publish_title(parser);
            parser->audio_remaining = parser->interval;
        }
    }

    *audio_length = output_index;
    return ICY_METADATA_OK;
}
