#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The panel's colours, as roles rather than constants.
 *
 * Seven of them are what a person chooses - the ground, the main text, the
 * artist on the player, the secondary text, the dim text, the accent, the
 * screensaver's ground and the lit source on the player. The rest follow from
 * those: the strips, rules and tiles a few steps off the ground, the cursor,
 * the tracks of the progress and volume bars. A theme is therefore eight
 * colours, and the panel never shows a
 * surface that was not worked out from them - which is what stops a
 * hand-picked theme from losing its cursor against its own rows.
 *
 * The standard theme is the exception, deliberately: every one of its colours
 * is the value the panel had before themes existed, written out, so choosing
 * nothing changes nothing by a pixel. Its derived colours have a blue cast no
 * mix of its six base colours reproduces.
 *
 * Colours that mean something stay out of this - an error is red and
 * Bluetooth is blue whatever the ground is - and so does the VU meter's green
 * and red. */
typedef enum {
    UI_ROLE_GROUND = 0,
    UI_ROLE_TEXT,
    UI_ROLE_ARTIST,
    UI_ROLE_SECONDARY,
    UI_ROLE_DIM,
    UI_ROLE_ACCENT,
    /* Black in both presets, and its own colour rather than the ground: on a
     * dark panel the ground is a visible grey rectangle, and the night screen
     * is meant to show nothing but its text. Asked for 2026-10-26, so a
     * custom theme can give it a tint of its own. */
    UI_ROLE_SAVER,
    /* The lit icon in the player's row of sources, frame and mark. It was
     * the accent until users asked to set it apart (2026-11-28), and a
     * theme that does not say otherwise still has it the accent's. */
    UI_ROLE_SOURCE,
    /* Derived from the eight above. */
    UI_ROLE_STRIP,
    UI_ROLE_TILE,
    UI_ROLE_TILE_EDGE,
    UI_ROLE_RULE,
    UI_ROLE_DIVIDER,
    UI_ROLE_FIELD_ROW,
    UI_ROLE_SELECTED,
    UI_ROLE_CURSOR,
    UI_ROLE_DISABLED,
    UI_ROLE_TRACK,
    UI_ROLE_BAR_OFF,
    UI_ROLE_VU_OFF,
    UI_ROLE_FM_UNLIT,
    UI_ROLE_ART_NOTE,
    UI_ROLE_FEED_NEAR,
    UI_ROLE_FEED_FAR,
    UI_ROLE_FEED_DOT,
    UI_ROLE_COUNT,
} ui_role_t;

/* The roles a person picks; the rest are derived. */
#define UI_THEME_BASE_ROLES 8U

typedef enum {
    UI_THEME_STANDARD = 0,
    UI_THEME_CONTRAST,
    UI_THEME_PRESET_COUNT,
} ui_theme_preset_t;

/* 0xRRGGBB per role. */
typedef struct {
    uint32_t rgb[UI_ROLE_COUNT];
} ui_palette_t;

/* A preset past the end reads as the standard one. */
void ui_theme_preset(ui_theme_preset_t preset, ui_palette_t *palette);
/* The eight base colours, in role order, and everything derived from them. */
void ui_theme_derive(const uint32_t base[UI_THEME_BASE_ROLES], ui_palette_t *palette);

/* `weight` of 256 is all of `to`, 0 all of `from`; per channel, rounded. */
uint32_t ui_theme_mix(uint32_t from, uint32_t to, unsigned weight);

/* The minimal style's colours (Ден, 2026-12-16): its own, since the classic
 * roles were chosen for a different screen, and fewer - a ground, the text,
 * the performer, the station, the dim captions, the one accent and the
 * spectrum's lit cells (Ден, 2026-12-18: they were the buffer's grey, and a
 * custom theme could not colour them). There is no contrast preset; the style
 * is already black and near-white. Everything else is a step between two of
 * the seven, as with a classic custom theme. */
typedef enum {
    UI_MIN_ROLE_GROUND = 0,
    UI_MIN_ROLE_TEXT,
    UI_MIN_ROLE_ARTIST,
    UI_MIN_ROLE_STATION,
    UI_MIN_ROLE_DIM,
    UI_MIN_ROLE_ACCENT,
    UI_MIN_ROLE_SPECTRUM,
    /* Derived from the seven above. */
    UI_MIN_ROLE_CAPTION,
    UI_MIN_ROLE_ROW_TEXT,
    UI_MIN_ROLE_LEAD,
    // The stream's parameters: the accent a little under full.
    UI_MIN_ROLE_PARAMS,
    UI_MIN_ROLE_RULE,
    // The buffer's fill, a row that cannot be started.
    UI_MIN_ROLE_BUFFER,
    UI_MIN_ROLE_CELL_OFF,
    UI_MIN_ROLE_BAR_OFF,
    // A mark that is off - mono, no RDS - and the feed's page dots.
    UI_MIN_ROLE_MARK_OFF,
    UI_MIN_ROLE_ROW_SELECTED,
    // The scroll bar's track and the quick panel's cursor.
    UI_MIN_ROLE_TRACK,
    UI_MIN_ROLE_THUMB,
    // The quick panel, a step off the screen it stands over.
    UI_MIN_ROLE_WINDOW,
    UI_MIN_ROLE_FEED_NEAR,
    UI_MIN_ROLE_FEED_NEAR_DISABLED,
    UI_MIN_ROLE_COUNT,
} ui_min_role_t;

#define UI_MIN_THEME_BASE_ROLES 7U

typedef struct {
    uint32_t rgb[UI_MIN_ROLE_COUNT];
} ui_min_palette_t;

/* The style as the bench settled it (2026-12-15), every colour written out. */
void ui_min_theme_standard(ui_min_palette_t *palette);
/* The seven base colours, in role order, and everything derived from them. */
void ui_min_theme_derive(const uint32_t base[UI_MIN_THEME_BASE_ROLES], ui_min_palette_t *palette);
/* The classic palette the windows over the screens and the screensavers are
 * drawn in under the minimal style: they keep their shape, and take its
 * colours so they do not stand out as the other style's. */
void ui_min_theme_classic(const ui_min_palette_t *minimal, ui_palette_t *palette);

/* "#RRGGBB" or "RRGGBB", either case; nothing else. */
bool ui_theme_parse_hex(const char *text, uint32_t *rgb);
/* "#RRGGBB" into at least 8 bytes. */
void ui_theme_format_hex(uint32_t rgb, char *out, size_t out_size);
