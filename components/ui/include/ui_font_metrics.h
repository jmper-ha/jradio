#pragma once

/* What each Cyrillic face measures, stated here rather than read from the font
 * at run time.
 *
 * The layout needs a line height before there is a program: rows are spaced by
 * the face they carry, and those spacings are compile-time constants that
 * assertions check against the panel. lv_font_t knows its own line_height, but
 * only once LVGL is running, which is far too late to refuse to build.
 *
 * So the number is copied here from the generated font's own header, and ui.c
 * checks the copy against the font at start-up - a mistyped line here would
 * otherwise show up as rows that overlap by a pixel or two on one screen.
 *
 * Kept apart from ui_fonts.h because ui_layout.h includes this and must not
 * drag in LVGL: the layout is arithmetic, and the host tests compile it. */

#define UI_FONT_CYRILLIC_14_LINE_H 19
#define UI_FONT_CYRILLIC_18_LINE_H 24
#define UI_FONT_CYRILLIC_20_LINE_H 24
#define UI_FONT_CYRILLIC_26_LINE_H 35
// The levelling's small face (ui_font_level_12.c), which is not a Cyrillic face.
#define UI_FONT_LEVEL_12_LINE_H 12
/* 18 and 20 sharing a line height is not a typo. Line height is set by the
 * tallest glyph in the face, and the 20 px one was built over a narrower
 * Cyrillic range that stops at 0x045F - it simply does not contain the letters
 * that make the others tall. The 14, 18 and 26 px faces all carry the range in
 * full, and their heights are a consistent 1.35 of the size. Which is the
 * better trade depends on the row: a face that drops a letter draws a box, and
 * the title face is what station names and track titles arrive in. */

/* Two levels, so the argument is expanded before it is pasted: the roles below
 * are given a size macro, not a literal. */
#define UI_FONT_LINE_H_(px) UI_FONT_CYRILLIC_##px##_LINE_H
#define UI_FONT_LINE_H(px) UI_FONT_LINE_H_(px)

/* The two roles the layout measures with. The faces themselves are named in
 * ui_fonts.h, which needs LVGL; a line height does not. */
#define UI_FONT_BODY_LINE_H UI_FONT_LINE_H(UI_FONT_BODY_PX)
#define UI_FONT_TITLE_LINE_H UI_FONT_LINE_H(UI_FONT_TITLE_PX)

/* The minimal style's faces, copied the same way from the files
 * tools/gen_minimal_fonts.sh wrote: Regular (r), Medium (m) and the Medium
 * digits of the FM frequency. */
#define UI_FONT_RC_R_11_LINE_H 14
#define UI_FONT_RC_R_13_LINE_H 17
#define UI_FONT_RC_R_14_LINE_H 18
#define UI_FONT_RC_R_15_LINE_H 18
#define UI_FONT_RC_R_16_LINE_H 21
#define UI_FONT_RC_R_17_LINE_H 21
#define UI_FONT_RC_R_20_LINE_H 25
#define UI_FONT_RC_M_17_LINE_H 21
#define UI_FONT_RC_M_20_LINE_H 26
#define UI_FONT_RC_M_24_LINE_H 29
#define UI_FONT_RC_M_28_LINE_H 36
#define UI_FONT_RC_M_38_LINE_H 47
#define UI_FONT_RC_DIGITS_40_LINE_H 29
#define UI_FONT_RC_DIGITS_44_LINE_H 32
#define UI_FONT_RC_DIGITS_48_LINE_H 34
#define UI_FONT_RC_DIGITS_56_LINE_H 42
#define UI_FONT_RC_DIGITS_60_LINE_H 44
#define UI_FONT_RC_DIGITS_72_LINE_H 54

#define UI_FONT_RC_LINE_H_(weight, px) UI_FONT_RC_##weight##_##px##_LINE_H
#define UI_FONT_RC_LINE_H(weight, px) UI_FONT_RC_LINE_H_(weight, px)
#define UI_MIN_CAPTION_LINE_H UI_FONT_RC_LINE_H(R, UI_MIN_CAPTION_PX)
#define UI_MIN_SMALL_LINE_H UI_FONT_RC_LINE_H(R, UI_MIN_SMALL_PX)
#define UI_MIN_BODY_LINE_H UI_FONT_RC_LINE_H(R, UI_MIN_BODY_PX)
#define UI_MIN_EMPH_LINE_H UI_FONT_RC_LINE_H(M, UI_MIN_EMPH_PX)
#define UI_MIN_TITLE_LINE_H UI_FONT_RC_LINE_H(M, UI_MIN_TITLE_PX)
#define UI_MIN_FREQ_LINE_H UI_FONT_RC_LINE_H(DIGITS, UI_MIN_FREQ_PX)
