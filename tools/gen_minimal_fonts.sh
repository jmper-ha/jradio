#!/usr/bin/env bash
# Generate a Roboto Condensed face for the minimal style.
#
# The minimal style (Settings > Display > Стиль, Ден 2026-12-15) draws in
# Roboto Condensed: narrow, so a station name fits where DejaVu's would be cut,
# and quiet enough for a screen that is mostly black and grey. Two weights:
# Regular for everything read, Medium for what is looked at - the title, the
# selected row, the FM frequency. Light was in the mockups and is left out: a
# 4 bpp glyph of a 300-weight stroke on a TFT with no subpixel smoothing reads
# washed out, and grey does the job of "lighter" on the panel instead.
#
# Usage:
#     bash tools/gen_minimal_fonts.sh <regular|medium> <size> [digits]
#
# Compressed, like gen_ui_fonts.sh's faces, except the title faces of the
# larger panels (`uncompressed` below), which the running title redraws every
# step.
#
# "digits" makes a face of the FM frequency's characters only - the digits,
# the point and a space - which is what keeps a 72 px face small.
#
# The text range is what gen_ui_fonts.sh gives DejaVu, for the same reason:
# names arrive in whatever alphabet the album was released in. Less of it,
# because Roboto has less: the Cyrillic stops at 0x045F plus Ukrainian Ґ, and
# of the combining marks it carries a handful. Each face falls back to the
# DejaVu face of about its size (see ui_fonts_init), so a character Roboto lacks
# is still drawn, only in the other face, rather than as a box.
#
# The fonts are Google Fonts' static instances of Roboto Condensed v31, under
# the SIL Open Font License 1.1 - components/ui/fonts/OFL-RobotoCondensed.txt:
#     https://fonts.googleapis.com/css2?family=Roboto+Condensed:wght@400;500
#     https://github.com/google/fonts/tree/main/ofl/robotocondensed
# They are not kept in the repository. Put them in a directory and name it in
# ROBOTO_CONDENSED_DIR as RobotoCondensed-Regular.ttf and -Medium.ttf.
#
# lv_font_conv comes from npm and npx will fetch it on first use.
set -euo pipefail

if [ $# -lt 2 ]; then
    sed -n '2,31p' "$0" >&2
    exit 2
fi

weight=$1
size=$2
kind=${3:-text}
project_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
dir=${ROBOTO_CONDENSED_DIR:?set ROBOTO_CONDENSED_DIR to the directory with the .ttf files}

case "${weight}" in
regular) font="${dir}/RobotoCondensed-Regular.ttf"; tag=r ;;
medium) font="${dir}/RobotoCondensed-Medium.ttf"; tag=m ;;
*) echo "weight is regular or medium" >&2; exit 2 ;;
esac
[ -f "${font}" ] || { echo "missing ${font}" >&2; exit 1; }

if [ "${kind}" = digits ]; then
    ranges=0x20,0x2E,0x30-0x39
    name="ui_font_rc_digits_${size}"
else
    ranges=0x20-0x7E,0xA0-0x17F,0x0300-0x0301,0x0303,0x0309,0x030F,0x2010-0x2011,0x2013-0x2015,0x2017-0x201E,0x2020-0x2022,0x2025-0x2027,0x2039-0x203A,0x0400-0x045F,0x0490-0x0491
    name="ui_font_rc_${tag}_${size}"
fi
out="${project_dir}/components/ui/${name}.c"

uncompressed=" m_28 m_38 "
compress=()
case "${uncompressed}" in *" ${tag}_${size} "*) [ "${kind}" = digits ] || compress=(--no-compress) ;; esac

npx --yes lv_font_conv "${compress[@]}" --font "${font}" --size "${size}" --bpp 4 \
    --format lvgl -r "${ranges}" --lv-font-name "${name}" -o "${out}"
# As in gen_ui_fonts.sh: LVGL is a managed component here.
sed -i 's|#include "lvgl/lvgl.h"|#include "lvgl.h"|' "${out}"
# The source path is this machine's; the header should say what was used.
sed -i "s|--font ${font}|--font $(basename "${font}")|" "${out}"
# Writable, not const: its fallback - the DejaVu face of about its size, which
# the layout picks - is set at start-up (ui_fonts_init), and naming it here
# would link that face into every build whether the layout uses it or not.
sed -i "s|^const lv_font_t ${name} = {|lv_font_t ${name} = {|" "${out}"

line_height=$(sed -n 's/.*\.line_height = \([0-9]*\).*/\1/p' "${out}" | head -1)
echo "wrote ${out} ($(wc -c < "${out}") bytes, line height ${line_height})"
