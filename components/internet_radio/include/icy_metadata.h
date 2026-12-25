#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ICY_METADATA_TITLE_MAX_LEN 192
#define ICY_METADATA_URL_MAX_LEN 192
#define ICY_METADATA_BLOCK_MAX_LEN (255U * 16U)

typedef enum {
    ICY_METADATA_OK = 0,
    ICY_METADATA_INVALID_ARG,
    ICY_METADATA_OUTPUT_TOO_SMALL,
} icy_metadata_result_t;

typedef void (*icy_metadata_title_callback_t)(void *context, const char *title);

typedef struct {
    size_t interval;
    size_t audio_remaining;
    size_t metadata_remaining;
    size_t metadata_length;
    icy_metadata_title_callback_t title_callback;
    void *title_context;
    /* The block's StreamUrl, set before the title callback runs and empty
     * when the block had none: Radio Paradise names the song's cover there
     * (radio_cover.h). Too long for this is the same as none. */
    char stream_url[ICY_METADATA_URL_MAX_LEN];
    char metadata[ICY_METADATA_BLOCK_MAX_LEN + 1U];
} icy_metadata_t;

void icy_metadata_init(icy_metadata_t *parser, size_t interval,
                       icy_metadata_title_callback_t title_callback, void *title_context);

/* Copies a string the stream sent - a title, the icy-name header - into
 * `output` as UTF-8 and returns its length. ICY says nothing about the
 * character set, so each server sends whatever its operator saved:
 * online.olimpfm.ru sends its titles in UTF-8 and its icy-name in
 * Windows-1251 on the same connection. Valid UTF-8 is kept as it is; anything
 * else is read the way ID3v1 tags are, as Windows-1251 when it looks like
 * Russian and as Latin-1 otherwise. Truncation stops on a character
 * boundary. Always terminates when `capacity` is non-zero. */
size_t icy_metadata_text_to_utf8(const char *input, char *output, size_t capacity);

icy_metadata_result_t icy_metadata_feed(icy_metadata_t *parser, const uint8_t *input,
                                        size_t input_length, uint8_t *audio_output,
                                        size_t audio_capacity, size_t *audio_length);

#ifdef __cplusplus
}
#endif
