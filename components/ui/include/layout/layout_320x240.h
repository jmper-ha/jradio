#pragma once

/* Landscape 320x240: the shape revision 1 ships with, and the one every screen
 * was designed on. Measured on the panel, not calculated - see the note at the
 * top of ui_layout.h for why these are a file rather than a formula.
 *
 * A new panel shape copies this file, renames it to its own size, and works
 * through the blocks below. ui_layout.h's assertions say when a number is
 * wrong; nothing here can be left out. */

/* The carousel: the ring's three icon sizes, how far the neighbours sit from
 * the centre, and the selected tile. These are the numbers the home screen was
 * designed on. */
#define UI_FEED_INNER_DX 68
#define UI_FEED_OUTER_DX 132
#define UI_FEED_TILE 84
#define UI_FEED_ICON_LARGE_PX 48
#define UI_FEED_ICON_MEDIUM_PX 32
#define UI_FEED_ICON_SMALL_PX 24

/* Home screen carousel: the axis the ring of icons is centred on. It sits
 * between the title under the strip and the row of dots, closer to the dots
 * than centring would put it. */
#define UI_FEED_AXIS_Y 138

/* The empty-browser screen: a drive above the sentence that says what is wrong
 * with it, together in the middle of the space the rows leave behind. */
#define UI_LIST_NOTICE_ICON_Y 84
#define UI_LIST_NOTICE_TEXT_Y 148

/* What the address keeps for itself in the band along the bottom, dotted past
 * that. The hint on the right is sized to its own text and pinned to the edge
 * instead of taking a share: a fixed width would either clip the words or steal
 * room from the address, and the one case that overruns 190 px - the setup AP,
 * whose band names a network as well as an address - is exactly the case the QR
 * itself answers. */
#define UI_SET_BAND_ADDRESS_W 190
#define UI_SET_BAND_SHOW_SCHEME true

/* Player screen: the cover on the left, the names in a column beside it.
 *
 * The title shares the tile's top edge, which is what ties the two columns
 * together on a wide panel. */
/* The cover tile. 96 px is what every screen was designed around, and on a
 * 320 px panel it is already a third of the width. */
#define UI_SRC_ART_SIZE 96
#define UI_SRC_ART_X 10
#define UI_SRC_ART_Y 36
#define UI_SRC_TEXT_X 118
#define UI_SRC_TEXT_W 192
#define UI_SRC_ROW_TITLE UI_SRC_ART_Y
#define UI_SRC_ROW_TRACK 58
#define UI_SRC_ROW_ARTIST 86
/* One line across the text column, under the performer. */
#define UI_SRC_STREAM_X UI_SRC_TEXT_X
#define UI_SRC_STREAM_W UI_SRC_TEXT_W
#define UI_SRC_STREAM_H UI_SRC_LINE_H
#define UI_SRC_STREAM_Y 108
/* The meter's frame came up 6 px for the row of sources (2026-11-22): the
 * rule from 144 to 150 and the blocks from 155 to 156, so its gaps are 5 px
 * rather than 10 and the bottom rule ends at 189 instead of 193. */
#define UI_SRC_RULE_TOP 150
#define UI_SRC_VU_Y 156
/* L and R with their capitals' middle on their row's, as on the 480x320
 * panel: the 14 px face puts a capital 5 to 15 px down its 19 px line, 10 in
 * the middle, and a row of 10 px blocks has its own 5 px in. The default of 3
 * left both letters two pixels low. */
#define UI_SRC_VU_MARK_L_DY (-5)
#define UI_SRC_VU_MARK_R_DY (UI_SRC_VU_PITCH - 5)
/* The row of sources in the 23 px between the readings (to 127) and the rule:
 * 24x20 frames round 16 px marks on a pitch of 27, seven of them 186 of the
 * column's 192. Nearer square than the large panels' - there is no width
 * for more - and so close that seven frames made a grid: only the lit one
 * has its frame here. */
#define UI_SRC_SOURCE_ROW 1
#define UI_SRC_SOURCE_X UI_SRC_TEXT_X
#define UI_SRC_SOURCE_Y 128
#define UI_SRC_SOURCE_W 24
#define UI_SRC_SOURCE_H 20
#define UI_SRC_SOURCE_PITCH 27
#define UI_SRC_SOURCE_QUIET 1

/* The footer, left to right: the buffer or the time on the left margin, the
 * like mark in the gap neither reading reaches, then the volume.
 *
 * The volume sits beside the like mark: it is a control, so it belongs beside
 * the other one rather than pushed out to an edge on its own. */
#define UI_SRC_FOOT_Y 214
#define UI_SRC_LIKE_X 150
/* The volume 8 px right of where it stood, as on the 480x320 panel: the
 * figure ends on the right margin now, "100" in the 14 px face starts at 284
 * and the bar ends 8 px short of it, at 276 (Ден, 2026-11-26). */
#define UI_SRC_VOLUME_ICON_X 198
/* The Bluetooth rune while the sound goes to a speaker, left of the
 * speaker icon, in the gap after the like mark. */
#define UI_SRC_BT_ICON_X 180
#define UI_SRC_VOLUME_BAR_X 216
#define UI_SRC_VOLUME_BAR_W 60
#define UI_SRC_VOLUME_TEXT_X 276
/* The figure - and the levelling's reading over it - right-aligned on the
 * right margin, where the Wi-Fi reading in the strip ends, so 100 lines up
 * with 10 rather than running a digit further out. */
#define UI_SRC_VOLUME_TEXT_RIGHT (TFT_WIDTH - UI_CONTENT_X)
/* The buffer reading on the volume figure's axis: its digits stood a pixel
 * under the figure's, which is set a pixel up the row. */
#define UI_SRC_BUFFER_Y (UI_SRC_FOOT_Y - 1)
/* And its left edge where the L and R marks start: the marks' label stands
 * 2 px into the body and the face sets the L a pixel further in, while the
 * digits and the graph's bars start at their own edge. Under the meter's
 * first blocks it stood indented from everything on the left (Ден,
 * 2026-12-05). */
#define UI_SRC_BUFFER_X (UI_SRC_BODY_X + 3)
/* The sleep timer's crescent and the alarm's bell on the clock's digits: the
 * digits stand 5 to 15 px into a label 5 px down, 15 in the middle, and a
 * 16 px mark centred in the 26 px strip had its middle at 13. */
#define UI_STRIP_SLEEP_ICON_Y 7

/* How the player screen is arranged, asked as two plain questions so ui.c
 * never has to know which panel it was built for. Both are no here: the
 * readings run as one line across the text column, and the name rows are read
 * down their left edge beside the tile. */
#define UI_SRC_STREAM_LINES 0
#define UI_SRC_TEXT_CENTRED 0

/* The FM frequency, in the seven-segment face, over the rows the station
 * name and the track take on other sources: the title and the track rows together, 36 to 86, hold 48 px and not
 * the clock's 72; four digits of it are 157 px of the column's 192. A size the DSEG7 conversion
 * has made. */
#define UI_SRC_FM_DIGITS_PX 48

/* FM: the radiotext on the row under the station's name. The reception marks
 * are in the footer's left slot, where the radio has its buffer and FM has
 * nothing, as on the 480x320 panel: their old place under the radiotext is the
 * row of sources'. About 153 px at this face, short of the Bluetooth rune. */
#define UI_SRC_FM_TEXT_ROW 1
#define UI_SRC_FM_TEXT_X UI_SRC_TEXT_X
#define UI_SRC_FM_TEXT_Y (UI_SRC_ROW_ARTIST + UI_SRC_LINE_H)
#define UI_SRC_FM_TEXT_W UI_SRC_TEXT_W
#define UI_SRC_FM_MARKS_IN_FOOTER 1
/* On the body's margin rather than the buffer's: the marks need the 153 px,
 * and from under the meter they would run into the Bluetooth rune. */
#define UI_SRC_FM_MARKS_X UI_SRC_BODY_X
#define UI_SRC_FM_MARKS_Y UI_SRC_BUFFER_Y
#define UI_SRC_FM_MARKS_W (UI_SRC_BT_ICON_X - UI_SRC_BODY_X - 4)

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
#define UI_SAVER_CLOCK_PX 72
/* The screensaver's text face - the date and the track under the digits -
 * and the weather picture beside the date, a size tools/gen_feed_icons.py
 * has drawn. A step under the title face: at the title's size the lines
 * crowded the digits. */
#define UI_SAVER_TEXT_PX 18
#define UI_SAVER_WEATHER_ICON_PX 20
#define UI_FONT_TITLE_PX 20
#define UI_FONT_ICON_PX 24
#define UI_FONT_DISPLAY_PX 48

/* The note drawn on an empty cover tile. It was the display face's one glyph
 * until 2026-09-05 and is a bitmap now, because a face cannot follow a tile
 * this one outgrew - see tools/gen_feed_icons.py. Two thirds of the 96 px
 * tile, which is a note half its height: the same ink the FontAwesome glyph
 * at Montserrat 48 put there, so this panel does not change. */
#define UI_SRC_ART_NOTE_PX 64

/* The weather screensaver: the 480 px screen a size down - 40 px digits, the
 * body face for the figures, and a day's range in the small face, which is
 * what fits beside its picture in a third of 300 px. No names under the
 * readings and no wind point in letters - the pictograms and the arrow say
 * them - and no service's name: the forecast takes that room. */
#define UI_WX_BIG_PX 40
#define UI_WX_TEXT_PX 18
#define UI_WX_SMALL_PX 14
#define UI_WX_ICON_PX 48
#define UI_WX_DAY_ICON_PX 32
#define UI_WX_PICTO_PX 16
#define UI_WX_MARGIN 8
#define UI_WX_SHIFT_PX 3
#define UI_WX_FORECAST 1
#define UI_WX_RANGE_PX 14
#define UI_WX_PORTRAIT 0
#define UI_WX_READING_ROWS 0
#define UI_WX_DAYS_STACKED 0
#define UI_WX_SOURCE 0
#define UI_WX_READING_NAMES 0
#define UI_WX_WIND_POINT 0
#define UI_WX_GAP 6
#define UI_WX_RANGE_DEGREE 0
/* Even without the degree, "+15…+15" in the small face is 73 px against the
 * 62 a third of 301 px leaves beside a 32 px picture, and it ran into the
 * next day's picture (seen 2026-10-26). Stacking the day does not fit the
 * height, so the range is made shorter and the gap narrower: "+15…18" is
 * 61.5 px and a winter "–15…–25" 63.75, against 65. */
#define UI_WX_RANGE_ONE_PLUS 1
#define UI_WX_DAY_GAP 3
#define UI_WX_FEELS_BRIEF 1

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
#define UI_MIN_FREQ_PX 44
#define UI_MIN_CLOCK_PX 14

/* The minimal style's frame on this shape, from the mockups (canvas boards
 * of this size): one line of name; six cells of spectrum. ui_layout.h stacks
 * the rest from these and refuses to build if it does not fit. */
#define UI_MIN_PAD_X 14
#define UI_MIN_PAD_TOP 12
#define UI_MIN_PAD_BOTTOM 12
#define UI_MIN_GAP 6
#define UI_MIN_INDEX_IN_STATUS 0
#define UI_MIN_TITLE_LINES 1
#define UI_MIN_TRACK_ONE_LINE 0
#define UI_MIN_PARAMS_LINES 1
#define UI_MIN_NARROW 0
#define UI_MIN_SPECTRUM_COLS 32
#define UI_MIN_SPECTRUM_ROWS 6
#define UI_MIN_SPECTRUM_CELL_H 3
#define UI_MIN_SPECTRUM_COL_GAP 2
#define UI_MIN_BAR_GAP 4
#define UI_MIN_LIST_ROW_H 28
#define UI_MIN_LIST_PAD_BOTTOM 6
