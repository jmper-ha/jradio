#pragma once

#include <stdbool.h>

#include "board_display_profile.h"
#include "ui_buffer_graph.h"
#include "ui_font_metrics.h"

/* Where every screen's geometry lives.
 *
 * Split out of ui.c so it can be compiled on the host: a layout is arithmetic
 * over the panel's size, and arithmetic is exactly what a test can check
 * without a device in front of it.
 *
 * Two kinds of number live here, and the difference is the whole point of the
 * file. Most are consequences - a row count is the height left over divided by
 * a pitch, a right-hand column is the width less a margin - and those are
 * written as the division, so a panel nobody has held yet gets them right.
 *
 * The rest were placed by eye on a screen and cannot be recovered by
 * arithmetic. They live in layout/<width>x<height>.h, one file per panel shape,
 * and a shape with no file is a compile error that names what has to be filled
 * in. Deriving them was tried: centring the carousel between the title and the
 * dot row, for instance, misses the two measured positions by 7 px and 3 px in
 * opposite directions. A formula that reproduces neither would silently move a
 * layout that was already signed off on both panels, which is a worse outcome
 * than asking for a file. */

/* The numbers that were placed by looking at a screen. One file per panel
 * shape; see the note at the top of this header for why they are not derived.
 * Included before every default below, so a shape can take over any of the
 * ones written as #ifndef - the list and settings geometry among them, which
 * the 142 px bar panel cannot leave as derived. */
#if TFT_WIDTH == 320 && TFT_HEIGHT == 240
#include "layout/layout_320x240.h"
#elif TFT_WIDTH == 240 && TFT_HEIGHT == 320
#include "layout/layout_240x320.h"
#elif TFT_WIDTH == 480 && TFT_HEIGHT == 320
#include "layout/layout_480x320.h"
#elif TFT_WIDTH == 320 && TFT_HEIGHT == 480
#include "layout/layout_320x480.h"
#elif TFT_WIDTH == 320 && TFT_HEIGHT == 170
#include "layout/layout_320x170.h"
#elif TFT_WIDTH == 428 && TFT_HEIGHT == 142
#include "layout/layout_428x142.h"
#else
#error "no layout for this panel shape - copy components/ui/include/layout/layout_320x240.h to layout_<TFT_WIDTH>x<TFT_HEIGHT>.h, place the blocks it lists on the screen, and add an arm above"
#endif

/* The stream readings bare, without separators or the bitrate's unit: a
 * shape whose readings share their line with the footer. */
#ifndef UI_SRC_STREAM_BRIEF
#define UI_SRC_STREAM_BRIEF 0
#endif

/* Height of the status strip every screen carries. It holds one line of the
 * body face - the screen's name, the clock, the signal reading - so it follows
 * that face rather than standing as the 26 the first panel needed. Seven
 * pixels of air is what 26 was on the 14 px face. */
#define UI_STRIP_H (UI_FONT_BODY_LINE_H + 7)

/* The margin every full-width block keeps, and what is left of the panel
 * between two of them. Written against TFT_WIDTH so one layout serves both
 * orientations; on a landscape board it is the 300 that used to be typed at
 * each of the eleven use sites. */
#define UI_CONTENT_X 10
#define UI_CONTENT_W (TFT_WIDTH - 2 * UI_CONTENT_X)

/* The strip's three slots, placed from the panel's own width rather than from
 * numbers measured once on a 320 px panel: the name on the left margin, the
 * clock centred, the signal group pinned to the right with its reading beside
 * it. Landscape works out to 10 / 116 wide, 130, 252 and 275 - exactly what
 * was there before - so nothing on this board moves. */
#define UI_STRIP_CONTEXT_X 10
#define UI_STRIP_CLOCK_W 60
#define UI_STRIP_CLOCK_X ((TFT_WIDTH - UI_STRIP_CLOCK_W) / 2)
/* Room for three digits of RSSI and a minus. The reading itself ends at the
 * right margin, as the weather starts at the left one, and the bars follow its
 * width - these are only how far left the pair can reach. */
#define UI_STRIP_RSSI_X (TFT_WIDTH - 45)
/* Four bars at a pitch of 5, ending 5 px before the reading. */
#define UI_STRIP_BARS_X (UI_STRIP_RSSI_X - 23)
/* Stops short of the clock instead of running under it - which is what a
 * fixed 116 would do once the panel is only 240 wide. */
#define UI_STRIP_CONTEXT_W (UI_STRIP_CLOCK_X - UI_STRIP_CONTEXT_X - 4)

/* The sleep timer's mark, in the gap between the clock and the signal group:
 * the crescent, then the minutes left. Beside the clock because that is what
 * it is about - a time the device acts at - and on the right of it because
 * the left of the strip is already the weather's.
 *
 * The digits do not fit on every panel. On a 240 px one the clock ends 22
 * pixels before the bars, which is the crescent and nothing else, so
 * UI_STRIP_SLEEP_TEXT_FITS is false there and the panel shows the mark alone;
 * the number is on the screensaver and on the web page, and the mark's job in
 * the strip is to say that the device is going to switch itself off, which a
 * crescent says on its own.
 *
 * The alarm clock's bell stands in the same slot when no timer is running -
 * one mark at a time, and the timer wins. */
#define UI_STRIP_SLEEP_ICON_PX UI_STRIP_WEATHER_ICON_PX
#define UI_STRIP_SLEEP_ICON_X (UI_STRIP_CLOCK_X + UI_STRIP_CLOCK_W + 2)
#ifndef UI_STRIP_SLEEP_ICON_Y
#define UI_STRIP_SLEEP_ICON_Y ((UI_STRIP_H - UI_STRIP_SLEEP_ICON_PX) / 2)
#endif
#define UI_STRIP_SLEEP_TEXT_X (UI_STRIP_SLEEP_ICON_X + UI_STRIP_SLEEP_ICON_PX + 2)
/* Twice the body size: three tabular digits and a pixel over. It was three
 * halves - two digits, the weather's sizing - until a timer set to 120 minutes
 * showed "12" and half of the "0" for its first twenty-one minutes: the
 * digits measure 26.8 px at 14 and 34.3 at 18, against 21 and 27 of label.
 * The air before the bars is two pixels rather than four, because on the
 * 320 px panel with the 18 px face that is exactly what the third digit
 * costs - 252 of the 252 there are - and without it the panel would fall
 * back to the mark alone, which is a worse trade than two pixels of air. */
#define UI_STRIP_SLEEP_TEXT_W (UI_FONT_BODY_PX * 2)
#define UI_STRIP_SLEEP_TEXT_FITS \
    (UI_STRIP_SLEEP_TEXT_X + UI_STRIP_SLEEP_TEXT_W + 2 <= UI_STRIP_BARS_X)

/* The weather, when it is on: a picture and a reading at the left edge of the
 * strip, where the screen's name stands otherwise, and the name moves along
 * to make room. The first draft put the pair just left of the clock, reading
 * "+12° 20:41" as one group - and on the panel the two ran together, the
 * reading ending seven pixels before the digits. At the margin the reading is
 * its own thing, and the clock keeps its air on both sides.
 *
 * The reading is left-aligned after the picture, three pixels off it. Eleven
 * quarters of the body size is what "+12°" needs with a pixel over: the plus
 * is the widest glyph in it, 0.84 em against the minus's 0.36, and the five
 * halves this stood at - sized on "-25°" - wrapped a plus reading onto a
 * second line, seen on the 320x170 panel 2026-09-12. The screen's name is
 * hidden while the weather is up - ui.c does that - so nothing else in the
 * strip moves, and a device with the weather off is exactly what it was. */
#define UI_STRIP_WEATHER_ICON_X UI_STRIP_CONTEXT_X
#define UI_STRIP_WEATHER_ICON_Y ((UI_STRIP_H - UI_STRIP_WEATHER_ICON_PX) / 2)
#define UI_STRIP_WEATHER_TEXT_W (UI_FONT_BODY_PX * 11 / 4)
#define UI_STRIP_WEATHER_TEXT_X (UI_STRIP_WEATHER_ICON_X + UI_STRIP_WEATHER_ICON_PX + 3)

/* Home screen carousel. Every icon is a 24x24 design scaled to one of three
 * sizes, so a single axis is enough - the old row needed a per-glyph vertical
 * inset because each FontAwesome symbol had its own height, and the inset only
 * ever fitted one of them. */
#define UI_FEED_CENTER_X (TFT_WIDTH / 2)
/* The ring's three icon sizes, how far the neighbours sit from the centre and
 * how big the selected tile is, all in the shape file: they are what the
 * carousel looks like, and a panel half again as wide has room for a bigger
 * one. The sizes have to be sizes tools/gen_feed_icons.py emits - it is told
 * the union of what every shape asks for, and a name it never drew is a link
 * error rather than a blank slot. */
/* Five slots or three, decided by whether the outer pair fits rather than by
 * which panel this is. Only the centre slot is tile-sized; the neighbours are
 * exactly icon-sized, which is why the edge is measured against the icon and
 * not against UI_FEED_TILE. A 320 px panel gets 5 and a 240 px one gets 3,
 * which is what each was set to by hand.
 *
 * The ring itself does not change with the count - the same items in the same
 * order, wrapping the same way - only how many of them are in view. */
#define UI_FEED_SLOTS \
    ((UI_FEED_CENTER_X - UI_FEED_OUTER_DX - UI_FEED_ICON_SMALL_PX / 2 >= 4) ? 5 : 3)

/* One dot per item, so a ring of eight does not feel endless. */
#define UI_FEED_DOT 6
#define UI_FEED_DOT_PITCH 10
#ifndef UI_FEED_DOT_Y
#define UI_FEED_DOT_Y (TFT_HEIGHT - 40)
#endif
/* The last line of the screen, under the dots, measured by the body face's
 * line: a fixed 22 from the bottom left the 18 px face's 24 px line hanging
 * off the large panels. */
#ifndef UI_FEED_NOTICE_Y
#define UI_FEED_NOTICE_Y (TFT_HEIGHT - UI_FONT_BODY_LINE_H - 3)
#endif

/* The other home screen: the same items as a list. Eight rows of 24 px start
 * right under the strip and end at 222, which is every pixel a 240 px screen
 * has - the previous 27 px pitch fitted seven items and ran off the bottom as
 * soon as the SD card row appeared. The icon column is the carousel's 24 px
 * bitmap, so both home screens name an item the same way. */
#define UI_MENU_ROW_Y (UI_STRIP_H + 4)
/* A row is one line of the face, and the rows are flush: the pitch and the
 * height are the same number because the face's own line height already
 * carries the space between lines. Written as the face rather than as 24, so a
 * shape that asks for bigger text gets rows to match instead of clipped
 * letters. The face is the title's unless the shape says otherwise - a panel
 * 170 px tall cannot stack six rows of it under the strip - so the pitch and
 * the height are settled after the shape file, with the other overrides. */
#define UI_MENU_ROW_X 6
#define UI_MENU_ROW_W (TFT_WIDTH - 12)
#define UI_MENU_ICON_X 12
#define UI_MENU_TEXT_PAD 38

/* Settings screen. Group headings carry the 20 px face and the fields under
 * them stay at 14, so the three groups read as the structure of the screen
 * rather than as rows of equal weight.
 *
 * The pitch has to clear the heading, which is one line of the title face -
 * the same height the home screen's rows use for the same face, plus a pixel
 * so two groups do not touch. The first row sits ten pixels under the strip,
 * and the strip moves with the body face, so this follows it. */
#ifndef UI_SET_ROW_Y
#define UI_SET_ROW_Y (UI_STRIP_H + 10)
#endif
#ifndef UI_SET_ROW_PITCH
#define UI_SET_ROW_PITCH (UI_FONT_TITLE_LINE_H + 1)
#endif
#ifndef UI_SET_ROW_H
#define UI_SET_ROW_H UI_FONT_TITLE_LINE_H
#endif
/* The scroll chevrons sit in the right margin, and a row that carries a switch
 * stops short of them. A row that does not is full width and runs past: its
 * text is dotted long before it reaches the column, and giving it the same
 * stop would waste the width the longest field names need.
 *
 * This is where the glyph *starts*, and a label is drawn to the right of its
 * position, so the face's width has to come out of it or the arrow hangs off
 * the panel. UI_CONTENT_W alone did exactly that - by four pixels at 24 px and
 * by twelve at 32 - and nobody saw it, because until the chevrons were given
 * a font that has arrows in it they were drawing LVGL's placeholder box. */
#define UI_SET_CHEVRON_X (UI_CONTENT_X + UI_CONTENT_W - UI_FONT_ICON_PX)
/* And where every row stops, so the column the arrows stand in is a column.
 *
 * Only the rows carrying a switch used to stop here; the rest ran the full
 * content width and passed under the arrow. The reasoning was about text - a
 * field name is dotted long before it reaches this far, so the extra width was
 * free - and it was wrong about the tile: a row's background is opaque and
 * reaches wherever the row does, so the right edge came out ragged, with the
 * upper arrow sitting inside a rectangle and the lower one flush against the
 * end of a shorter one. Eight pixels of air, and both arrows have a column to
 * themselves that nothing else enters. */
#define UI_SET_ROW_RIGHT (UI_SET_CHEVRON_X - 8)
/* Text column of a row with a switch: the switch is 42 px at the left margin,
 * and the label starts after it. */
#define UI_SET_SWITCH_TEXT_X 58
/* The band along the bottom is the only place the device says how to reach its
 * web UI. It sits below everything else and never scrolls away - but it is the
 * last thing the cursor reaches, and a click there puts the address up as a QR
 * code, which is the only way a phone gets it without someone reading digits
 * out loud. */
#ifndef UI_SET_BAND_Y
#define UI_SET_BAND_Y (TFT_HEIGHT - 30)
#endif
#ifndef UI_SET_BAND_H
#define UI_SET_BAND_H 30
#endif
#define UI_SET_BAND_PAD 12
/* What the notice line above the band keeps for itself: one line of the body
 * face and five pixels of air. */
#define UI_SET_NOTICE_H (UI_FONT_BODY_LINE_H + 5)

/* List screens: rows start straight under the strip, and a rule and the
 * position bar close the screen the way they close the player's. */
#ifndef UI_LIST_ROW_Y
#define UI_LIST_ROW_Y (UI_STRIP_H + 6)
#endif
/* A list row carries the name in the title face, and unlike the home screen's
 * rows it is spaced apart: six pixels inside the row and six more between
 * them, so a highlighted row reads as a block and not as one line of a
 * paragraph. */
#ifndef UI_LIST_ROW_PITCH
#define UI_LIST_ROW_PITCH (UI_FONT_TITLE_LINE_H + 12)
#endif
#ifndef UI_LIST_ROW_H
#define UI_LIST_ROW_H (UI_FONT_TITLE_LINE_H + 6)
#endif
/* Width the folder glyph reserves at the left of a row: the icon face's own
 * size, which is what a Montserrat symbol advances by, plus the gap before the
 * name. Written as the face rather than as the 30 it came to on the first
 * panel, so a shape that asks for a bigger icon gets a column to put it in
 * instead of one the glyph overhangs. */
#define UI_LIST_ICON_W (UI_FONT_ICON_PX + 6)
/* Width the index reserves on a station row: two digits of the title face and
 * the gap before the name. A station row is never a directory, so this and the
 * folder mark never both apply; a file row has no index and keeps the left
 * edge it always had.
 *
 * Both halves are measured off the face rather than typed. A DejaVu digit
 * advances by 0.637 of the face's size - 12.75 px at 20, 16.56 at 26, read out
 * of the generated fonts themselves - and the gap is a little under half a
 * size, which is the 9 px the 20 px face had. Written as 34 it was a column
 * the 26 px face filled to within a pixel, and the number sat against the
 * name. */
#define UI_LIST_NUMBER_W (UI_FONT_TITLE_PX * 1274 / 1000 + UI_FONT_TITLE_PX * 45 / 100)
/* What the rule and the position bar need below the last row. */
#ifndef UI_LIST_TAIL_H
#define UI_LIST_TAIL_H 18
#endif
#define UI_LIST_NOTICE_ICON 48

/* Player screen, in device pixels. A status strip carries what is not about
 * the music - clock, signal - and everything below it is the playing item. The
 * bottom row pairs the two things that answer "is it going to keep playing,
 * and how loud": buffer on the left, volume on the right. */
#define UI_SRC_STATUS_H 26
/* One line of each face, from the generated fonts' own line_height. Rows are
 * spaced by these rather than by eye, so nothing can overlap its neighbour -
 * and now that the face is the shape's to choose, they follow it rather than
 * standing as the 19 and 23 the two known panels happen to need. */
#define UI_SRC_LINE_H UI_FONT_BODY_LINE_H
/* The buffer reading drawn as a strip of bars instead of a number, standing
 * where the text stands. Its width belongs to the strip - see
 * ui_buffer_graph.h, where the bar count decides how much history it holds -
 * and only its height is the layout's, one body line less the space the face
 * leaves under its baseline, so the two forms occupy the same row. */
#define UI_SRC_BUFFER_GRAPH_H (UI_SRC_LINE_H - 4)
#define UI_SRC_BUFFER_GRAPH_Y (UI_SRC_BUFFER_Y + 2)
#define UI_SRC_TRACK_H UI_FONT_TITLE_LINE_H
/* Where the meter starts, just past the L and R marks on the left margin of
 * the player's body - the full width on most panels, the column beside the
 * cover on the shortest. */
#define UI_SRC_VU_X (UI_SRC_BODY_X + 20)
#define UI_SRC_PROGRESS_H 4
/* A hairline while it only reports, twice that while it is being aimed: the
 * bar is the control in scrubbing mode, and a 4 px target is not one. It grows
 * about its own centre line, so the row it lives on does not shift. */
#define UI_SRC_PROGRESS_SEEK_H 8
#define UI_SRC_PAUSE_SIZE 76
#define UI_SRC_PAUSE_BAR_W 10
#define UI_SRC_PAUSE_BAR_H 34
#define UI_SRC_PAUSE_GAP 10


/* Everything below follows from the panel and from the shape file, and is the
 * same arithmetic for every panel. */

/* What a shape may take over and most do not. Each of these has one value
 * every panel used until the 320x170 one arrived, and that value stands here
 * as the default; the short panel states its own in its shape file, and the
 * others are exactly what they were. A shape that takes one over takes the
 * whole group, since the numbers were placed together. */

/* The home screen's list rows: the title face at the face's own line height,
 * flush, since that height already carries the space between lines. */
#ifndef UI_MENU_FONT_PX
#define UI_MENU_FONT_PX UI_FONT_TITLE_PX
#endif
#ifndef UI_MENU_ROW_PITCH
#define UI_MENU_ROW_PITCH UI_FONT_LINE_H(UI_MENU_FONT_PX)
#endif
#ifndef UI_MENU_ROW_H
#define UI_MENU_ROW_H UI_FONT_LINE_H(UI_MENU_FONT_PX)
#endif
/* How many of those rows the panel holds under the strip. Fewer than the
 * items there are, and the rows scroll with the cursor rather than run off
 * the bottom edge. */
#define UI_MENU_ROWS_FIT ((TFT_HEIGHT - UI_MENU_ROW_Y) / UI_MENU_ROW_PITCH)

/* The player's body - the rules, the meter, the position bar and the footer
 * - starts at the left margin like every other block, and runs to the right
 * one. On the short panel it starts beside the cover instead, because there
 * is no room under it. The width is derived, so a shape moves one edge. */
#ifndef UI_SRC_BODY_X
#define UI_SRC_BODY_X UI_CONTENT_X
#endif
#define UI_SRC_BODY_W (TFT_WIDTH - UI_CONTENT_X - UI_SRC_BODY_X)
/* The meter's two rows of blocks. */
#ifndef UI_SRC_VU_BLOCK_H
#define UI_SRC_VU_BLOCK_H 10
#endif
#ifndef UI_SRC_VU_PITCH
#define UI_SRC_VU_PITCH 18
#endif
/* The L and R marks: the body face, its capitals standing level with the
 * rows - unless the shape's rows are closer than two of those capitals, when
 * it asks for the 9 px face of the two letters alone and places them itself.
 * The offsets are from UI_SRC_VU_Y to the top of each mark's label. */
#ifndef UI_SRC_VU_MARK_SMALL
#define UI_SRC_VU_MARK_SMALL 0
#endif
#ifndef UI_SRC_VU_MARK_L_DY
#define UI_SRC_VU_MARK_L_DY (-3)
#endif
#ifndef UI_SRC_VU_MARK_R_DY
#define UI_SRC_VU_MARK_R_DY (UI_SRC_VU_PITCH - 3)
#endif
/* The footer's left slot - the buffer reading or the track's time - stands
 * at the body's left margin on the footer row, unless the shape puts it
 * somewhere else: the short panel has it under the cover, where the space
 * is, and the footer beside the cover keeps only the controls. */
#ifndef UI_SRC_BUFFER_X
#define UI_SRC_BUFFER_X UI_SRC_BODY_X
#endif
#ifndef UI_SRC_BUFFER_Y
#define UI_SRC_BUFFER_Y UI_SRC_FOOT_Y
#endif
/* The volume figure's digits centred on the bar and the icon beside it,
 * both centred 8.5 px into the footer row. Set on the row's top like the
 * rest, the digits sat a pixel low in the 14 px face and four in the 18 px
 * one, where a taller line puts them further from the top (2026-11-06, the
 * forum noticed). From the faces' own boxes: digits 10 px tall on a baseline
 * 15 px down in the 14 px face, 13 px on 19 px in the 18 px one. */
#ifndef UI_SRC_VOLUME_TEXT_Y
#if UI_FONT_BODY_PX > 14
#define UI_SRC_VOLUME_TEXT_Y (UI_SRC_FOOT_Y - 4)
#else
#define UI_SRC_VOLUME_TEXT_Y (UI_SRC_FOOT_Y - 1)
#endif
#endif
/* The pause badge is centred on the screen, which on every panel but the
 * short one is over the names; there it is over the cover, which is the
 * only block that side of the screen. */
#ifndef UI_SRC_PAUSE_CENTRED
#define UI_SRC_PAUSE_CENTRED 1
#endif

/* The QR code and the white card behind it. The card is the quiet zone: the
 * generator fills its canvas edge to edge whenever the modules divide into it
 * evenly, and a code that runs straight into the dark background is a code a
 * phone refuses to read. 18 px of white on every side is four modules at the
 * smallest scale either payload produces.
 *
 * The card is centred with the caption and the way out under it, unless the
 * shape puts the two beside it - which is what a panel with no room under a
 * card a phone can read has to do. */
#ifndef UI_QR_SIZE
#define UI_QR_SIZE 144
#endif
#ifndef UI_QR_CARD
#define UI_QR_CARD 180
#endif
#ifndef UI_QR_CARD_X
#define UI_QR_CARD_X ((TFT_WIDTH - UI_QR_CARD) / 2)
#endif
#ifndef UI_QR_CARD_Y
#define UI_QR_CARD_Y 4
#endif
#ifndef UI_QR_TEXT_BESIDE
#define UI_QR_TEXT_BESIDE 0
#endif
#ifndef UI_QR_CAPTION_X
#define UI_QR_CAPTION_X UI_CONTENT_X
#endif
#ifndef UI_QR_CAPTION_W
#define UI_QR_CAPTION_W UI_CONTENT_W
#endif
#ifndef UI_QR_CAPTION_Y
#define UI_QR_CAPTION_Y (UI_QR_CARD_Y + UI_QR_CARD + 6)
#endif
#ifndef UI_QR_BACK_Y
#define UI_QR_BACK_Y (UI_QR_CARD_Y + UI_QR_CARD + 28)
#endif
/* The reception marks - "Stereo", the five blocks of signal, the RDS frame -
 * are one row, side by side, unless a layout stacks them: one under another,
 * three rows, for a column too narrow to hold them in a line or a screen that
 * reads better so. */
#ifndef UI_SRC_FM_MARKS_STACKED
#define UI_SRC_FM_MARKS_STACKED 0
#endif
#define UI_SRC_FM_MARKS_H ((UI_SRC_FM_MARKS_STACKED ? 3 : 1) * UI_SRC_LINE_H)
/* The marks stand in the footer's left slot - where the buffer gauge is on
 * other sources and FM has none - for a layout with no room for them above the
 * rule. Then they are as wide as that slot, not as the column. */
#ifndef UI_SRC_FM_MARKS_IN_FOOTER
#define UI_SRC_FM_MARKS_IN_FOOTER 0
#endif
#ifndef UI_SRC_FM_MARKS_W
#define UI_SRC_FM_MARKS_W UI_SRC_STREAM_W
#endif
/* The radiotext's row is centred in its width when it runs the width of the
 * screen under the name, where the name is centred too; beside the cover it is
 * read down the left edge. */
#ifndef UI_SRC_FM_TEXT_CENTRED
#define UI_SRC_FM_TEXT_CENTRED 0
#endif
/* The FM rows - radiotext and reception marks - finish above the rule, and do
 * not stand on each other wherever a layout puts them. */
_Static_assert(UI_SRC_FM_MARKS_IN_FOOTER || UI_SRC_FM_MARKS_Y + UI_SRC_FM_MARKS_H <= UI_SRC_RULE_TOP,
               "the FM reception marks run into the rule");
_Static_assert(UI_SRC_FM_MARKS_Y + UI_SRC_FM_MARKS_H <= TFT_HEIGHT &&
                   UI_SRC_FM_MARKS_X + UI_SRC_FM_MARKS_W <= TFT_WIDTH,
               "the FM reception marks run off the panel");
_Static_assert(!UI_SRC_FM_TEXT_ROW || UI_SRC_FM_TEXT_Y + UI_SRC_LINE_H <= UI_SRC_RULE_TOP,
               "the FM radiotext runs into the rule");

/* The row of sources between the stream readings and the meter, one framed
 * mark per source the carousel shows, the playing one lit - a tape deck's row
 * of input lamps. Only where a shape file has the height to spare and says
 * where it goes; elsewhere the player screen has none. */
#ifndef UI_SRC_SOURCE_ROW
#define UI_SRC_SOURCE_ROW 0
#endif
// Every source the carousel can show: the ring less Settings.
#define UI_SRC_SOURCE_MAX 7
/* The lit source alone, in one frame at UI_SRC_SOURCE_X/_Y, for a shape with
 * no room for the row - the 428x142 bar's, at the end of the station's line,
 * which is UI_SRC_TITLE_W wide to leave it the room. A tap there would only
 * pick what is playing, so the lone frame is no button. */
#ifndef UI_SRC_SOURCE_LONE
#define UI_SRC_SOURCE_LONE 0
#endif
/* Only the lit source framed, the others bare marks in the carousel's far
 * shade. For a panel where seven frames a pixel apart read as a grid rather
 * than a row of lamps (Ден, 2026-11-22, on the 320x240). */
#ifndef UI_SRC_TITLE_W
#define UI_SRC_TITLE_W UI_SRC_TEXT_W
#endif
#ifndef UI_SRC_SOURCE_QUIET
#define UI_SRC_SOURCE_QUIET 0
#endif
/* Centred in the text column where the rows above it are centred, so the
 * frames line up with what they stand under either way. */
#ifndef UI_SRC_SOURCE_CENTRED
#define UI_SRC_SOURCE_CENTRED 0
#endif
/* A shape whose FM radiotext is where the row would go says where the row and
 * the meter stand on FM instead: UI_SRC_SOURCE_FM_Y for the row, and the
 * meter's top rule and blocks lower down, framed by narrower gaps. */
#ifndef UI_SRC_SOURCE_FM_Y
#define UI_SRC_SOURCE_FM_Y UI_SRC_SOURCE_Y
#define UI_SRC_FM_RULE_TOP UI_SRC_RULE_TOP
#define UI_SRC_FM_VU_Y UI_SRC_VU_Y
#endif
#define UI_SRC_SOURCE_FM_MOVES (UI_SRC_SOURCE_FM_Y != UI_SRC_SOURCE_Y)
/* Or, where there is no room lower down either, the frames go on FM to the
 * footer's left slot - FM has no buffer and no position to show there - in
 * short rows of UI_SRC_SOURCE_FM_PER_ROW from UI_SRC_SOURCE_FM_GRID_X/_Y, so a
 * finger still has its sources on a small touch panel. */
#ifndef UI_SRC_SOURCE_FM_GRID
#define UI_SRC_SOURCE_FM_GRID 0
#endif
#if UI_SRC_SOURCE_ROW && UI_SRC_SOURCE_LONE
_Static_assert(UI_SRC_SOURCE_X >= UI_SRC_TEXT_X + UI_SRC_TITLE_W &&
                   UI_SRC_SOURCE_X + UI_SRC_SOURCE_W <= TFT_WIDTH - UI_CONTENT_X &&
                   UI_SRC_SOURCE_Y >= UI_STRIP_H &&
                   UI_SRC_SOURCE_Y + UI_SRC_SOURCE_H <= UI_SRC_ROW_TRACK,
               "the lone source frame is not at the end of the station's line");
#elif UI_SRC_SOURCE_ROW
_Static_assert(UI_SRC_SOURCE_X + (UI_SRC_SOURCE_MAX - 1) * UI_SRC_SOURCE_PITCH + UI_SRC_SOURCE_W <=
                   UI_SRC_TEXT_X + UI_SRC_TEXT_W,
               "the row of sources runs past the text column");
_Static_assert(UI_SRC_SOURCE_Y >= UI_SRC_STREAM_Y + UI_SRC_STREAM_H &&
                   UI_SRC_SOURCE_Y >= UI_SRC_ROW_ARTIST + UI_SRC_LINE_H &&
                   UI_SRC_SOURCE_Y + UI_SRC_SOURCE_H <= UI_SRC_RULE_TOP,
               "the row of sources does not fit between the rows above it and the rule");
#endif
#if UI_SRC_SOURCE_ROW
_Static_assert(UI_SRC_SOURCE_FM_GRID || !UI_SRC_FM_TEXT_ROW ||
                   UI_SRC_FM_TEXT_Y + UI_SRC_LINE_H <= UI_SRC_SOURCE_FM_Y ||
                   UI_SRC_FM_TEXT_Y >= UI_SRC_SOURCE_FM_Y + UI_SRC_SOURCE_H,
               "the FM radiotext stands on the row of sources");
_Static_assert(UI_SRC_SOURCE_FM_Y + UI_SRC_SOURCE_H < UI_SRC_FM_RULE_TOP &&
                   UI_SRC_FM_RULE_TOP < UI_SRC_FM_VU_Y,
               "on FM the row of sources runs into the meter");
#if UI_SRC_SOURCE_FM_GRID
_Static_assert(UI_SRC_SOURCE_FM_GRID_X + (UI_SRC_SOURCE_FM_PER_ROW - 1) * UI_SRC_SOURCE_PITCH +
                       UI_SRC_SOURCE_W <= UI_SRC_VOLUME_ICON_X - 4 &&
                   UI_SRC_SOURCE_FM_GRID_Y + ((UI_SRC_SOURCE_MAX + UI_SRC_SOURCE_FM_PER_ROW - 1) /
                                         UI_SRC_SOURCE_FM_PER_ROW) *
                                            (UI_SRC_SOURCE_H + UI_SRC_SOURCE_FM_ROW_GAP) <=
                       TFT_HEIGHT,
               "on FM the block of sources does not fit the footer's left slot");
_Static_assert(UI_SRC_SOURCE_FM_GRID_Y > UI_SRC_VU_Y + UI_SRC_VU_PITCH + UI_SRC_VU_BLOCK_H,
               "on FM the block of sources runs into the meter");
#endif
#endif
_Static_assert(!UI_SRC_FM_TEXT_ROW ||
                   UI_SRC_FM_TEXT_Y + UI_SRC_LINE_H <= UI_SRC_FM_MARKS_Y ||
                   UI_SRC_FM_MARKS_Y + UI_SRC_FM_MARKS_H <= UI_SRC_FM_TEXT_Y ||
                   UI_SRC_FM_TEXT_X + UI_SRC_FM_TEXT_W <= UI_SRC_FM_MARKS_X ||
                   UI_SRC_FM_MARKS_X + UI_SRC_STREAM_W <= UI_SRC_FM_TEXT_X,
               "the FM radiotext and the reception marks stand on each other");
_Static_assert(UI_QR_CARD_Y + UI_QR_CARD <= TFT_HEIGHT, "the QR card runs off the panel");
_Static_assert(UI_QR_BACK_Y + UI_FONT_BODY_LINE_H <= TFT_HEIGHT,
               "the QR screen's way out runs off the bottom of the panel");
_Static_assert(UI_QR_CAPTION_X + UI_QR_CAPTION_W <= TFT_WIDTH,
               "the QR screen's caption runs off the right edge");

/* The quick panel: the window the second button drops from the top of the
 * panel, over whatever screen is up.
 *
 * Every number here is a consequence, so no shape file has to be touched to
 * gain it - which is the point. Four fifths of the width because the window is
 * deliberately not the panel: what is behind it stays visible, and that is how
 * it reads as a panel over the screen rather than a screen of its own. The
 * height is UI_QUICK_ROW_COUNT rows of the body face and the air around them. A
 * shape that wants something else overrides these like any other.
 *
 * It was one function at a time first, in a taller window with the name over
 * the value; all four at once cost barely more height and show what else is on
 * the panel, which is what the knob is about to reach. UI_QUICK_H is the tallest
 * the window can be - ui.c draws it as tall as the rows it actually has. */
/* How many rows tall the window is. Stated here and not read from
 * ui_quick_menu.h, which this header must not include - a layout is arithmetic
 * over the panel and that header brings the settings and the input enum with
 * it. ui.c includes both and asserts that the two numbers agree, the same way
 * the font line heights are a checked copy. */
#ifndef UI_QUICK_ROW_COUNT
#define UI_QUICK_ROW_COUNT 4U
#endif
#ifndef UI_QUICK_W
#define UI_QUICK_W ((TFT_WIDTH * 4) / 5)
#endif
#ifndef UI_QUICK_PAD_X
#define UI_QUICK_PAD_X 10
#endif
#ifndef UI_QUICK_PAD_Y
#define UI_QUICK_PAD_Y 8
#endif
/* One row: a line of the body face with air above and below, so three of them
 * read as a list and the cursor's fill has somewhere to sit. */
#ifndef UI_QUICK_ROW_H
#define UI_QUICK_ROW_H (UI_FONT_BODY_LINE_H + 8)
#endif
/* The window's height for a given number of rows, and the most it can be. */
#define UI_QUICK_H_FOR(rows) (2 * UI_QUICK_PAD_Y + (int)(rows) * UI_QUICK_ROW_H)
#ifndef UI_QUICK_H
#define UI_QUICK_H UI_QUICK_H_FOR(UI_QUICK_ROW_COUNT)
#endif
#ifndef UI_QUICK_X
#define UI_QUICK_X ((TFT_WIDTH - UI_QUICK_W) / 2)
#endif
/* Below the strip rather than over it: the clock, the signal and the two marks
 * the panel itself is about - the sleep timer's crescent and the alarm's bell -
 * are in that strip, and covering them would hide the very thing the window is
 * changing. */
#ifndef UI_QUICK_Y
#define UI_QUICK_Y (UI_STRIP_H + 6)
#endif
#ifndef UI_QUICK_TEXT_W
#define UI_QUICK_TEXT_W (UI_QUICK_W - 2 * UI_QUICK_PAD_X)
#endif
/* The switch on a switch row, the same size the settings screen draws, sitting
 * at the row's right edge where a reading would end. */
#ifndef UI_QUICK_SWITCH_W
#define UI_QUICK_SWITCH_W 42
#endif
#ifndef UI_QUICK_SWITCH_H
#define UI_QUICK_SWITCH_H 20
#endif
/* The value's column, pinned to the right of the row with the name taking what
 * is left. Two fifths, because the longest value ("120 мин") is about half the
 * length of the longest name and a column sized for the value alone would
 * leave the names dotted on the narrow panels. */
#ifndef UI_QUICK_VALUE_W
#define UI_QUICK_VALUE_W ((UI_QUICK_TEXT_W * 2) / 5)
#endif
#ifndef UI_QUICK_NAME_W
#define UI_QUICK_NAME_W (UI_QUICK_TEXT_W - UI_QUICK_VALUE_W - 6)
#endif
_Static_assert(UI_QUICK_X >= 0 && UI_QUICK_X + UI_QUICK_W <= TFT_WIDTH,
               "the quick panel runs off the side of the panel");
_Static_assert(UI_QUICK_Y + UI_QUICK_H <= TFT_HEIGHT,
               "the quick panel runs off the bottom of the panel");
/* Both columns have to hold their longest string, and these two bounds are
 * measured rather than judged: the advance widths in the generated faces make
 * the longest name ("Колонка BT", 84.8 px at 14 and 109.0 at 18) six times the
 * face's size, and the longest value ("120 мин", 60.1 and 77.1) four and a
 * half. The tight case is the 240 px panel, where the columns come out 98 and
 * 68 against those 84.8 and 60.1. Below these a name or a value is drawn
 * dotted, which is the failure worth a build error rather than a squint. */
_Static_assert(UI_QUICK_NAME_W >= 6 * UI_FONT_BODY_PX,
               "the quick panel's name column would dot its longest name");
_Static_assert(UI_QUICK_VALUE_W >= (9 * UI_FONT_BODY_PX) / 2,
               "the quick panel's value column would dot its longest value");
/* And the switch has to fit in that same column, since the two kinds of row
 * share the right edge. */
_Static_assert(UI_QUICK_VALUE_W >= UI_QUICK_SWITCH_W,
               "the quick panel's switch is wider than the column it sits in");
_Static_assert(UI_QUICK_SWITCH_H <= UI_QUICK_ROW_H - 4,
               "the quick panel's switch is taller than its row");

/* The Yandex pairing screen: a status line under the strip and a panel with
 * the code in the display face, the address in the icon face and the
 * countdown in the body face. Placed by eye on the first panel and left
 * where they were on the larger ones, which had the room; the short panel
 * takes the whole group over. */
#ifndef UI_YANDEX_STATUS_Y
#define UI_YANDEX_STATUS_Y 44
#endif
#ifndef UI_YANDEX_PANEL_Y
#define UI_YANDEX_PANEL_Y 70
#endif
#ifndef UI_YANDEX_CODE_Y
#define UI_YANDEX_CODE_Y 6
#endif
#ifndef UI_YANDEX_URL_Y
#define UI_YANDEX_URL_Y 66
#endif
#ifndef UI_YANDEX_COUNTDOWN_Y
#define UI_YANDEX_COUNTDOWN_Y 98
#endif
#ifndef UI_YANDEX_PANEL_H
#define UI_YANDEX_PANEL_H 122
#endif
_Static_assert(UI_YANDEX_PANEL_Y + UI_YANDEX_PANEL_H <= TFT_HEIGHT,
               "the Yandex pairing panel runs off the bottom of the panel");
_Static_assert(UI_YANDEX_COUNTDOWN_Y + UI_FONT_BODY_LINE_H <= UI_YANDEX_PANEL_H,
               "the Yandex countdown runs off its panel");

/* The one number in this file that is time rather than geometry, and it is
 * here for the same reason as the rest: it is arithmetic over the panel, so it
 * can be checked without one.
 *
 * ui_task warns when a single lv_timer_handler() pass takes longer than this.
 * What it is watching for is a pass that never returns - LVGL looping inside
 * one call, which from the outside is only a frozen screen - so the threshold
 * has to sit above what a legitimate full repaint costs, and a full repaint is
 * what every screen change is.
 *
 * That cost is two things. The frame's time on the wire is exact: every pixel,
 * at what the panel takes per pixel, at the bus clock. The rest is per-pixel
 * and not per-byte - LVGL producing the pixels, and the copy and colour
 * conversion between its buffer and the bus - so it is written as a rate. The
 * rate here, 1.81 us/px, is the 320x240 panel's: it is what that screen's
 * roughly 200 ms change leaves once its 61 ms of wire is taken out, and it is
 * what keeps this expression at exactly the 400 ms that used to be typed here.
 *
 * The 480x320 panel was measured directly on 2026-09-05 and comes out lower,
 * 1.03 us/px - 249 ms for a full frame, of which 92 is the wire at 40 MHz - so
 * it gets margin rather than a tighter number. That is the right way round: a
 * warning about a pass that never ends wants to be quiet about every pass that
 * does. One pass there still trips it and the reading is not the panel's: the
 * player screen's first draw at boot takes a second and more, of which only
 * 217 ms is the flush, and it lands inside the HTTPS handshake - three
 * certificate validations fall within the one call. Whether the rest is the UI
 * task losing the core to that work or the cost of drawing that screen the
 * first time has not been separated; either way it does not recur, and the
 * screen really is frozen for it.
 *
 * Twice the modelled cost, so an ordinary screen change never trips it. */
#define UI_FRAME_WIRE_MS \
    ((TFT_WIDTH * TFT_HEIGHT * TFT_PIXEL_WIRE_BYTES * 8) / (DISPLAY_PIXEL_CLOCK_HZ / 1000))
#define UI_FRAME_RENDER_MS ((TFT_WIDTH * TFT_HEIGHT * 181) / 100000)
#define UI_REPAINT_WARN_MS (2 * (UI_FRAME_WIRE_MS + UI_FRAME_RENDER_MS))

/* Rows fit or they do not, and the count is the space left over divided by the
 * pitch rather than a number per panel. Landscape comes out at 5 list rows and
 * 6 settings rows, portrait at 7 and 9 - the four literals these replace.
 *
 * A row past the end used to be invisible rather than clipped, because the
 * notice line is opaque and painted after the rows: the mistake had to be
 * caught by an assertion or not at all. Dividing instead of counting is what
 * makes it impossible. */
#define UI_STATION_LIST_MAX_ROWS \
    ((unsigned)((TFT_HEIGHT - UI_LIST_ROW_Y - UI_LIST_TAIL_H) / UI_LIST_ROW_PITCH))
#define UI_SETTINGS_MAX_ROWS                                                    \
    (1U + (unsigned)((UI_SET_BAND_Y - UI_SET_NOTICE_H - UI_SET_ROW_Y - UI_SET_ROW_H) / \
                     UI_SET_ROW_PITCH))
/* Three is the narrowest the ring goes, so a panel where even that runs off
 * the edge has no carousel at all and has to be caught here. */
_Static_assert(UI_FEED_CENTER_X - UI_FEED_INNER_DX - UI_FEED_ICON_MEDIUM_PX / 2 >= 4,
               "the carousel does not fit this panel even at three slots");
/* The selected tile is the tallest thing between the title and the row of
 * dots, and it grows about its own axis. Down here rather than beside the
 * carousel's other numbers because both the axis and the dot row are settled
 * later - one by the shape file, one by the panel's height. */
_Static_assert(UI_FEED_AXIS_Y + UI_FEED_TILE / 2 <= UI_FEED_DOT_Y - 6,
               "the carousel's tile reaches the row of dots below it");
_Static_assert(UI_FEED_ICON_LARGE_PX <= UI_FEED_TILE,
               "the carousel's selected icon is bigger than the tile it sits in");

/* The chevron is drawn from its position rightwards, so the face's own width
 * is what decides whether it lands on the panel. */
_Static_assert(UI_SET_CHEVRON_X + UI_FONT_ICON_PX <= TFT_WIDTH - UI_CONTENT_X,
               "the settings screen's scroll chevron runs off the right edge");
/* And it stands level with a row, in that row's own band - there is nowhere
 * else for it to go, with ten pixels between the strip and the first row and
 * the notice line and the address band under the last. So it has to fit the
 * row's height as well as the margin's width. */
_Static_assert(UI_FONT_ICON_PX <= UI_SET_ROW_H,
               "the settings screen's scroll chevron is taller than the row it stands beside");
/* A row with a switch starts past the switch and ends at that column; what is
 * left has to be enough to read a field name in. */
_Static_assert(UI_SET_ROW_RIGHT - UI_SET_SWITCH_TEXT_X >= 120,
               "the settings screen's switch rows have no room left for their text");
/* And the index has to be wider than the digits that go in it, or the number
 * is printed against the name it labels. */
_Static_assert(UI_LIST_NUMBER_W > UI_FONT_TITLE_PX * 1274 / 1000,
               "the station index leaves no gap before the name");
/* The weather ends before the clock with the clock's own air to spare - the
 * reading is the only thing in the strip to its right until the clock. */
/* The crescent itself has to fit on every panel, digits or no digits: without
 * it there is no indicator at all, and a mark drawn under the signal bars
 * would be worse than none. */
_Static_assert(UI_STRIP_SLEEP_ICON_X + UI_STRIP_SLEEP_ICON_PX + 4 <= UI_STRIP_BARS_X,
               "no room beside the clock for the sleep timer's mark");
_Static_assert(UI_STRIP_WEATHER_TEXT_X + UI_STRIP_WEATHER_TEXT_W + 4 <= UI_STRIP_CLOCK_X,
               "the weather runs into the clock");
_Static_assert(UI_STRIP_WEATHER_ICON_PX <= UI_STRIP_H - 2,
               "the weather icon is taller than the status strip");
_Static_assert(UI_STATION_LIST_MAX_ROWS >= 3U,
               "fewer than three list rows fit this panel");
_Static_assert(UI_SETTINGS_MAX_ROWS >= 3U,
               "fewer than three settings rows fit above the web band");

/* The About overlay: a title, a few readings, and the address at the bottom.
 * Sized off the faces rather than typed, like everything else here, so the
 * 480x320 panel spaces it out and the 240x320 one does not run off the end.
 *
 * It covers the settings screen whole, strip included - there is nothing on
 * that screen it needs to leave visible, and a cover is what the QR overlay
 * beside it already does. */
#ifndef UI_ABOUT_TITLE_Y
#define UI_ABOUT_TITLE_Y 12
#endif
#ifndef UI_ABOUT_ROW_Y
#define UI_ABOUT_ROW_Y (UI_ABOUT_TITLE_Y + UI_FONT_TITLE_LINE_H + 10)
#endif
#ifndef UI_ABOUT_ROW_PITCH
#define UI_ABOUT_ROW_PITCH (UI_SRC_LINE_H + 2)
#endif
/* Firmware, when it was built, the web assets, the framework, and a line that
 * speaks up only when the first and the third disagree. */
#define UI_ABOUT_ROWS 5U
/* The two lines pinned to the bottom: who to write to, and how to leave. The
 * air around them is the shape's to trim - the short panel has none to give. */
#ifndef UI_ABOUT_AUTHOR_Y
#define UI_ABOUT_AUTHOR_Y (TFT_HEIGHT - 2 * UI_SRC_LINE_H - 12)
#endif
#ifndef UI_ABOUT_HINT_Y
#define UI_ABOUT_HINT_Y (TFT_HEIGHT - UI_SRC_LINE_H - 6)
#endif
_Static_assert(UI_ABOUT_HINT_Y + UI_SRC_LINE_H <= TFT_HEIGHT,
               "the About screen's last line runs off the panel");
_Static_assert(UI_ABOUT_ROW_Y + (int)UI_ABOUT_ROWS * UI_ABOUT_ROW_PITCH <= UI_ABOUT_AUTHOR_Y,
               "the About screen's rows run into the address at the bottom");


#define UI_LIST_RULE_Y (UI_LIST_ROW_Y + (int)UI_STATION_LIST_MAX_ROWS * UI_LIST_ROW_PITCH + 6)
#define UI_LIST_PROGRESS_Y (UI_LIST_RULE_Y + 8)
_Static_assert(UI_LIST_PROGRESS_Y + UI_SRC_PROGRESS_H <= TFT_HEIGHT,
               "the list's position bar runs off the bottom of the panel");

/* Twenty blocks between the L/R marks and the right margin. The block and the
 * gap both come out of the width instead of being set per panel: a 320 px
 * panel gives a pitch of 14 and a 240 px one 10, which split into 11 + 3 and
 * 8 + 2 - exactly the pairs that were written by hand.
 *
 * The count is the meter's resolution and stays. Twenty is also the number
 * LVGL can afford to see change at once - see the invalidation note in
 * ui_update_vu_meter(). */
#define UI_VU_SEGMENTS 20U
#define UI_VU_SEGMENT_PITCH ((TFT_WIDTH - UI_CONTENT_X - UI_SRC_VU_X) / (int)UI_VU_SEGMENTS)
#define UI_VU_SEGMENT_GAP (UI_VU_SEGMENT_PITCH / 4)
#define UI_VU_SEGMENT_W (UI_VU_SEGMENT_PITCH - UI_VU_SEGMENT_GAP)
_Static_assert(UI_VU_SEGMENT_W >= 4, "the level meter's blocks are too narrow to read");
/* Twenty blocks and nineteen gaps, and the right margin. */
_Static_assert(UI_SRC_VU_X + (int)UI_VU_SEGMENTS * UI_VU_SEGMENT_PITCH - UI_VU_SEGMENT_GAP <=
                   TFT_WIDTH - UI_CONTENT_X,
               "the level meter runs off the panel");

/* The two rules frame the meter, so the gap below is derived from the gap
 * above instead of being typed in again. Written out by hand they drifted to
 * 10 and 17 px, which read as the meter having slipped upwards. */
#define UI_SRC_VU_GAP (UI_SRC_VU_Y - (UI_SRC_RULE_TOP + 1))
#define UI_SRC_VU_BOTTOM (UI_SRC_VU_Y + UI_SRC_VU_PITCH + UI_SRC_VU_BLOCK_H)
#define UI_SRC_RULE_BOTTOM (UI_SRC_VU_BOTTOM + UI_SRC_VU_GAP)
/* Equalising the frame freed seven pixels; they go into the space around the
 * progress bar, which was pressed against the rule above it and the times
 * below. */
#define UI_SRC_PROGRESS_Y (UI_SRC_RULE_BOTTOM + 8)

/* The text block must clear the tile above it whichever way the two are
 * arranged - side by side it always does, stacked it is the thing to check. */
_Static_assert(UI_SRC_ROW_TITLE >= UI_SRC_ART_Y + UI_SRC_ART_SIZE ||
                   UI_SRC_TEXT_X >= UI_SRC_ART_X + UI_SRC_ART_SIZE,
               "the player's text runs over its cover art");
/* And so must the stream readings, which are beside the tile on one panel and
 * on the other side of it on the other. */
_Static_assert(UI_SRC_STREAM_X >= UI_SRC_ART_X + UI_SRC_ART_SIZE ||
                   UI_SRC_STREAM_X + UI_SRC_STREAM_W <= UI_SRC_ART_X ||
                   UI_SRC_STREAM_Y >= UI_SRC_ART_Y + UI_SRC_ART_SIZE,
               "the player's stream readings run over its cover art");
/* The strip stands where the reading's text stands, and when that is the
 * footer row it must stop short of the like mark that follows it. Off that
 * row it only has to be on the panel. */
_Static_assert(UI_SRC_BUFFER_Y != UI_SRC_FOOT_Y ||
                   UI_SRC_BUFFER_X + UI_BUFFER_GRAPH_W <= UI_SRC_LIKE_X,
               "the buffer graph runs into the like mark");
_Static_assert(UI_SRC_BUFFER_X + UI_BUFFER_GRAPH_W <= TFT_WIDTH - UI_CONTENT_X,
               "the buffer graph runs off the right edge");
_Static_assert(UI_SRC_BUFFER_GRAPH_Y + UI_SRC_BUFFER_GRAPH_H <= TFT_HEIGHT,
               "the buffer graph runs off the bottom of the panel");
/* The levelling's reading: over the volume figure, right edge on its right
 * edge, in the strip between the meter's lower rule and the footer. A face a
 * step below the figure's - a 12 px one made for it where the body is 14,
 * since nothing smaller existed. Wide enough for "−9 дБ" and "макс". */
#if UI_FONT_BODY_PX > 14
#define UI_SRC_LEVEL_PX 14
#define UI_SRC_LEVEL_LINE_H UI_FONT_CYRILLIC_14_LINE_H
#else
#define UI_SRC_LEVEL_PX 12
#define UI_SRC_LEVEL_LINE_H UI_FONT_LEVEL_12_LINE_H
#endif
#define UI_SRC_LEVEL_W 52
/* Where the volume figure ends: a shape that right-aligns it names the edge
 * (UI_SRC_VOLUME_TEXT_RIGHT); the rest leave it left-aligned at its x with
 * room for three digits. */
#ifdef UI_SRC_VOLUME_TEXT_RIGHT
#define UI_SRC_VOLUME_END UI_SRC_VOLUME_TEXT_RIGHT
#else
#define UI_SRC_VOLUME_END (UI_SRC_VOLUME_TEXT_X + 26)
#endif
#define UI_SRC_LEVEL_X (UI_SRC_VOLUME_END - UI_SRC_LEVEL_W)
#define UI_SRC_LEVEL_Y (UI_SRC_FOOT_Y - UI_SRC_LEVEL_LINE_H)
_Static_assert(UI_SRC_LEVEL_Y > UI_SRC_RULE_BOTTOM,
               "the levelling's reading runs over the meter's lower rule");
_Static_assert(UI_SRC_LEVEL_X + UI_SRC_LEVEL_W <= TFT_WIDTH,
               "the levelling's reading runs off the panel");
/* Three digits of volume, and the right margin every other block keeps. */
_Static_assert(UI_SRC_VOLUME_END <= TFT_WIDTH,
               "the player's volume reading runs off the panel");
_Static_assert(UI_SRC_FOOT_Y + UI_SRC_LINE_H <= TFT_HEIGHT,
               "the player's footer runs off the bottom of the panel");
/* The cover is drawn as a square tile and everything below it runs the full
 * width, so the tile has to finish above the first of those. Nothing checked
 * this while every panel used the same 96 px square; the moment the size
 * became the shape's to choose, a tile grown one step too far would have been
 * a rule drawn across the album art. */
_Static_assert(UI_SRC_ART_Y + UI_SRC_ART_SIZE <= UI_SRC_RULE_TOP ||
                   UI_SRC_BODY_X >= UI_SRC_ART_X + UI_SRC_ART_SIZE,
               "the player's cover art runs into the rule below it");
/* A body that starts beside the cover still has to be wide enough for the
 * meter and the footer; the meter's own assertion says whether it is. The
 * cover, in that arrangement, must also not reach the bottom of the panel. */
_Static_assert(UI_SRC_BODY_W >= 120, "the player's body is too narrow");
/* And the note that stands in for a missing cover has to sit inside the tile
 * it is centred on. It is a bitmap and not a face any more, so nothing bounds
 * it from above the way LVGL's largest Montserrat bounded the glyph: a shape
 * that asked for a note bigger than its square would draw one clipped to it. */
_Static_assert(UI_SRC_ART_NOTE_PX <= UI_SRC_ART_SIZE,
               "the player's empty-cover note is bigger than the tile it sits in");
/* The rows a shape file places have to stay in order and clear the footer;
 * a transposed pair reads as a plausible layout right up to the screen. */
_Static_assert(UI_SRC_ROW_TITLE <= UI_SRC_ROW_TRACK &&
                   UI_SRC_ROW_TRACK < UI_SRC_ROW_ARTIST &&
                   UI_SRC_ROW_ARTIST < UI_SRC_RULE_TOP &&
                   UI_SRC_RULE_TOP < UI_SRC_VU_Y,
               "the player's rows are out of order");
_Static_assert(UI_SRC_RULE_BOTTOM < UI_SRC_FOOT_Y,
               "the player's footer collides with the meter above it");
#if !UI_SRC_PAUSE_CENTRED
_Static_assert(UI_SRC_PAUSE_X >= 0 && UI_SRC_PAUSE_X + UI_SRC_PAUSE_SIZE <= TFT_WIDTH &&
                   UI_SRC_PAUSE_Y >= 0 && UI_SRC_PAUSE_Y + UI_SRC_PAUSE_SIZE <= TFT_HEIGHT,
               "the pause badge is off the panel");
#endif

/* The weather screensaver (ui_weather_saver.h): the faces and picture sizes
 * of its three bands - the clock and the current weather on top, the
 * readings, three days of forecast - laid out in ui.c from these. The
 * defaults are the 480 px landscape panel's, which is what the screen was
 * drawn for; a shape that has not had its own look takes them over in its
 * file. Picture sizes are ones tools/gen_weather_icons.py emits, and fonts
 * ones that exist: a size nobody drew is a link error, not a blank. */
#ifndef UI_WX_BIG_PX
// The clock and the temperature, in the bold digit face.
#define UI_WX_BIG_PX 56
// The readings' figures, the date, the forecast's temperatures.
#define UI_WX_TEXT_PX 20
// The names under the figures, the sky line, the source.
#define UI_WX_SMALL_PX 14
#define UI_WX_ICON_PX 80
#define UI_WX_DAY_ICON_PX 48
#define UI_WX_PICTO_PX 20
// From the panel's edge to everything, before the shift.
#define UI_WX_MARGIN 12
// How far the whole screen walks, a pixel a minute, against burn-in.
#define UI_WX_SHIFT_PX 4
// Whether the bottom band - three days - is drawn at all.
#define UI_WX_FORECAST 1
/* A forecast day's low and high, a step under the figures: "+10…+12°" in
 * the text face is wider than what a third of the panel leaves beside the
 * day's picture. */
#define UI_WX_RANGE_PX 18
// Clock left and weather right (0), or the two centred one over the other.
#define UI_WX_PORTRAIT 0
// The readings as three columns (0) or a row each.
#define UI_WX_READING_ROWS 0
// A day as its picture with the figures beside it (0), or stacked.
#define UI_WX_DAYS_STACKED 0
// The service's name in the corner.
#define UI_WX_SOURCE 1
// The names under the readings' figures, in the column layout.
#define UI_WX_READING_NAMES 1
// The wind's point in letters beside its speed; else the arrow alone says it.
#define UI_WX_WIND_POINT 1
// The space above each rule between the bands; a little more under it.
#define UI_WX_GAP 6
// The degree sign after a forecast day's range.
#define UI_WX_RANGE_DEGREE 1
// "ощущ. +3°" rather than "ощущается +3°", for the picture's room.
#define UI_WX_FEELS_BRIEF 0
#endif
/* Added after the shapes had their own sets, so defaulted on their own: a
 * layout file says them only to differ. */
#ifndef UI_WX_RANGE_ONE_PLUS
// A warm day's high without its plus - see ui_wx_day_range_text().
#define UI_WX_RANGE_ONE_PLUS 0
#endif
#ifndef UI_WX_DAY_GAP
// Between a day's picture and its figures, when they sit beside it.
#define UI_WX_DAY_GAP 6
#endif

/* ---- the minimal style ---------------------------------------------------
 *
 * One frame for every source, stacked the same way on every shape: the
 * status row, the number, the name, the track and its performer from the
 * top; the captions under the line, the line, and the stream parameters from
 * the bottom; the spectrum centred in what is left between them - which is
 * where it sits on every mockup, and the only part of the frame that can give
 * up height. A shape says a few numbers in its layout file and everything
 * else follows here, so a font that grows moves the rows rather than
 * overlapping them, and a shape that cannot hold its frame does not build. */
// The status row carries the clock in the small face, the tallest in it.
#define UI_MIN_STATUS_Y UI_MIN_PAD_TOP
/* The source's name in the status row, shortened ("РАДИО") where the row is
 * too narrow for the long one beside the number and the marks on the right. */
#ifndef UI_MIN_SOURCE_SHORT
#define UI_MIN_SOURCE_SHORT UI_MIN_NARROW
#endif
#define UI_MIN_STATUS_H UI_MIN_SMALL_LINE_H
#define UI_MIN_W (TFT_WIDTH - 2 * UI_MIN_PAD_X)
#define UI_MIN_BELOW_STATUS_Y (UI_MIN_STATUS_Y + UI_MIN_STATUS_H + UI_MIN_GAP)
#define UI_MIN_INDEX_Y UI_MIN_BELOW_STATUS_Y
#define UI_MIN_TITLE_Y \
    (UI_MIN_INDEX_IN_STATUS ? UI_MIN_BELOW_STATUS_Y : UI_MIN_INDEX_Y + UI_MIN_SMALL_LINE_H)
#define UI_MIN_TITLE_H (UI_MIN_TITLE_LINES * UI_MIN_TITLE_LINE_H)
#define UI_MIN_TRACK_Y (UI_MIN_TITLE_Y + UI_MIN_TITLE_H)
#define UI_MIN_ARTIST_Y (UI_MIN_TRACK_Y + UI_MIN_BODY_LINE_H)
#define UI_MIN_TEXT_END \
    (UI_MIN_TRACK_ONE_LINE ? UI_MIN_ARTIST_Y : UI_MIN_ARTIST_Y + UI_MIN_SMALL_LINE_H)
/* The tuner's frequency is its first and largest line whatever else it has
 * (Ден, 2026-12-15): it is what the station is found by. The name and the
 * radiotext follow it in the rows the performer and the station take
 * elsewhere, moved down to sit under the digits. */
#define UI_MIN_FREQ_Y UI_MIN_TITLE_Y
#define UI_MIN_FM_NAME_Y (UI_MIN_FREQ_Y + UI_MIN_FREQ_LINE_H)
#define UI_MIN_FM_TEXT_Y (UI_MIN_FM_NAME_Y + UI_MIN_BODY_LINE_H)
#define UI_MIN_FREQ_END \
    (UI_MIN_TRACK_ONE_LINE ? UI_MIN_FM_TEXT_Y : UI_MIN_FM_TEXT_Y + UI_MIN_SMALL_LINE_H)

#define UI_MIN_BAR_H 2
#define UI_MIN_CAPTIONS_Y (TFT_HEIGHT - UI_MIN_PAD_BOTTOM - UI_MIN_CAPTION_LINE_H)
#define UI_MIN_BAR_Y (UI_MIN_CAPTIONS_Y - UI_MIN_BAR_GAP - UI_MIN_BAR_H)
#define UI_MIN_PARAMS_H (UI_MIN_PARAMS_LINES * UI_MIN_CAPTION_LINE_H)
#define UI_MIN_PARAMS_Y (UI_MIN_BAR_Y - UI_MIN_BAR_GAP - UI_MIN_PARAMS_H)

// A pixel between cells, as on a display made of them.
#define UI_MIN_SPECTRUM_CELL_GAP 1
#define UI_MIN_SPECTRUM_H \
    (UI_MIN_SPECTRUM_ROWS * (UI_MIN_SPECTRUM_CELL_H + UI_MIN_SPECTRUM_CELL_GAP) - \
     UI_MIN_SPECTRUM_CELL_GAP)
#define UI_MIN_SPECTRUM_Y \
    (UI_MIN_TEXT_END + (UI_MIN_PARAMS_Y - UI_MIN_TEXT_END - UI_MIN_SPECTRUM_H) / 2)
/* Columns share the width whole pixels at a time; the remainder goes to the
 * columns from the left, one each, so the strip still ends at the margin. */
#define UI_MIN_SPECTRUM_COL_W \
    ((UI_MIN_W - (UI_MIN_SPECTRUM_COLS - 1) * UI_MIN_SPECTRUM_COL_GAP) / UI_MIN_SPECTRUM_COLS)

#define UI_MIN_LIST_Y UI_MIN_BELOW_STATUS_Y
#define UI_MIN_LIST_ROWS \
    ((TFT_HEIGHT - UI_MIN_LIST_PAD_BOTTOM - UI_MIN_LIST_Y) / UI_MIN_LIST_ROW_H)

_Static_assert(UI_MIN_TEXT_END + UI_MIN_SPECTRUM_H + 2 <= UI_MIN_PARAMS_Y,
               "the minimal frame's spectrum has no room between the text and the parameters");
_Static_assert(UI_MIN_FREQ_END <= UI_MIN_SPECTRUM_Y,
               "the minimal frame's FM frequency and station name run into the spectrum");
_Static_assert(UI_MIN_SPECTRUM_COL_W >= 2, "the minimal spectrum's columns are under 2 px");
_Static_assert(UI_MIN_LIST_ROW_H >= UI_MIN_EMPH_LINE_H + 4,
               "a minimal list row is lower than its selected face");
_Static_assert(UI_MIN_LIST_ROWS >= 4, "a minimal list shows fewer than four rows");

