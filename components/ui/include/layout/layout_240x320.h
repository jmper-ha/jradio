#pragma once

/* Portrait 240x320: the same panel stood on end. Measured on the panel - see
 * the note at the top of ui_layout.h for why these are a file rather than a
 * formula. */

/* The carousel, the same ring as the landscape panel: it is 240 px wide, so
 * the outer pair falls off the edge and UI_FEED_SLOTS comes out at three - the
 * sizes themselves have never needed to differ. */
#define UI_FEED_INNER_DX 68
#define UI_FEED_OUTER_DX 132
#define UI_FEED_TILE 84
#define UI_FEED_ICON_LARGE_PX 48
#define UI_FEED_ICON_MEDIUM_PX 32
#define UI_FEED_ICON_SMALL_PX 24

/* The ring drops to the middle of the taller screen. */
#define UI_FEED_AXIS_Y 168

/* The empty-browser screen: a drive above the sentence that says what is wrong
 * with it, together in the middle of the space the rows leave behind. */
#define UI_LIST_NOTICE_ICON_Y 124
#define UI_LIST_NOTICE_TEXT_Y 188

/* The same share of the band as on the wider panel, so the hint on the right
 * keeps the room its words need. The scheme is dropped because there is no room
 * for one and nothing is lost - see ui_web_address.h. */
#define UI_SET_BAND_ADDRESS_W 130
#define UI_SET_BAND_SHOW_SCHEME false

/* Player screen: the cover moves above the text instead of beside it. It has
 * to - at 240 px wide, a 96 px tile alongside would leave 130 for the name, and
 * the name is the one thing on this screen worth reading from across the room.
 * Stacking costs about a hundred pixels of height, which is exactly what the
 * taller panel gives back, so the cover keeps its 96 px and album_art is
 * untouched.
 *
 * The tile sits on the left - inset from the margin rather than against it, so
 * it does not read as having fallen off the edge - and the three stream
 * readings take the column it leaves, stacked one per line and centred against
 * its height. That is what pays for the rows below: the readings used to have a
 * line of their own under the performer, and giving it up is what lets the
 * name, the album and the performer breathe instead of being packed four deep.
 *
 * Those three rows are centred on the panel, not on the column beside the cover
 * - they are the width of the screen, and anything else reads as a landscape
 * screen that fell over. */
/* The cover tile, the same square the landscape panel uses: this one is
 * narrower still, and the readings sit beside it. */
#define UI_SRC_ART_SIZE 96
#define UI_SRC_ART_X (UI_CONTENT_X + 10)
#define UI_SRC_ART_Y 32
#define UI_SRC_TEXT_X UI_CONTENT_X
#define UI_SRC_TEXT_W UI_CONTENT_W
/* Starts 10 px past the tile and runs to the right margin. */
#define UI_SRC_STREAM_X (UI_SRC_ART_X + UI_SRC_ART_SIZE + 10)
#define UI_SRC_STREAM_W (UI_CONTENT_X + UI_CONTENT_W - UI_SRC_STREAM_X)
#define UI_SRC_STREAM_H (3 * UI_SRC_LINE_H)
#define UI_SRC_STREAM_Y (UI_SRC_ART_Y + (UI_SRC_ART_SIZE - UI_SRC_STREAM_H) / 2)
#define UI_SRC_ROW_TITLE 138
#define UI_SRC_ROW_TRACK 162
#define UI_SRC_ROW_ARTIST 192
/* The meter came down 7 px for the row of sources (2026-11-22), its gaps 4 px
 * rather than 7, so the bottom rule still ends at 270 - above the levelling
 * reading, which starts at 271. */
#define UI_SRC_RULE_TOP 233
#define UI_SRC_VU_Y 238
/* The row of sources between the performer (to 211) and the rule, centred
 * under the centred rows: 24x19 frames round 16 px marks on a pitch of 27,
 * only the lit one framed, as on the 320x240. On FM the radiotext stands on
 * this line and the meter has nowhere lower to go, so there the frames move
 * to the footer's left slot, four and three in two rows from 274 to 314,
 * clear of the speaker icon at 136 (Ден's idea, 2026-11-22). */
#define UI_SRC_SOURCE_ROW 1
#define UI_SRC_SOURCE_X UI_SRC_TEXT_X
#define UI_SRC_SOURCE_Y 212
#define UI_SRC_SOURCE_W 24
#define UI_SRC_SOURCE_H 19
#define UI_SRC_SOURCE_PITCH 27
#define UI_SRC_SOURCE_CENTRED 1
#define UI_SRC_SOURCE_QUIET 1
#define UI_SRC_SOURCE_FM_GRID 1
#define UI_SRC_SOURCE_FM_GRID_X UI_SRC_BUFFER_X
#define UI_SRC_SOURCE_FM_GRID_Y 274
#define UI_SRC_SOURCE_FM_PER_ROW 4
#define UI_SRC_SOURCE_FM_ROW_GAP 2

/* The same five things as the wider panel in 80 px less. Four of them are as
 * short as they can be - "01:24 / 03:52" is the longest reading the left slot
 * ever shows, and the mark, the icon and the number are fixed - so the bar is
 * the one that gives, at 44 px instead of 60. */
#define UI_SRC_FOOT_Y 290
#define UI_SRC_LIKE_X 116
#define UI_SRC_VOLUME_ICON_X 136
/* No UI_SRC_BT_ICON_X: there is no gap before the speaker icon on this
 * shape, so while the sound goes to a Bluetooth speaker the speaker icon
 * itself becomes the rune. */
#define UI_SRC_VOLUME_BAR_X 156
#define UI_SRC_VOLUME_BAR_W 44
#define UI_SRC_VOLUME_TEXT_X 206

/* How the player screen is arranged - see layout_320x240.h. Both are yes here:
 * the readings stack one per line in the column beside the cover, and the three
 * name rows are centred under it, because they are the width of the screen and
 * anything else reads as a landscape screen that fell over. */
#define UI_SRC_STREAM_LINES 1
#define UI_SRC_TEXT_CENTRED 1

/* The FM frequency, in the seven-segment face, over the rows the station
 * name and the track take on other sources: the title and the track rows together, 138 to 192, hold 48 px; four
 * digits of it are 157 px, centred in the column. A size the DSEG7 conversion
 * has made. */
#define UI_SRC_FM_DIGITS_PX 48

/* FM: the digits take the title and track rows, the station's name the
 * artist row under them, and the radiotext the row under the name, across the
 * screen and centred like it, between the name and the level meter. The
 * reception marks are what the column beside the cover is for, one under
 * another from its top, as on the larger portrait panel: the column is narrow
 * and the three marks in a line did not fit it. */
#define UI_SRC_FM_TEXT_ROW 1
#define UI_SRC_FM_TEXT_X UI_SRC_TEXT_X
/* Standing on the rule's line, not on the name's row end. There were 34 px
 * between the artist row and the rule for two lines of 19, and the box started
 * four pixels into the name's - harmless, the room being the lines' own
 * leading. With the meter moved down for the row of sources there are 41, and
 * it clears the name by three. */
#define UI_SRC_FM_TEXT_Y (UI_SRC_RULE_TOP - UI_SRC_LINE_H)
#define UI_SRC_FM_TEXT_W UI_SRC_TEXT_W
#define UI_SRC_FM_TEXT_CENTRED 1
#define UI_SRC_FM_MARKS_X UI_SRC_STREAM_X
#define UI_SRC_FM_MARKS_Y UI_SRC_STREAM_Y
#define UI_SRC_FM_MARKS_STACKED 1

/* The faces this shape is laid out for. Every row pitch and every line height
 * below follows from them, so a panel that wants bigger text states it here
 * and the layout moves with it. The text sizes have to exist in
 * ui_font_metrics.h; the icon sizes have to be enabled in sdkconfig. */
#define UI_FONT_BODY_PX 14
/* The weather picture beside the clock, a size tools/gen_feed_icons.py has
 * drawn: two over the body face, which is what the volume icon is to the
 * footer's on the smaller panels. */
#define UI_STRIP_WEATHER_ICON_PX 16
/* The screensaver's clock, a seven-segment face tools/gen_ui_fonts.sh has
 * not made but the DSEG7 conversion has: a size that leaves the date and the
 * track under it, and a margin either side, on this panel. */
#define UI_SAVER_CLOCK_PX 56
/* The screensaver's text face - the date and the track under the digits -
 * and the weather picture beside the date, a size tools/gen_feed_icons.py
 * has drawn. A step under the title face: at the title's size the lines
 * crowded the digits. */
#define UI_SAVER_TEXT_PX 14
#define UI_SAVER_WEATHER_ICON_PX 16
#define UI_FONT_TITLE_PX 20
#define UI_FONT_ICON_PX 24
#define UI_FONT_DISPLAY_PX 48

/* The note drawn on an empty cover tile. It was the display face's one glyph
 * until 2026-09-05 and is a bitmap now, because a face cannot follow a tile
 * this one outgrew - see tools/gen_feed_icons.py. Two thirds of the 96 px
 * tile, which is a note half its height: the same ink the FontAwesome glyph
 * at Montserrat 48 put there, so this panel does not change. */
#define UI_SRC_ART_NOTE_PX 64

/* The weather screensaver on the narrow panel: everything centred, the
 * readings packed into three short rows without their names or the sky in
 * words, the days stacked, and no room left for the service's name. */
#define UI_WX_BIG_PX 40
#define UI_WX_TEXT_PX 18
#define UI_WX_SMALL_PX 14
#define UI_WX_ICON_PX 48
#define UI_WX_DAY_ICON_PX 32
#define UI_WX_PICTO_PX 16
#define UI_WX_MARGIN 6
#define UI_WX_SHIFT_PX 3
#define UI_WX_FORECAST 1
#define UI_WX_RANGE_PX 14
#define UI_WX_PORTRAIT 1
#define UI_WX_READING_ROWS 1
#define UI_WX_DAYS_STACKED 1
#define UI_WX_SOURCE 0
#define UI_WX_READING_NAMES 0
#define UI_WX_WIND_POINT 1
#define UI_WX_GAP 3
#define UI_WX_RANGE_DEGREE 0
#define UI_WX_FEELS_BRIEF 0

/* The minimal style's faces (Roboto Condensed, tools/gen_minimal_fonts.sh),
 * by job as above, the sizes the mockups were drawn at on this shape: the
 * caps labels and stream parameters, the clock and the index, the track and
 * the rows, the selected row, the title, and the FM frequency's digits. Only
 * the faces a layout names are linked. */
#define UI_MIN_CAPTION_PX 11
#define UI_MIN_SMALL_PX 13
#define UI_MIN_BODY_PX 15
#define UI_MIN_EMPH_PX 17
#define UI_MIN_TITLE_PX 28
#define UI_MIN_FREQ_PX 60
#define UI_MIN_CLOCK_PX 14

/* The minimal style's frame on this shape, from the mockups (canvas boards
 * of this size): wrapping where a wider panel would cut: the name and the parameters
 * on two lines each, and the short labels - "РАДИО", the FM marks 88/96/104/108. ui_layout.h stacks
 * the rest from these and refuses to build if it does not fit. */
#define UI_MIN_PAD_X 12
#define UI_MIN_PAD_TOP 14
#define UI_MIN_PAD_BOTTOM 14
#define UI_MIN_GAP 6
#define UI_MIN_INDEX_IN_STATUS 0
#define UI_MIN_TITLE_LINES 2
#define UI_MIN_TRACK_ONE_LINE 0
#define UI_MIN_PARAMS_LINES 2
#define UI_MIN_NARROW 1
#define UI_MIN_SPECTRUM_COLS 32
#define UI_MIN_SPECTRUM_ROWS 8
#define UI_MIN_SPECTRUM_CELL_H 3
#define UI_MIN_SPECTRUM_COL_GAP 2
#define UI_MIN_BAR_GAP 4
#define UI_MIN_LIST_ROW_H 32
#define UI_MIN_LIST_PAD_BOTTOM 6
