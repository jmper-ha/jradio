#include "radio_cover.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#define WORDS_MAX 12U
#define WORD_MAX 32U

static void copy_trimmed(char *out, size_t size, const char *from, size_t length)
{
    while (length > 0U && (*from == ' ' || *from == '\t')) {
        ++from;
        --length;
    }
    while (length > 0U && (from[length - 1U] == ' ' || from[length - 1U] == '\t')) --length;
    if (length >= size) length = size - 1U;
    memcpy(out, from, length);
    out[length] = '\0';
}

// Leaves out "(...)" and "[...]" with the space before them.
static void drop_brackets(char *text)
{
    char *write = text;
    int depth = 0;
    for (const char *read = text; *read != '\0'; ++read) {
        if (*read == '(' || *read == '[') {
            ++depth;
            continue;
        }
        if ((*read == ')' || *read == ']') && depth > 0) {
            --depth;
            continue;
        }
        if (depth == 0) *write++ = *read;
    }
    *write = '\0';
    size_t length = strlen(text);
    while (length > 0U && text[length - 1U] == ' ') text[--length] = '\0';
}

bool radio_cover_tuner_line(char *line, size_t size, const char *radiotext)
{
    if (line == NULL || size == 0U || radiotext == NULL) return false;
    radio_cover_query_t query;
    if (!radio_cover_split(radiotext, &query)) return false;
    const size_t had = strlen(line);
    const size_t now = strlen(radiotext);
    const size_t shorter = had < now ? had : now;
    if (had > 0U && strncmp(line, radiotext, shorter) == 0) return false;
    snprintf(line, size, "%s", radiotext);
    return true;
}

bool radio_cover_split(const char *title, radio_cover_query_t *query)
{
    if (title == NULL || query == NULL) return false;
    // A hyphen, an en dash or an em dash, with a space either side.
    static const char *const k_dashes[] = {" - ", " \xE2\x80\x93 ", " \xE2\x80\x94 "};
    const char *dash = NULL;
    size_t dash_length = 0U;
    for (size_t i = 0U; i < sizeof(k_dashes) / sizeof(k_dashes[0]); ++i) {
        const char *found = strstr(title, k_dashes[i]);
        if (found != NULL && (dash == NULL || found < dash)) {
            dash = found;
            dash_length = strlen(k_dashes[i]);
        }
    }
    if (dash == NULL) return false;
    copy_trimmed(query->artist, sizeof(query->artist), title, (size_t)(dash - title));
    const char *rest = dash + dash_length;
    copy_trimmed(query->track, sizeof(query->track), rest, strlen(rest));
    drop_brackets(query->artist);
    drop_brackets(query->track);
    return query->artist[0] != '\0' && query->track[0] != '\0';
}

static size_t append(char *out, size_t size, size_t at, const char *text)
{
    const size_t length = strlen(text);
    if (at + length >= size) return size;
    memcpy(out + at, text, length + 1U);
    return at + length;
}

static size_t append_encoded(char *out, size_t size, size_t at, const char *text)
{
    static const char k_hex[] = "0123456789ABCDEF";
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0' && at < size; ++c) {
        const bool plain = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                           (*c >= '0' && *c <= '9') || *c == '-' || *c == '_' || *c == '.' ||
                           *c == '~';
        if (plain) {
            if (at + 1U >= size) return size;
            out[at++] = (char)*c;
        } else {
            if (at + 3U >= size) return size;
            out[at++] = '%';
            out[at++] = k_hex[*c >> 4];
            out[at++] = k_hex[*c & 0x0FU];
        }
        out[at] = '\0';
    }
    return at;
}

size_t radio_cover_search_path(const radio_cover_query_t *query, char *out, size_t size)
{
    if (query == NULL || out == NULL || size == 0U) return 0U;
    out[0] = '\0';
    size_t at = append(out, size, 0U, "/search?q=");
    at = at < size ? append_encoded(out, size, at, query->artist) : size;
    at = at < size ? append(out, size, at, "%20") : size;
    at = at < size ? append_encoded(out, size, at, query->track) : size;
    at = at < size ? append(out, size, at, "&limit=5") : size;
    if (at >= size) {
        out[0] = '\0';
        return 0U;
    }
    return at;
}

/* Latin letters U+00C0..U+017F without their marks: a station in capitals
 * writes "JACQUES HELIAN" for the catalogue's "Jacques Hélian". A space is a
 * sign (×, ÷), not a letter. */
static const char k_latin_base[] =
    "aaaaaaaceeeeiiiidnooooo ouuuuytsaaaaaaaceeeeiiiidnooooo ouuuuyty"
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllll"
    "nnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";

/* The next character of `text`, lower-cased, as UTF-8 into `out` - Latin and
 * Cyrillic, with Ё as Е, since stations write either, and Latin's marks
 * left off; other letters as they are. Zero bytes for a character that is not a letter or a digit, which
 * ends a word. Returns how far it read. */
static size_t fold(const unsigned char *text, unsigned char out[2], size_t *out_length)
{
    const unsigned char c = text[0];
    if (c < 0x80U) {
        *out_length = 0U;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            out[0] = c;
            *out_length = 1U;
        } else if (c >= 'A' && c <= 'Z') {
            out[0] = (unsigned char)(c + 32U);
            *out_length = 1U;
        }
        return 1U;
    }
    if ((c & 0xE0U) == 0xC0U && (text[1] & 0xC0U) == 0x80U) {
        unsigned code = ((unsigned)(c & 0x1FU) << 6) | (text[1] & 0x3FU);
        if (code == 0x401U || code == 0x451U) code = 0x435U;
        else if (code >= 0x410U && code <= 0x42FU) code += 0x20U;
        // Punctuation from Latin-1's upper half - «», the middle dot - ends a word too.
        if (code < 0xC0U) {
            *out_length = 0U;
            return 2U;
        }
        if (code < 0x180U) {
            const char plain = k_latin_base[code - 0xC0U];
            *out_length = plain == ' ' ? 0U : 1U;
            out[0] = (unsigned char)plain;
            return 2U;
        }
        out[0] = (unsigned char)(0xC0U | (code >> 6));
        out[1] = (unsigned char)(0x80U | (code & 0x3FU));
        *out_length = 2U;
        return 2U;
    }
    // Anything longer: a dash, a quote, an emoji - between words.
    size_t skip = 1U;
    while ((text[skip] & 0xC0U) == 0x80U) ++skip;
    *out_length = 0U;
    return skip;
}

/* A combining mark, U+0300..U+036F, and its length: Deezer writes "чёрного"
 * as "че" and a diaeresis (U+0308), which is the same word as the station's
 * "ЧЕРНОГО" and must not end it or be a letter of it. */
static size_t combining_mark(const unsigned char *text)
{
    if ((text[0] == 0xCCU && text[1] >= 0x80U && text[1] <= 0xBFU) ||
        (text[0] == 0xCDU && text[1] >= 0x80U && text[1] <= 0xAFU)) {
        return 2U;
    }
    return 0U;
}

/* A breve after и is й written in two (Apple's "Третий"), not a mark to
 * leave off: put back together in the `length` bytes already written. */
static void join_breve(const unsigned char *mark, char *written, size_t length)
{
    if (mark[0] == 0xCCU && mark[1] == 0x86U && length >= 2U &&
        (unsigned char)written[length - 2U] == 0xD0U &&
        (unsigned char)written[length - 1U] == 0xB8U) {
        written[length - 1U] = (char)0xB9U;
    }
}

typedef struct {
    char word[WORDS_MAX][WORD_MAX];
    size_t count;
} words_t;

// The words, "the" left out: "THE JAMES TAYLOR QUARTET" is "James Taylor Quartet".
static void split_words(const char *text, words_t *words)
{
    words->count = 0U;
    char current[WORD_MAX];
    size_t length = 0U;
    const unsigned char *at = (const unsigned char *)text;
    for (;;) {
        unsigned char folded[2];
        size_t folded_length = 0U;
        const bool end = *at == '\0';
        if (!end && combining_mark(at) > 0U) {
            join_breve(at, current, length);
            at += combining_mark(at);
            continue;
        }
        if (!end) at += fold(at, folded, &folded_length);
        if (folded_length > 0U) {
            if (length + folded_length < WORD_MAX) {
                memcpy(current + length, folded, folded_length);
                length += folded_length;
            }
            continue;
        }
        if (length > 0U) {
            current[length] = '\0';
            if (strcmp(current, "the") != 0 && words->count < WORDS_MAX) {
                memcpy(words->word[words->count++], current, length + 1U);
            }
            length = 0U;
        }
        if (end) return;
    }
}

/* Letters, not bytes: a Cyrillic one is two. */
static size_t letters(const char *text)
{
    size_t count = 0U;
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0'; ++c) {
        if ((*c & 0xC0U) != 0x80U) ++count;
    }
    return count;
}

/* One word the other with a letter more at the end, four letters at least:
 * the station's "GEORGE GUÉTARY" is the catalogue's "Georges Guétary". */
static bool one_letter_longer(const char *a, const char *b)
{
    const size_t la = letters(a);
    const size_t lb = letters(b);
    const char *shorter = la < lb ? a : b;
    const char *longer = la < lb ? b : a;
    const size_t ls = la < lb ? la : lb;
    return ls >= 4U && (la > lb ? la - lb : lb - la) == 1U &&
           strncmp(longer, shorter, strlen(shorter)) == 0;
}

static bool contains(const words_t *words, const char *word)
{
    for (size_t i = 0U; i < words->count; ++i) {
        if (strcmp(words->word[i], word) == 0 || one_letter_longer(words->word[i], word)) {
            return true;
        }
    }
    return false;
}

static bool starts_one(const words_t *words, const char *prefix)
{
    const size_t length = strlen(prefix);
    for (size_t i = 0U; i < words->count; ++i) {
        if (strncmp(words->word[i], prefix, length) == 0) return true;
    }
    return false;
}

/* `cut` lets the last of `small` be the start of a word of `large`: a station
 * cuts the artist short at its field's length, "I Love You But I've Chosen
 * Dar" for "...Darkness". Only after another whole word and three bytes of
 * this one, so "Kin" is not "Kino". */
static bool subset(const words_t *small, const words_t *large, bool cut)
{
    if (small->count == 0U) return false;
    for (size_t i = 0U; i < small->count; ++i) {
        if (contains(large, small->word[i])) continue;
        const bool last = i + 1U == small->count;
        if (!(cut && last && i > 0U && strlen(small->word[i]) >= 3U &&
              starts_one(large, small->word[i]))) {
            return false;
        }
    }
    return true;
}

/* A word's consonants in Latin letters, for a name the line writes in one
 * alphabet and the catalogue in the other: iTunes has "Valeriy Leontiev"
 * for the station's "ЛЕОНТЬЕВ, ВАЛЕРИЙ", and the ways of writing Russian in
 * Latin differ mostly in the vowels and in й - so both come to "vlr lntv".
 * Digraphs are folded the same way on both sides (kh and х to h, w to v,
 * a c that is not ch to k). */
static void skeleton(const char *word, char *out, size_t size)
{
    // Cyrillic а..я, as U+0430..U+044F; "" for a vowel or a sign.
    static const char *const k_cyrillic[32] = {
        "",  "b", "v", "g", "d", "", "zh", "z", "", "", "k", "l", "m", "n", "", "p",
        "r", "s", "t", "",  "f", "h", "ts", "ch", "sh", "shch", "", "", "", "", "", ""};
    size_t length = 0U;
    out[0] = '\0';
    for (const unsigned char *c = (const unsigned char *)word; *c != '\0';) {
        const char *piece = "";
        char one[2] = {0, 0};
        if (c[0] == 0xD0U && c[1] >= 0xB0U && c[1] <= 0xBFU) {
            piece = k_cyrillic[c[1] - 0xB0U];
            c += 2;
        } else if (c[0] == 0xD1U && c[1] >= 0x80U && c[1] <= 0x8FU) {
            piece = k_cyrillic[c[1] - 0x80U + 16U];
            c += 2;
        } else if (c[0] < 0x80U) {
            const char ch = (char)c[0];
            ++c;
            if (ch == 'k' && *c == 'h') {
                ++c;
                one[0] = 'h';
            } else if (ch == 'c' && *c == 'h') {
                ++c;
                piece = "ch";
            } else if (ch == 'w') {
                one[0] = 'v';
            } else if (ch == 'q' || ch == 'c') {
                one[0] = 'k';
            } else if (ch == 'x') {
                piece = "ks";
            } else if (strchr("aeiouyj", ch) == NULL) {
                one[0] = ch;
            }
            if (one[0] != '\0') piece = one;
        } else {
            // Neither alphabet: no skeleton to compare.
            out[0] = '\0';
            return;
        }
        const size_t n = strlen(piece);
        if (length + n + 1U > size) break;
        memcpy(out + length, piece, n);
        length += n;
        out[length] = '\0';
    }
}

static bool has_cyrillic(const char *text)
{
    for (const unsigned char *c = (const unsigned char *)text; *c != '\0'; ++c) {
        if (*c == 0xD0U || *c == 0xD1U) return true;
    }
    return false;
}

static void skeleton_words(words_t *words)
{
    size_t kept = 0U;
    for (size_t i = 0U; i < words->count; ++i) {
        char bones[WORD_MAX];
        skeleton(words->word[i], bones, sizeof(bones));
        if (bones[0] != '\0') memcpy(words->word[kept++], bones, strlen(bones) + 1U);
    }
    words->count = kept;
}

/* Either side's words all in the other's: "Bukatara / Khaynus" is Deezer's
 * "Bukatara", and the order of a name does not matter. Or else the line's
 * first artist, up to a "/", "&" or ",", all in the answer: "Coopex / Donovan's
 * Playground / Lari, Britt" is iTunes' "Coopex, Donovan's Playground, Lujavo
 * & Britt" - the title has to be the same as well, which is what keeps that
 * from taking any song by Coopex. */
static bool same_artist(const char *line, const char *answer)
{
    words_t a;
    words_t b;
    split_words(line, &a);
    split_words(answer, &b);
    if (subset(&a, &b, true) || subset(&b, &a, false)) return true;
    if (has_cyrillic(line) != has_cyrillic(answer)) {
        words_t sa = a;
        words_t sb = b;
        skeleton_words(&sa);
        skeleton_words(&sb);
        if (subset(&sa, &sb, false) || subset(&sb, &sa, false)) return true;
    }
    const size_t first = strcspn(line, RADIO_COVER_ARTIST_BREAKS);
    if (line[first] == '\0') return false;
    char lead[RADIO_COVER_TEXT_MAX];
    snprintf(lead, sizeof(lead), "%.*s", (int)first, line);
    split_words(lead, &a);
    if (subset(&a, &b, false)) return true;
    // "ВЕТЛИЦКАЯ" glued to the next name, against Deezer's "Natalia Vetlitskaya".
    if (has_cyrillic(lead) == has_cyrillic(answer)) return false;
    skeleton_words(&a);
    skeleton_words(&b);
    return subset(&a, &b, false);
}

// The title's letters and digits run together, lower-cased.
static void squeeze(const char *text, char *out, size_t size)
{
    char copy[RADIO_COVER_TEXT_MAX * 2U];
    snprintf(copy, sizeof(copy), "%s", text);
    drop_brackets(copy);
    size_t length = 0U;
    const unsigned char *at = (const unsigned char *)copy;
    while (*at != '\0') {
        unsigned char folded[2];
        size_t folded_length = 0U;
        if (combining_mark(at) > 0U) {
            join_breve(at, out, length);
            at += combining_mark(at);
            continue;
        }
        at += fold(at, folded, &folded_length);
        if (folded_length > 0U && length + folded_length < size) {
            memcpy(out + length, folded, folded_length);
            length += folded_length;
        }
    }
    out[length] = '\0';
}

/* The same from the start, as far as the shorter goes and at least three
 * letters of it: Deezer's "Regarde-toi Paname" is the line's "Regarde-Toi
 * Paname", and a title the station cut short still matches. */
static bool same_title(const char *line, const char *answer)
{
    char a[RADIO_COVER_TEXT_MAX * 2U];
    char b[RADIO_COVER_TEXT_MAX * 2U];
    squeeze(line, a, sizeof(a));
    squeeze(answer, b, sizeof(b));
    const size_t la = strlen(a);
    const size_t lb = strlen(b);
    const size_t shorter = la < lb ? la : lb;
    // Three letters, not bytes: "Ты" is four bytes and no title's start.
    return letters(la < lb ? a : b) >= 3U && memcmp(a, b, shorter) == 0;
}

static bool hex_id(const char *text)
{
    if (text == NULL || strlen(text) != RADIO_COVER_ID_LEN) return false;
    for (const char *c = text; *c != '\0'; ++c) {
        if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f'))) return false;
    }
    return true;
}

/* Deezer's answer is read here by hand rather than through cJSON: cJSON took
 * 24 KB for one 13 KB answer, all of it in pieces under the 256 bytes that
 * stay in internal RAM - more than there is beside a playing stream. This
 * reads the three fields it wants in one pass and allocates nothing. */
typedef struct {
    const char *at;
    const char *end;
} cursor_t;

#define JSON_DEPTH_MAX 16

static void skip_space(cursor_t *c)
{
    while (c->at < c->end && (*c->at == ' ' || *c->at == '\n' || *c->at == '\r' || *c->at == '\t')) {
        ++c->at;
    }
}

static bool next_is(cursor_t *c, char expected)
{
    skip_space(c);
    if (c->at >= c->end || *c->at != expected) return false;
    ++c->at;
    return true;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex4(cursor_t *c, unsigned *value)
{
    if (c->end - c->at < 4) return false;
    unsigned v = 0U;
    for (int i = 0; i < 4; ++i) {
        const int d = hex_digit(c->at[i]);
        if (d < 0) return false;
        v = (v << 4) | (unsigned)d;
    }
    c->at += 4;
    *value = v;
    return true;
}

static void put_byte(char *out, size_t size, size_t *length, unsigned char byte)
{
    if (out != NULL && *length + 1U < size) out[(*length)++] = (char)byte;
}

/* A string, \u escapes and all - Deezer writes every Cyrillic letter as
 * one - into `out` as UTF-8, cut short when it does not fit. NULL skips. */
static bool read_string(cursor_t *c, char *out, size_t size)
{
    if (!next_is(c, '"')) return false;
    size_t length = 0U;
    while (c->at < c->end) {
        const char ch = *c->at++;
        if (ch == '"') {
            if (out != NULL && size > 0U) out[length] = '\0';
            return true;
        }
        if (ch != '\\') {
            put_byte(out, size, &length, (unsigned char)ch);
            continue;
        }
        if (c->at >= c->end) return false;
        const char escape = *c->at++;
        unsigned code = 0U;
        switch (escape) {
        case 'n': code = '\n'; break;
        case 't': code = '\t'; break;
        case 'r': code = '\r'; break;
        case 'b': code = '\b'; break;
        case 'f': code = '\f'; break;
        case 'u':
            if (!hex4(c, &code)) return false;
            // A pair for a character past the first plane, an emoji in a title.
            if (code >= 0xD800U && code <= 0xDBFFU && c->end - c->at >= 6 && c->at[0] == '\\' &&
                c->at[1] == 'u') {
                cursor_t low = {c->at + 2, c->end};
                unsigned second = 0U;
                if (hex4(&low, &second) && second >= 0xDC00U && second <= 0xDFFFU) {
                    code = 0x10000U + ((code - 0xD800U) << 10) + (second - 0xDC00U);
                    c->at = low.at;
                }
            }
            break;
        default: code = (unsigned char)escape; break;
        }
        if (code < 0x80U) {
            put_byte(out, size, &length, (unsigned char)code);
        } else if (code < 0x800U) {
            put_byte(out, size, &length, (unsigned char)(0xC0U | (code >> 6)));
            put_byte(out, size, &length, (unsigned char)(0x80U | (code & 0x3FU)));
        } else if (code < 0x10000U) {
            put_byte(out, size, &length, (unsigned char)(0xE0U | (code >> 12)));
            put_byte(out, size, &length, (unsigned char)(0x80U | ((code >> 6) & 0x3FU)));
            put_byte(out, size, &length, (unsigned char)(0x80U | (code & 0x3FU)));
        } else {
            put_byte(out, size, &length, (unsigned char)(0xF0U | (code >> 18)));
            put_byte(out, size, &length, (unsigned char)(0x80U | ((code >> 12) & 0x3FU)));
            put_byte(out, size, &length, (unsigned char)(0x80U | ((code >> 6) & 0x3FU)));
            put_byte(out, size, &length, (unsigned char)(0x80U | (code & 0x3FU)));
        }
    }
    return false;
}

static bool skip_value(cursor_t *c, int depth)
{
    if (depth > JSON_DEPTH_MAX) return false;
    skip_space(c);
    if (c->at >= c->end) return false;
    const char first = *c->at;
    if (first == '"') return read_string(c, NULL, 0U);
    if (first == '{' || first == '[') {
        const char close = first == '{' ? '}' : ']';
        ++c->at;
        if (next_is(c, close)) return true;
        for (;;) {
            if (first == '{' && (!read_string(c, NULL, 0U) || !next_is(c, ':'))) return false;
            if (!skip_value(c, depth + 1)) return false;
            if (next_is(c, ',')) continue;
            return next_is(c, close);
        }
    }
    // A number, true, false or null: up to whatever ends it.
    const char *start = c->at;
    while (c->at < c->end && *c->at != ',' && *c->at != '}' && *c->at != ']' && *c->at != ' ' &&
           *c->at != '\n' && *c->at != '\r' && *c->at != '\t') {
        ++c->at;
    }
    return c->at > start;
}

/* An object's one string field, `key`, into `out`; the rest skipped. */
static bool object_field(cursor_t *c, const char *key, char *out, size_t size)
{
    if (!next_is(c, '{')) return false;
    if (next_is(c, '}')) return true;
    char name[24];
    for (;;) {
        if (!read_string(c, name, sizeof(name)) || !next_is(c, ':')) return false;
        skip_space(c);
        if (strcmp(name, key) == 0 && c->at < c->end && *c->at == '"') {
            if (!read_string(c, out, size)) return false;
        } else if (!skip_value(c, 1)) {
            return false;
        }
        if (next_is(c, ',')) continue;
        return next_is(c, '}');
    }
}

/* Where a catalogue keeps the three fields in each of its answers. Deezer
 * nests the artist's name and the picture one object down; iTunes has them
 * all at the top, which is a NULL `*_object`. */
typedef struct {
    const char *list;
    const char *title;
    const char *artist_object;
    const char *artist;
    const char *picture_object;
    const char *picture;
    // The song's length, in units of `length_ms` milliseconds.
    const char *length;
    unsigned length_ms;
} catalogue_t;

static const catalogue_t k_deezer = {"data",  "title",     "artist",   "name",
                                     "album", "md5_image", "duration", 1000U};
static const catalogue_t k_itunes = {"results", "trackName",     NULL,          "artistName",
                                     NULL,      "artworkUrl100", "trackTimeMillis", 1U};

typedef struct {
    char title[RADIO_COVER_TEXT_MAX];
    char artist[RADIO_COVER_TEXT_MAX];
    char picture[RADIO_COVER_URL_MAX];
    uint32_t length_ms;
} answer_t;

static bool read_number(cursor_t *c, double *value);

static bool read_field(cursor_t *c, const char *object, char *out, size_t size,
                       const char *field)
{
    if (object == NULL) return c->at < c->end && *c->at == '"' ? read_string(c, out, size)
                                                              : skip_value(c, 1);
    return c->at < c->end && *c->at == '{' ? object_field(c, field, out, size) : skip_value(c, 1);
}

static bool read_answer(cursor_t *c, const catalogue_t *catalogue, answer_t *answer)
{
    answer->title[0] = answer->artist[0] = answer->picture[0] = '\0';
    answer->length_ms = 0U;
    if (!next_is(c, '{')) return false;
    if (next_is(c, '}')) return true;
    char name[24];
    for (;;) {
        if (!read_string(c, name, sizeof(name)) || !next_is(c, ':')) return false;
        skip_space(c);
        const char *artist_key =
            catalogue->artist_object != NULL ? catalogue->artist_object : catalogue->artist;
        const char *picture_key =
            catalogue->picture_object != NULL ? catalogue->picture_object : catalogue->picture;
        bool read = true;
        if (strcmp(name, catalogue->title) == 0) {
            read = read_field(c, NULL, answer->title, sizeof(answer->title), NULL);
        } else if (strcmp(name, artist_key) == 0) {
            read = read_field(c, catalogue->artist_object, answer->artist, sizeof(answer->artist),
                              catalogue->artist);
        } else if (strcmp(name, picture_key) == 0) {
            read = read_field(c, catalogue->picture_object, answer->picture,
                              sizeof(answer->picture), catalogue->picture);
        } else if (strcmp(name, catalogue->length) == 0 && c->at < c->end &&
                   ((*c->at >= '0' && *c->at <= '9'))) {
            double value = 0.0;
            read = read_number(c, &value);
            value *= catalogue->length_ms;
            // Not a song of under ten seconds, nor one over an hour.
            if (value >= 10000.0 && value <= 3600000.0) answer->length_ms = (uint32_t)value;
        } else {
            read = skip_value(c, 1);
        }
        if (!read) return false;
        if (next_is(c, ',')) continue;
        return next_is(c, '}');
    }
}

#define LONE_TITLE_LETTERS_MIN 15U

/* The whole title, and a long one: for the catalogue's only answer, whose
 * artist may be another name for the same song - the station credits
 * "НИКОЛЬСКИЙ, КОНСТАНТИН" with "Когда поймешь умом", Yandex the band he
 * sang it in, Воскресение. Agreed with Ден, 2026-12-25, knowing it can now
 * and then be another performer's cover of the song. A short or common
 * title brings many answers, which is what keeps this from it. */
static bool same_long_title(const char *line, const char *answer)
{
    char a[RADIO_COVER_TEXT_MAX * 2U];
    char b[RADIO_COVER_TEXT_MAX * 2U];
    squeeze(line, a, sizeof(a));
    squeeze(answer, b, sizeof(b));
    return letters(a) >= LONE_TITLE_LETTERS_MIN && strcmp(a, b) == 0;
}

static bool is_the_lone_song(const answer_t *answer, const radio_cover_query_t *query)
{
    return answer->title[0] != '\0' && (same_long_title(query->track, answer->title) ||
                                         same_long_title(query->artist, answer->title));
}

/* Every word of the line's title in the catalogue's, for a station that
 * shortens it: Дорога.FM's "БОКСЕР" for Высоцкий's "Сентиментальный боксёр".
 * Only once the artist has matched, and only for five letters or more, so a
 * bare "Ты" does not take any of an artist's songs that has the word. */
static bool title_within(const char *line, const char *answer)
{
    char copy[RADIO_COVER_TEXT_MAX * 2U];
    snprintf(copy, sizeof(copy), "%s", line);
    drop_brackets(copy);
    char squeezed[RADIO_COVER_TEXT_MAX * 2U];
    squeeze(copy, squeezed, sizeof(squeezed));
    if (letters(squeezed) < 5U) return false;
    words_t a;
    words_t b;
    split_words(copy, &a);
    split_words(answer, &b);
    return subset(&a, &b, false);
}

static bool title_matches(const char *line, const char *answer)
{
    return same_title(line, answer) || title_within(line, answer);
}

static bool is_the_song(const answer_t *answer, const radio_cover_query_t *query)
{
    if (answer->title[0] == '\0' || answer->artist[0] == '\0') return false;
    return (same_artist(query->artist, answer->artist) && title_matches(query->track, answer->title)) ||
           (same_artist(query->track, answer->artist) && title_matches(query->artist, answer->title));
}

/* The picture field of the first answer that is the song and whose picture
 * `valid` accepts. */
static bool pick(const char *json, size_t length, const radio_cover_query_t *query,
                 const catalogue_t *catalogue, bool (*valid)(const char *), char *out,
                 size_t size, uint32_t *length_ms)
{
    if (json == NULL || query == NULL || out == NULL || size == 0U) return false;
    if (length_ms != NULL) *length_ms = 0U;
    cursor_t c = {json, json + length};
    if (!next_is(&c, '{')) return false;
    if (next_is(&c, '}')) return false;
    char name[24];
    for (;;) {
        if (!read_string(&c, name, sizeof(name)) || !next_is(&c, ':')) return false;
        skip_space(&c);
        if (strcmp(name, catalogue->list) == 0 && c.at < c.end && *c.at == '[') {
            ++c.at;
            if (next_is(&c, ']')) return false;
            answer_t first;
            size_t count = 0U;
            for (;;) {
                answer_t answer;
                if (!read_answer(&c, catalogue, &answer)) return false;
                if (count++ == 0U) first = answer;
                if (valid(answer.picture) && is_the_song(&answer, query)) {
                    if (strlen(answer.picture) >= size) return false;
                    snprintf(out, size, "%s", answer.picture);
                    if (length_ms != NULL) *length_ms = answer.length_ms;
                    return true;
                }
                if (next_is(&c, ',')) continue;
                break;
            }
            if (count != 1U || !valid(first.picture) || !is_the_lone_song(&first, query) ||
                strlen(first.picture) >= size) {
                return false;
            }
            snprintf(out, size, "%s", first.picture);
            if (length_ms != NULL) *length_ms = first.length_ms;
            return true;
        }
        if (!skip_value(&c, 1)) return false;
        if (!next_is(&c, ',')) return false;
    }
}

bool radio_cover_lead_query(const radio_cover_query_t *query, radio_cover_query_t *lead)
{
    if (query == NULL || lead == NULL) return false;
    const size_t first = strcspn(query->artist, RADIO_COVER_ARTIST_BREAKS);
    if (query->artist[first] == '\0') return false;
    copy_trimmed(lead->artist, sizeof(lead->artist), query->artist, first);
    snprintf(lead->track, sizeof(lead->track), "%s", query->track);
    return lead->artist[0] != '\0';
}

bool radio_cover_matches_lone(const radio_cover_query_t *query, const char *title)
{
    if (query == NULL || title == NULL) return false;
    answer_t answer;
    snprintf(answer.title, sizeof(answer.title), "%s", title);
    return is_the_lone_song(&answer, query);
}

bool radio_cover_matches(const radio_cover_query_t *query, const char *artist,
                         const char *title)
{
    if (query == NULL || artist == NULL || title == NULL) return false;
    answer_t answer;
    snprintf(answer.artist, sizeof(answer.artist), "%s", artist);
    snprintf(answer.title, sizeof(answer.title), "%s", title);
    return is_the_song(&answer, query);
}

bool radio_cover_pick(const char *json, size_t length, const radio_cover_query_t *query,
                      char *id, size_t id_size, uint32_t *length_ms)
{
    if (id_size <= RADIO_COVER_ID_LEN) return false;
    return pick(json, length, query, &k_deezer, hex_id, id, id_size, length_ms);
}

static const char k_itunes_prefix[] = "https://is";
static const char k_itunes_size[] = "/100x100bb.jpg";

/* Apple's artwork, which comes as https://isN-ssl.mzstatic.com/.../100x100bb.jpg:
 * the size is the file name, and the same host answers plain HTTP. */
static bool itunes_picture(const char *url)
{
    if (url == NULL || strncmp(url, k_itunes_prefix, sizeof(k_itunes_prefix) - 1U) != 0) {
        return false;
    }
    const char *host_end = strchr(url + 8, '/');
    const size_t length = strlen(url);
    if (host_end == NULL || length < sizeof(k_itunes_size) - 1U ||
        strcmp(url + length - (sizeof(k_itunes_size) - 1U), k_itunes_size) != 0) {
        return false;
    }
    static const char k_host[] = ".mzstatic.com";
    const size_t host_length = (size_t)(host_end - url);
    if (host_length < sizeof(k_host) - 1U ||
        memcmp(host_end - (sizeof(k_host) - 1U), k_host, sizeof(k_host) - 1U) != 0) {
        return false;
    }
    for (const char *c = url; *c != '\0'; ++c) {
        if (*c <= ' ' || *c == '"' || *c == '\\' || (unsigned char)*c >= 0x7FU) return false;
    }
    return true;
}

size_t radio_cover_itunes_search_path(const radio_cover_query_t *query, char *out, size_t size)
{
    if (query == NULL || out == NULL || size == 0U) return 0U;
    out[0] = '\0';
    size_t at = append(out, size, 0U, "/search?term=");
    at = at < size ? append_encoded(out, size, at, query->artist) : size;
    at = at < size ? append(out, size, at, "%20") : size;
    at = at < size ? append_encoded(out, size, at, query->track) : size;
    at = at < size ? append(out, size, at, "&media=music&entity=song&limit=5") : size;
    /* A Russian line asks Apple's Russian store: it has far more of that
     * music, and writes the names in Cyrillic, as the stations do. Tried on
     * a night of Дорога.FM, 2026-12-26 - seven songs found there and not in
     * the default store, two the other way round. */
    if (has_cyrillic(query->artist) || has_cyrillic(query->track)) {
        at = at < size ? append(out, size, at, "&country=ru") : size;
    }
    if (at >= size) {
        out[0] = '\0';
        return 0U;
    }
    return at;
}

bool radio_cover_pick_itunes(const char *json, size_t length, const radio_cover_query_t *query,
                             unsigned px, char *url, size_t size, uint32_t *length_ms)
{
    char found[RADIO_COVER_URL_MAX];
    if (px == 0U || !pick(json, length, query, &k_itunes, itunes_picture, found, sizeof(found),
                          length_ms)) {
        return false;
    }
    // "https://" to "http://", and the size asked for in place of 100x100.
    const size_t keep = strlen(found) - (sizeof(k_itunes_size) - 1U) - 8U;
    const int written = snprintf(url, size, "http://%.*s/%ux%ubb.jpg", (int)keep, found + 8, px, px);
    if (written < 0 || (size_t)written >= size) {
        if (size > 0U) url[0] = '\0';
        return false;
    }
    return true;
}

size_t radio_cover_image_path(const char *id, unsigned px, char *out, size_t size)
{
    if (!hex_id(id) || out == NULL || size == 0U || px == 0U) return 0U;
    const int written = snprintf(out, size, "/images/cover/%s/%ux%u-000000-80-0-0.jpg", id, px, px);
    if (written < 0 || (size_t)written >= size) {
        out[0] = '\0';
        return 0U;
    }
    return (size_t)written;
}

static bool ends_with_ci(const char *text, size_t length, const char *suffix)
{
    const size_t suffix_length = strlen(suffix);
    if (length < suffix_length) return false;
    for (size_t i = 0U; i < suffix_length; ++i) {
        char c = text[length - suffix_length + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != suffix[i]) return false;
    }
    return true;
}

bool radio_cover_stream_image(const char *url)
{
    if (url == NULL || strncmp(url, "http://", 7U) != 0) return false;
    size_t length = strcspn(url, "?#");
    return ends_with_ci(url, length, ".jpg") || ends_with_ci(url, length, ".jpeg") ||
           ends_with_ci(url, length, ".png");
}

/* A number, into `value`; the token is copied out, the answer not being a
 * string that ends where the number does. */
static bool read_number(cursor_t *c, double *value)
{
    skip_space(c);
    char token[32];
    size_t length = 0U;
    while (c->at < c->end && length + 1U < sizeof(token) &&
           ((*c->at >= '0' && *c->at <= '9') || *c->at == '.' || *c->at == '-' ||
            *c->at == '+' || *c->at == 'e' || *c->at == 'E')) {
        token[length++] = *c->at++;
    }
    token[length] = '\0';
    char *end = NULL;
    *value = strtod(token, &end);
    return length > 0U && end == token + length;
}

bool radio_cover_heard_picture(const char *cover, unsigned px, char *url, size_t size)
{
    if (cover == NULL || url == NULL || size == 0U || px == 0U) return false;
    url[0] = '\0';
    if (strncmp(cover, k_itunes_prefix, sizeof(k_itunes_prefix) - 1U) != 0) return false;
    const char *host_end = strchr(cover + 8, '/');
    const char *name = strrchr(cover, '/');
    static const char k_host[] = ".mzstatic.com";
    if (host_end == NULL || name == NULL || name <= host_end ||
        (size_t)(host_end - cover) < sizeof(k_host) - 1U ||
        memcmp(host_end - (sizeof(k_host) - 1U), k_host, sizeof(k_host) - 1U) != 0) {
        return false;
    }
    for (const char *c = cover; c < name; ++c) {
        if (*c <= ' ' || *c == '"' || *c == '\\' || (unsigned char)*c >= 0x7FU) return false;
    }
    // "https://" to "http://", and the file name - the size - to the one asked for.
    const int keep = (int)(name - cover) - 8;
    const int written = snprintf(url, size, "http://%.*s/%ux%ubb.jpg", keep, cover + 8, px, px);
    if (written < 0 || (size_t)written >= size) {
        url[0] = '\0';
        return false;
    }
    return true;
}

bool radio_cover_resembles(const radio_cover_query_t *query, const char *artist,
                           const char *title)
{
    if (query == NULL || artist == NULL || title == NULL) return false;
    return same_artist(query->artist, artist) || same_artist(query->track, artist) ||
           title_matches(query->track, title) || title_matches(query->artist, title);
}

size_t radio_cover_heard_lookup_path(const char *apple_id, char *out, size_t size)
{
    if (apple_id == NULL || out == NULL || size == 0U) return 0U;
    out[0] = '\0';
    const size_t digits = strspn(apple_id, "0123456789");
    if (digits == 0U || apple_id[digits] != '\0' || digits > 15U) return 0U;
    const int written = snprintf(out, size, "/lookup?id=%s", apple_id);
    if (written < 0 || (size_t)written >= size) {
        out[0] = '\0';
        return 0U;
    }
    return (size_t)written;
}

// {"resultCount":1,"results":[{...,"trackTimeMillis":293000,...}]}
bool radio_cover_read_length(const char *json, size_t length, uint32_t *ms)
{
    if (json == NULL || ms == NULL) return false;
    *ms = 0U;
    cursor_t c = {json, json + length};
    if (!next_is(&c, '{') || next_is(&c, '}')) return false;
    char name[24];
    for (;;) {
        if (!read_string(&c, name, sizeof(name)) || !next_is(&c, ':')) return false;
        skip_space(&c);
        if (strcmp(name, "results") == 0 && c.at < c.end && *c.at == '[') {
            ++c.at;
            if (next_is(&c, ']') || !next_is(&c, '{') || next_is(&c, '}')) return false;
            for (;;) {
                if (!read_string(&c, name, sizeof(name)) || !next_is(&c, ':')) return false;
                skip_space(&c);
                double value = 0.0;
                if (strcmp(name, "trackTimeMillis") == 0) {
                    if (!read_number(&c, &value)) return false;
                    // Not a song of under ten seconds, nor one over an hour.
                    if (value < 10000.0 || value > 3600000.0) return false;
                    *ms = (uint32_t)value;
                    return true;
                }
                if (!skip_value(&c, 2)) return false;
                if (!next_is(&c, ',')) return false;
            }
        }
        if (!skip_value(&c, 1)) return false;
        if (!next_is(&c, ',')) return false;
    }
}
