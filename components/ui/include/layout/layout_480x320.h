#pragma once

/* Landscape 480x320: the ILI9488 panel, added 2026-09-04.
 *
 * These are a first placement, not measurements. The 320x240 file beside this
 * one records numbers that were moved on a screen until they looked right;
 * this one starts from that layout carried onto a panel half again as wide and
 * a third taller, and every number here is a candidate to be moved once
 * somebody has looked at the result. Where a number is doing something other
 * than scaling, it says so.
 *
 * What is *not* a guess is that it fits: ui_layout.h's thirteen assertions all
 * hold on these values, so nothing here runs off an edge or collides with its
 * neighbour. That is a different claim from looking good.
 *
 * The rows below have been spaced twice since: once after the faces grew - at
 * 26 px a title line is 35 px tall, and the first placement had the track row
 * starting before the one above it had finished - and again after the cover
 * did. */

/* Home screen carousel. Half again as wide a panel is half again as much room
 * for the ring, and at the 320 px sizes it sat in the middle of a lot of
 * nothing: the icons are 32/44/64 against 24/32/48, the tile 120 against 84,
 * and the neighbours stand further out to match - 100 and 190 against 68 and
 * 132. The outer pair still lands on the panel with 34 px to spare, so this
 * shape keeps all five slots.
 *
 * The sizes have to be ones tools/gen_feed_icons.py draws; it is told the
 * union of what every shape asks for. */
#define UI_FEED_INNER_DX 100
#define UI_FEED_OUTER_DX 190
#define UI_FEED_TILE 120
#define UI_FEED_ICON_LARGE_PX 64
#define UI_FEED_ICON_MEDIUM_PX 44
#define UI_FEED_ICON_SMALL_PX 32

/* The axis the ring is centred on. Six pixels above where it was, which is the
 * middle of what the title above and the dots below leave once the tile is
 * 120 tall rather than 84. */
#define UI_FEED_AXIS_Y 178

/* The empty-browser screen: a drive above the sentence that says what is wrong
 * with it, together in the middle of the space the rows leave behind. Seven
 * rows leave a taller gap than five did, so both move down with it. */
#define UI_LIST_NOTICE_ICON_Y 118
#define UI_LIST_NOTICE_TEXT_Y 182

/* What the address keeps for itself in the band along the bottom, dotted past
 * that. The hint on the right is sized to its own text and pinned to the edge,
 * so the extra 160 px of panel all go to the address - which is the half that
 * was being dotted, and on this panel the setup AP's longer band fits whole. */
#define UI_SET_BAND_ADDRESS_W 300
#define UI_SET_BAND_SHOW_SCHEME true

/* Player screen: the cover on the left, the names in a column beside it.
 *
 * The tile is 160 px here, not the 96 the smaller panels use. It was 96 in the
 * first two builds of this shape and read as a stamp beside the text - which
 * it was: the panel grew by half in width and a third in height while the
 * cover did not move at all. 160 is a half of this panel's height, and it is
 * the largest square that still finishes above the rule.
 *
 * The number is not only the tile. Covers are *decoded* into this square -
 * see album_art_set_square() - so a bigger tile is a bigger picture and not
 * the same picture in a wider frame. The station icons the playlist editor
 * uploads are scaled in the browser to the same figure.
 *
 * What the text column loses to it, 288 px against 352, is worth having: a
 * name that fits in 288 was already fitting, and one that does not was being
 * dotted either way. */
#define UI_SRC_ART_SIZE 160
#define UI_SRC_ART_X 10
#define UI_SRC_ART_Y 36
#define UI_SRC_TEXT_X 182
#define UI_SRC_TEXT_W 288
#define UI_SRC_ROW_TITLE UI_SRC_ART_Y
/* The track and the performer a few pixels up from 76 and 116, and the
 * readings with them, so the row of sources can sit with its bottom on the
 * cover's (Ден, 2026-11-24). */
#define UI_SRC_ROW_TRACK 72
#define UI_SRC_ROW_ARTIST 110
/* One line across the text column, under the performer. It clears the bottom
 * of the tile here, where on the 320x240 panel it sat beside it - either is
 * allowed, and the assertion in ui_layout.h checks both ways. */
#define UI_SRC_STREAM_X UI_SRC_TEXT_X
#define UI_SRC_STREAM_W UI_SRC_TEXT_W
#define UI_SRC_STREAM_H UI_SRC_LINE_H
#define UI_SRC_STREAM_Y 142
/* Eight pixels between each rule and the meter, from fourteen: the frame
 * read as loose around it (Ден, 2026-11-24). The lower rule follows, see
 * UI_SRC_RULE_BOTTOM. */
#define UI_SRC_RULE_TOP 208
#define UI_SRC_VU_Y 217
/* L and R with their capitals' middle on their row's: the 18 px face puts a
 * capital 6 to 19 px down its 24 px line, so the middle is 12.5 px in, and a
 * row of 10 px blocks has its own 5 px in - the label 7.5 px above the row.
 * The default of 3 left both letters four pixels low. */
#define UI_SRC_VU_MARK_L_DY (-8)
#define UI_SRC_VU_MARK_R_DY (UI_SRC_VU_PITCH - 8)
/* The row of sources under the readings (to 166), its bottom on the cover's
 * at 196 (Ден, 2026-11-24): 36x24 frames round 16 px marks on a pitch of 42 -
 * seven of them are the column's 288 exactly. Wider than tall, like a row of
 * lamps; square ones bunched up at the left of the column (Ден, 2026-11-22). */
#define UI_SRC_SOURCE_ROW 1
#define UI_SRC_SOURCE_X UI_SRC_TEXT_X
#define UI_SRC_SOURCE_Y (UI_SRC_ART_Y + UI_SRC_ART_SIZE - 24)
#define UI_SRC_SOURCE_W 36
#define UI_SRC_SOURCE_H 24
#define UI_SRC_SOURCE_PITCH 42

/* The footer, left to right: the buffer or the time on the left margin, the
 * like mark in the gap neither reading reaches, then the volume. The volume
 * bar takes 100 px here against 60: it is a control, and this is the one place
 * the extra width is worth spending on the same element rather than on more
 * of them. */
#define UI_SRC_FOOT_Y 288
#define UI_SRC_LIKE_X 200
/* The volume 22 px right of where it stood, towards the figure now that the
 * figure ends on the right margin: "100" in the 18 px face starts at 436, the
 * bar ends at 428 (Ден, 2026-11-24). */
#define UI_SRC_VOLUME_ICON_X 302
/* The Bluetooth rune while the sound goes to a speaker, left of the
 * speaker icon, in the gap after the like mark. */
#define UI_SRC_BT_ICON_X 284
#define UI_SRC_VOLUME_BAR_X 328
#define UI_SRC_VOLUME_BAR_W 100
/* The figure's box starts past the bar's end: right-aligned, "100" starts at
 * 436 whatever this says, but the box itself must not reach over the bar. */
#define UI_SRC_VOLUME_TEXT_X 432
/* The figure - and the levelling's reading over it - right-aligned on the
 * right margin, where the Wi-Fi reading in the strip ends, so 100 lines up
 * with 10 rather than running two digits further out. */
#define UI_SRC_VOLUME_TEXT_RIGHT (TFT_WIDTH - UI_CONTENT_X)
/* The buffer reading on the volume bar's axis: the strip's middle (2 px under
 * the row and 20 tall) and the bar's (5 under, 8 tall) were three pixels
 * apart, the figure's capitals with them. */
#define UI_SRC_BUFFER_Y (UI_SRC_FOOT_Y - 3)
/* And its left edge under the meter's first blocks rather than under the L
 * and R marks (Ден, 2026-11-24). */
#define UI_SRC_BUFFER_X UI_SRC_VU_X
/* The sleep timer's crescent and the alarm's bell on the clock's digits
 * rather than on the strip: the digits stand 6 to 19 px into a label 5 px
 * down, 17.5 in the middle, and a 20 px mark centred in the 31 px strip had
 * its middle at 15. */
#define UI_STRIP_SLEEP_ICON_Y 8
/* How the player screen is arranged, asked as two plain questions so ui.c
 * never has to know which panel it was built for. Both are no here, as on the
 * other landscape shape: the readings run as one line across the text column,
 * and the name rows are read down their left edge beside the tile. */
#define UI_SRC_STREAM_LINES 0
#define UI_SRC_TEXT_CENTRED 0

/* The FM frequency, in the seven-segment face, over the rows the station
 * name and the track take on other sources: the title and the track rows together, 36 to 116, hold 72 px, and
 * four digits of it are 235 px of the 288 the column has. A size the DSEG7 conversion
 * has made. */
#define UI_SRC_FM_DIGITS_PX 72

/* FM: the radiotext on the row under the station's name. The reception marks
 * stood under that until the row of sources took the place (2026-11-22); they
 * are in the footer's left slot now, where the radio has its buffer and FM has
 * nothing. About 190 px at this face with the RDS frame, which ran past the
 * like mark's 200 and was cut off there; the like mark is Yandex's, so the
 * slot reaches the Bluetooth rune instead. */
#define UI_SRC_FM_TEXT_ROW 1
#define UI_SRC_FM_TEXT_X UI_SRC_TEXT_X
#define UI_SRC_FM_TEXT_Y (UI_SRC_ROW_ARTIST + UI_SRC_LINE_H)
#define UI_SRC_FM_TEXT_W UI_SRC_TEXT_W
#define UI_SRC_FM_MARKS_IN_FOOTER 1
#define UI_SRC_FM_MARKS_X UI_SRC_BUFFER_X
#define UI_SRC_FM_MARKS_Y UI_SRC_BUFFER_Y
#define UI_SRC_FM_MARKS_W (UI_SRC_BT_ICON_X - UI_SRC_BUFFER_X - 4)

/* The faces this shape is laid out for. Every row pitch and every line height
 * below follows from them. The text sizes have to exist in ui_font_metrics.h;
 * the icon sizes have to be enabled in sdkconfig.
 *
 * 18 and 26, not the 14 and 20 the smaller panels use. The first build of this
 * shape kept those, on the reasoning that the panel is bigger but not much
 * finer - 167 dpi against 143 - so the same face would be nearly the same size
 * to the eye. On the screen it read as small, and the arithmetic says why:
 * against the panel rather than against a ruler, 14 px of a 320 px-tall screen
 * became 14 px of a 480x320 one, which is a quarter smaller as a share of what
 * the eye takes in at once. These two restore that share, and a little more.
 *
 * They cost rows, and that is the trade: five list rows where 14 px fitted
 * seven, six settings rows where it fitted nine. Both are what the panel this
 * board shipped with holds, at text half again the size. */
#define UI_FONT_BODY_PX 18
/* The weather picture beside the clock, a size tools/gen_feed_icons.py has
 * drawn: two over the body face, which is what the volume icon is to the
 * footer's on the smaller panels. */
#define UI_STRIP_WEATHER_ICON_PX 20
/* The screensaver's clock, a seven-segment face tools/gen_ui_fonts.sh has
 * not made but the DSEG7 conversion has: a size that leaves the date and the
 * track under it, and a margin either side, on this panel. */
#define UI_SAVER_CLOCK_PX 112
/* The screensaver's text face - the date and the track under the digits -
 * and the weather picture beside the date, a size tools/gen_feed_icons.py
 * has drawn. A step under the title face: at the title's size the lines
 * crowded the digits. */
#define UI_SAVER_TEXT_PX 20
#define UI_SAVER_WEATHER_ICON_PX 24
#define UI_FONT_TITLE_PX 26
/* 32, a step up like the text faces. */
#define UI_FONT_ICON_PX 32
/* The display face cannot take that step - 48 is the largest Montserrat LVGL
 * ships - and for a while that made the note standing in for a missing cover
 * the one glyph on this panel still sized for the smaller one, with room
 * inside a 160 px tile it could not use. The note is a bitmap now and this
 * face is left with the one job that is genuinely text: the Yandex pairing
 * code, read off the panel from a distance. */
#define UI_FONT_DISPLAY_PX 48

/* The note itself, at the same share of the tile the smaller panels give it -
 * two thirds of the square, which is a note half its height. A size
 * tools/gen_feed_icons.py has to have drawn; one it never drew is a link
 * error rather than a blank tile. */
#define UI_SRC_ART_NOTE_PX 107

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
#define UI_MIN_FREQ_PX 56
#define UI_MIN_CLOCK_PX 20

/* The minimal style's frame on this shape, from the mockups (canvas boards
 * of this size): the reference shape the mockups were drawn for. ui_layout.h stacks
 * the rest from these and refuses to build if it does not fit. */
#define UI_MIN_PAD_X 28
#define UI_MIN_PAD_TOP 16
#define UI_MIN_PAD_BOTTOM 14
#define UI_MIN_GAP 8
#define UI_MIN_INDEX_IN_STATUS 0
#define UI_MIN_TITLE_LINES 1
#define UI_MIN_TRACK_ONE_LINE 0
#define UI_MIN_PARAMS_LINES 1
#define UI_MIN_NARROW 0
#define UI_MIN_SPECTRUM_COLS 40
#define UI_MIN_SPECTRUM_ROWS 8
#define UI_MIN_SPECTRUM_CELL_H 4
#define UI_MIN_SPECTRUM_COL_GAP 3
#define UI_MIN_BAR_GAP 6
#define UI_MIN_LIST_ROW_H 34
#define UI_MIN_LIST_PAD_BOTTOM 8
