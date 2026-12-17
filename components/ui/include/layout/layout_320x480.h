#pragma once

/* Portrait 320x480: the ILI9488 stood on end, added 2026-09-05.
 *
 * Placed by arithmetic rather than moved about on a screen - what fits is
 * ui_layout.h's assertions and tests/test_ui_layout.c - and then built,
 * flashed and looked at the same day, which is where it stopped being a
 * proposal. Nothing needed moving, so every number below is a first placement
 * that happened to be right, not one that was worked for; a later eye is more
 * likely to find something here than in the 320x240 file beside it.
 *
 * It is the 240x320 shape's arrangement - the cover above the names, the
 * readings in the column beside it - carried onto a panel a third wider and
 * half again taller, with the 480x320 panel's faces, because it is the same
 * glass at the same pitch and 14 px read as small on it. */

/* The same ring the landscape ILI9488 draws. At 320 px wide the outer pair
 * falls off the edge and UI_FEED_SLOTS comes out at three, exactly as it does
 * on the 240x320 panel - the sizes themselves have never needed to differ.
 * UI_FEED_OUTER_DX is kept at the landscape figure rather than trimmed to fit:
 * it is what decides the count, and a value that squeezed the outer pair on
 * would put it 6 px from the edge. */
#define UI_FEED_INNER_DX 100
#define UI_FEED_OUTER_DX 190
#define UI_FEED_TILE 120
#define UI_FEED_ICON_LARGE_PX 64
#define UI_FEED_ICON_MEDIUM_PX 44
#define UI_FEED_ICON_SMALL_PX 32

/* The ring drops down the taller screen, keeping the share of the band
 * between the strip and the dots that the landscape shape settled on - a
 * little below the middle, because the dots and the notice below them read as
 * weight the eye subtracts. */
#define UI_FEED_AXIS_Y 270

/* The empty-browser screen: a drive above the sentence that says what is wrong
 * with it, together in the middle of the space the rows leave behind. Nine
 * rows leave a taller gap than five, so both move down with it. */
#define UI_LIST_NOTICE_ICON_Y 200
#define UI_LIST_NOTICE_TEXT_Y 280

/* What the address keeps for itself in the band along the bottom, dotted past
 * that. The hint on the right is sized to its own text and pinned to the edge,
 * and at the 18 px face those words take most of what a 300 px content width
 * leaves. The scheme is dropped for the same reason the 240x320 panel drops
 * it - see ui_web_address.h. */
#define UI_SET_BAND_ADDRESS_W 150
#define UI_SET_BAND_SHOW_SCHEME false

/* Player screen: the cover above the text, as on the other portrait shape. It
 * has to be - at 320 px wide, a 160 px tile alongside would leave 140 for the
 * name, and the name is the one thing on this screen worth reading from across
 * the room.
 *
 * The tile is the landscape panel's 160 and not the 96 the small portrait
 * panel uses: covers are decoded into this square - see album_art_set_square()
 * - so it is the picture and not only its frame, and the height a portrait
 * panel has spare is exactly what pays for it. The three readings take the
 * column it leaves, stacked one per line and centred against its height. */
#define UI_SRC_ART_SIZE 160
#define UI_SRC_ART_X (UI_CONTENT_X + 10)
#define UI_SRC_ART_Y 44
#define UI_SRC_TEXT_X UI_CONTENT_X
#define UI_SRC_TEXT_W UI_CONTENT_W
/* Starts 10 px past the tile and runs to the right margin. */
#define UI_SRC_STREAM_X (UI_SRC_ART_X + UI_SRC_ART_SIZE + 10)
#define UI_SRC_STREAM_W (UI_CONTENT_X + UI_CONTENT_W - UI_SRC_STREAM_X)
#define UI_SRC_STREAM_H (3 * UI_SRC_LINE_H)
#define UI_SRC_STREAM_Y (UI_SRC_ART_Y + (UI_SRC_ART_SIZE - UI_SRC_STREAM_H) / 2)
/* Each row clears the one above it by its own face's line height and a little
 * air: 24 + 8 under the album line, 35 + 7 under the track. */
#define UI_SRC_ROW_TITLE 226
#define UI_SRC_ROW_TRACK 258
#define UI_SRC_ROW_ARTIST 300
#define UI_SRC_RULE_TOP 348
#define UI_SRC_VU_Y 360
/* The row of sources in the 24 px between the performer (to 324) and the rule:
 * the landscape shape's 36 px frames on its pitch of 42, a line lower at 22,
 * centred under the centred rows. On FM the radiotext has this place, so the
 * row goes under it and the meter moves down to make room, its gaps 6 px
 * rather than 11: the bottom rule then ends at 415, short of the levelling
 * reading at 421 (Ден's idea, 2026-11-22). */
#define UI_SRC_SOURCE_ROW 1
#define UI_SRC_SOURCE_X UI_SRC_TEXT_X
#define UI_SRC_SOURCE_Y 325
#define UI_SRC_SOURCE_W 36
#define UI_SRC_SOURCE_H 22
#define UI_SRC_SOURCE_PITCH 42
#define UI_SRC_SOURCE_CENTRED 1
#define UI_SRC_SOURCE_FM_Y 350
#define UI_SRC_FM_RULE_TOP 373
#define UI_SRC_FM_VU_Y 380

/* The footer, left to right: the buffer or the time on the left margin, the
 * like mark in the gap neither reading reaches, then the volume. "01:24 /
 * 03:52" is the longest the left slot ever shows and at the 18 px face it
 * reaches about x=140, which is what puts the mark at 150. */
#define UI_SRC_FOOT_Y 440
#define UI_SRC_LIKE_X 150
#define UI_SRC_VOLUME_ICON_X 174
/* No UI_SRC_BT_ICON_X: there is no gap before the speaker icon on this
 * shape, so while the sound goes to a Bluetooth speaker the speaker icon
 * itself becomes the rune. */
#define UI_SRC_VOLUME_BAR_X 196
#define UI_SRC_VOLUME_BAR_W 72
#define UI_SRC_VOLUME_TEXT_X 276

/* How the player screen is arranged - see layout_320x240.h. Both are yes here,
 * as on the other portrait shape: the readings stack one per line in the
 * column beside the cover, and the three name rows are centred under it,
 * because they are the width of the screen and anything else reads as a
 * landscape screen that fell over. */
#define UI_SRC_STREAM_LINES 1
#define UI_SRC_TEXT_CENTRED 1

/* The FM frequency, in the seven-segment face, over the rows the station
 * name and the track take on other sources: the title and the track rows together, 226 to 300, hold 72 px, and
 * four digits of it are 235 px across the column. A size the DSEG7 conversion
 * has made. */
#define UI_SRC_FM_DIGITS_PX 72

/* FM: the digits take the title and track rows, the station's name the
 * artist row under them, and the radiotext the row under the name, across the
 * screen and centred like it, between the name and the level meter. The
 * reception marks are what the column beside the cover is for, one under
 * another from its top: the height is there, and read as a stack each mark has
 * a place of its own. */
#define UI_SRC_FM_TEXT_ROW 1
#define UI_SRC_FM_TEXT_X UI_SRC_TEXT_X
#define UI_SRC_FM_TEXT_Y (UI_SRC_ROW_ARTIST + UI_SRC_LINE_H)
#define UI_SRC_FM_TEXT_W UI_SRC_TEXT_W
#define UI_SRC_FM_TEXT_CENTRED 1
#define UI_SRC_FM_MARKS_X UI_SRC_STREAM_X
#define UI_SRC_FM_MARKS_Y UI_SRC_STREAM_Y
#define UI_SRC_FM_MARKS_STACKED 1

/* The faces this shape is laid out for: the landscape ILI9488's, for the
 * reason that file gives at length - it is the same glass, and 14 px of a
 * 480 px-tall screen is a quarter smaller a share of what the eye takes in
 * than 14 px of a 320 px one. They cost rows, and this panel has rows to
 * spend: nine in a list and ten in Settings, where the landscape shape gets
 * five and six. */
#define UI_FONT_BODY_PX 18
/* The weather picture beside the clock, a size tools/gen_feed_icons.py has
 * drawn: two over the body face, which is what the volume icon is to the
 * footer's on the smaller panels. */
#define UI_STRIP_WEATHER_ICON_PX 20
/* The screensaver's clock, a seven-segment face tools/gen_ui_fonts.sh has
 * not made but the DSEG7 conversion has: a size that leaves the date and the
 * track under it, and a margin either side, on this panel. */
#define UI_SAVER_CLOCK_PX 72
/* The screensaver's text face - the date and the track under the digits -
 * and the weather picture beside the date, a size tools/gen_feed_icons.py
 * has drawn. A step under the title face: at the title's size the lines
 * crowded the digits. */
#define UI_SAVER_TEXT_PX 20
#define UI_SAVER_WEATHER_ICON_PX 24
#define UI_FONT_TITLE_PX 26
#define UI_FONT_ICON_PX 32
/* 48 is the largest Montserrat LVGL ships. It bounds nothing on this shape any
 * more - the note standing in for a missing cover is a bitmap sized by
 * UI_SRC_ART_NOTE_PX below - and is left as the face the Yandex pairing code
 * is read off the panel with. */
#define UI_FONT_DISPLAY_PX 48

/* The quick panel, which on this shape has the height for every function it can
 * have, so nothing scrolls. The face stays the body's: in the title face, at a
 * row a finger would like, the window took the whole screen and read as one. */
#define UI_QUICK_ROW_COUNT 9U

/* The note drawn on an empty cover tile, at the same share of it the smaller
 * panels' note takes: two thirds of the tile, which is a note half its height.
 * A size the generator has to have drawn - see tools/gen_feed_icons.py. */
#define UI_SRC_ART_NOTE_PX 107

/* The weather screensaver, standing up: the clock over the weather, the
 * readings in three columns, the days as columns - the 480 px faces and
 * pictures, since the width is the landscape panel's height. A column is a
 * third of 300 px: no names under the figures, and the wind's direction by
 * its arrow alone - "3 м/с ЮВ" ran off the panel. */
#define UI_WX_BIG_PX 56
#define UI_WX_TEXT_PX 18
#define UI_WX_SMALL_PX 14
#define UI_WX_ICON_PX 80
#define UI_WX_DAY_ICON_PX 48
#define UI_WX_PICTO_PX 20
#define UI_WX_MARGIN 12
#define UI_WX_SHIFT_PX 4
#define UI_WX_FORECAST 1
#define UI_WX_RANGE_PX 18
#define UI_WX_PORTRAIT 1
#define UI_WX_READING_ROWS 0
#define UI_WX_DAYS_STACKED 1
#define UI_WX_SOURCE 1
#define UI_WX_READING_NAMES 0
#define UI_WX_WIND_POINT 0
#define UI_WX_GAP 6
#define UI_WX_RANGE_DEGREE 1
#define UI_WX_FEELS_BRIEF 0

/* The minimal style's faces (Roboto Condensed, tools/gen_minimal_fonts.sh),
 * by job as above, the sizes the mockups were drawn at on this shape: the
 * caps labels and stream parameters, the clock and the index, the track and
 * the rows, the selected row, the title, and the FM frequency's digits. Only
 * the faces a layout names are linked.
 *
 * A step or two over the mockups', which were drawn in a browser's pixels:
 * this glass is finer than a monitor, and 11 px read as "very small" on the
 * DevKitC bench (Ден, 2026-12-15). */
#define UI_MIN_CAPTION_PX 14
#define UI_MIN_SMALL_PX 16
#define UI_MIN_BODY_PX 20
#define UI_MIN_EMPH_PX 24
#define UI_MIN_TITLE_PX 38
#define UI_MIN_FREQ_PX 72
#define UI_MIN_CLOCK_PX 20

/* The minimal style's frame on this shape, from the mockups (canvas boards
 * of this size): the name on two lines and the stream parameters on two, the room a
 * portrait panel has to spend. ui_layout.h stacks
 * the rest from these and refuses to build if it does not fit. */
#define UI_MIN_PAD_X 20
#define UI_MIN_PAD_TOP 22
#define UI_MIN_PAD_BOTTOM 22
#define UI_MIN_GAP 10
#define UI_MIN_INDEX_IN_STATUS 0
#define UI_MIN_TITLE_LINES 2
#define UI_MIN_TRACK_ONE_LINE 0
#define UI_MIN_PARAMS_LINES 2
#define UI_MIN_NARROW 0
#define UI_MIN_SPECTRUM_COLS 32
#define UI_MIN_SPECTRUM_ROWS 12
#define UI_MIN_SPECTRUM_CELL_H 4
#define UI_MIN_SPECTRUM_COL_GAP 2
#define UI_MIN_BAR_GAP 6
#define UI_MIN_LIST_ROW_H 44
#define UI_MIN_LIST_PAD_BOTTOM 8
