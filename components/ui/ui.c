#include "ui.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "system_report.h"

#include "board.h"
#include "board_ws2812.h"
#include "board_config.h"
#include "board_display_profile.h"
#include "board_light.h"
#include "board_parts.h"
#include "device_settings.h"
#include "file_storage.h"
#include "player_control.h"
#include "wifi_provisioning.h"
#include "ui_about.h"
#include "ui_auto_backlight.h"
#include "ui_autoplay.h"
#include "ui_touch_gesture.h"
#include "board_touch.h"
#include "ui_buffer_graph.h"
#include "ui_busy_bar.h"
#include "ui_click_gesture.h"
#include "ui_draw_buffer.h"
#include "ui_fonts.h"
#include "ui_layout.h"
#include "ui_menu.h"
#include "ui_feed_icon_bitmaps.h"
#include "ui_feed_icons.h"
#include "ui_feed_model.h"
#include "ui_player_state.h"
#include "ui_quick_menu.h"
#include "ui_station_dial.h"
#include "ui_level_text.h"
#include "ui_minimal.h"
#include "audio_spectrum.h"
#include "ui_minimal_feed.h"
#include "ui_minimal_list.h"
#include "ui_minimal_view.h"
#include "ui_now_playing.h"
#include "ui_radio_text.h"
#include "ui_seek.h"
#include "ui_settings_model.h"
#include "ui_station_list.h"
#include "ui_text_scroll.h"
#include "alarm_schedule.h"
#include "sleep_timer.h"
#include "ui_status_bar.h"
#include "weather.h"
#include "ui_web_address.h"
#include "ui_yandex_screen.h"
#include "yandex_catalog.h"
#include "file_track_progress.h"

#include "audio_volume.h"
#include "bt_link.h"
#include "device_clock.h"
#include "dlna_source.h"
#include "ui_files_notice.h"
#include "ui_dlna_fallback.h"
#include "album_art.h"
#include "ui_vu_meter.h"
#include "ui_fm_tune.h"
#include "ui_knobs.h"
#include "ui_remote_keys.h"
#include "ui_peek.h"
#include "ui_screensaver.h"
#include "ui_weather_icon_bitmaps.h"
#include "ui_weather_saver.h"
#include "ui_theme.h"
#include "ui_wired_icon.h"
#include "esp_app_desc.h"
#include "ota_update.h"
#include "settings_csv.h"

/* The note on an empty cover tile, named at the size the shape file asks for.
 * Two levels so the size macro is expanded before it is pasted, the same shape
 * ui_fonts.h uses for its faces and ui_feed_icons.c for the carousel's
 * bitmaps; a size the generator never drew is a link error rather than a
 * blank tile. */
#define UI_SRC_ART_NOTE_(px) ui_feed_icon_music_note_##px
#define UI_SRC_ART_NOTE(px) UI_SRC_ART_NOTE_(px)

/* One LVGL band is one transfer to the panel, and no wider: board.c hands the
 * bus LCD_DRAW_LINES rows at a time, so a band twice that deep was split in
 * two anyway - the same SPI traffic for twice the internal DMA memory. On the
 * 480 px panels that memory is 19 200 bytes against 9 600, and this firmware
 * is short of exactly that kind: a Yandex track starting with the USB host up
 * left 11 KB internal and a 2 KB largest DMA block, and connections stopped
 * opening. */
#define UI_DRAW_BUFFER_LINES LCD_DRAW_LINES
#define UI_DRAW_BUFFER_SIZE ui_rgb565_draw_buffer_size(TFT_WIDTH, UI_DRAW_BUFFER_LINES)
#define UI_INPUT_QUEUE_LENGTH 16
/* Measured, not guessed: at 6144 the periodic health report found this task
 * down to 504 bytes of headroom - LVGL's rendering plus a logging call, with
 * an interrupt frame able to land on top at any moment. The peak draw was
 * around 5.6 KB then, which left 8192 with roughly 2.5 KB of margin.
 *
 * Raised to 10240 on 2026-09-18, when the quick panel took the least-seen
 * headroom from 3272 to 2696 bytes - the smallest of any task on the board.
 * The panel is meant to grow another row or two, and the cost of being wrong
 * here is a stack overflow in the task that owns the screen. */
#define UI_TASK_STACK_SIZE 10240
#define UI_TASK_PRIORITY 4

/* The screens share one palette - see ui_theme.h. These are the colours that
 * stay out of it because they mean something whatever the theme. */
/* The FM reception mark, stereo lit in a dark yellow. */
#define UI_COLOR_FM_STEREO 0xC9A227
/* Bluetooth's own blue, for the rune beside the volume bar. */
#define UI_COLOR_BLUETOOTH 0x3D9BFF
/* The optical socket's light, for the S/PDIF rune there. Not the error's red:
 * that one means "stop and read this", and a red mark by the volume would
 * read as something wrong with the sound. */
#define UI_COLOR_SPDIF 0xFF7043
/* Only ever a warning; never decoration, so it stays out of the theme. */
#define UI_COLOR_NOTICE 0xFFD54F
/* A state that is a failure rather than a step: "Connection error" and nothing
 * else so far. Red because it is the one line on the player screen the user is
 * meant to stop at, and in plain text it read like "Connecting..." at a
 * glance. */
#define UI_COLOR_ERROR 0xEF5350
/* Folder rows in the USB browser. Deliberately duller than the accent, which
 * means "this is the one playing" - a folder is a place, not a state. */
#define UI_COLOR_FOLDER 0xC08A1E

/* The theme in force. Read through ui_hex()/ui_color() everywhere a themed
 * colour is wanted; filled before the first screen is built. */
static ui_palette_t s_palette;

static uint32_t ui_hex(ui_role_t role)
{
    return s_palette.rgb[role];
}

static lv_color_t ui_color(ui_role_t role)
{
    return lv_color_hex(ui_hex(role));
}

/* A colour given to an object when it is built is a shared style per role,
 * not a local one: changing the theme then rewrites a style and LVGL repaints
 * whatever uses it, instead of every create function having to run again.
 * Colours that follow state - the selected row, a lit bar - stay local and are
 * set again by the update that owns them; ui_apply_theme() runs those. */
typedef enum {
    UI_PAINT_TEXT = 0,
    UI_PAINT_BG,
    UI_PAINT_BORDER,
    UI_PAINT_RECOLOR,
    UI_PAINT_COUNT,
} ui_paint_t;

static lv_style_t s_role_styles[UI_PAINT_COUNT][UI_ROLE_COUNT];
static bool s_role_style_made[UI_PAINT_COUNT][UI_ROLE_COUNT];

static void ui_role_style_fill(ui_paint_t paint, ui_role_t role)
{
    lv_style_t *style = &s_role_styles[paint][role];
    switch (paint) {
    case UI_PAINT_TEXT: lv_style_set_text_color(style, ui_color(role)); break;
    case UI_PAINT_BG: lv_style_set_bg_color(style, ui_color(role)); break;
    case UI_PAINT_BORDER: lv_style_set_border_color(style, ui_color(role)); break;
    case UI_PAINT_RECOLOR: lv_style_set_image_recolor(style, ui_color(role)); break;
    default: break;
    }
}

static void ui_paint(lv_obj_t *obj, ui_paint_t paint, ui_role_t role,
                     lv_style_selector_t selector)
{
    if (obj == NULL || paint >= UI_PAINT_COUNT || role >= UI_ROLE_COUNT) return;
    if (!s_role_style_made[paint][role]) {
        lv_style_init(&s_role_styles[paint][role]);
        ui_role_style_fill(paint, role);
        s_role_style_made[paint][role] = true;
    }
    lv_obj_add_style(obj, &s_role_styles[paint][role], selector);
}

static void ui_apply_theme(void);

/* A hairline in the gap under each row but the last, and the accent stripe
 * down the left edge of the row under the cursor - the same on every list
 * screen. Both are solid, one colour and no blending, and they move only when
 * the list does: nothing here is redrawn by the frames that keep the VU meter
 * and a marquee going. */
#define UI_LIST_DECOR_ROWS_MAX 24U
_Static_assert(UI_STATION_LIST_MAX_ROWS <= UI_LIST_DECOR_ROWS_MAX &&
                   UI_SETTINGS_MAX_ROWS <= UI_LIST_DECOR_ROWS_MAX &&
                   UI_MENU_ITEM_COUNT <= UI_LIST_DECOR_ROWS_MAX,
               "a list has more rows than its decoration has room for");
typedef struct {
    lv_obj_t *dividers[UI_LIST_DECOR_ROWS_MAX - 1U];
    lv_obj_t *mark;
    size_t rows;
    int32_t row_y;
    int32_t pitch;
    int32_t mark_inset;
    /* Rows with no gap between them, as the menu's are: a line then lies on
     * the edge of the row below, and would cut across the cursor's tile. */
    bool touching;
} ui_list_decor_t;

/* Built after the rows and whatever is drawn over their left edge, so the
 * stripe lands on top; the lines sit in the gaps and overlap nothing. The
 * line runs from `line_x` for `line_w` - inset to where the names start, so
 * it belongs to the list rather than ruling the screen. */
static void ui_list_decor_create(ui_list_decor_t *decor, lv_obj_t *screen, size_t rows,
                                 int32_t row_y, int32_t pitch, int32_t row_h,
                                 int32_t line_x, int32_t line_w)
{
    *decor = (ui_list_decor_t){.rows = rows, .row_y = row_y, .pitch = pitch,
                               .mark_inset = row_h >= 20 ? 4 : 3,
                               .touching = pitch <= row_h};
    for (size_t row = 0; row + 1U < rows; ++row) {
        lv_obj_t *divider = lv_obj_create(screen);
        lv_obj_remove_style_all(divider);
        lv_obj_set_pos(divider, line_x,
                       row_y + (int32_t)row * pitch + row_h + (pitch - row_h) / 2);
        lv_obj_set_size(divider, line_w, 1);
        lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, 0);
        ui_paint(divider, UI_PAINT_BG, UI_ROLE_DIVIDER, 0);
        lv_obj_add_flag(divider, LV_OBJ_FLAG_HIDDEN);
        decor->dividers[row] = divider;
    }
    decor->mark = lv_obj_create(screen);
    lv_obj_remove_style_all(decor->mark);
    lv_obj_set_pos(decor->mark, line_x, row_y + decor->mark_inset);
    lv_obj_set_size(decor->mark, 3, row_h - 2 * decor->mark_inset);
    lv_obj_set_style_radius(decor->mark, 1, 0);
    lv_obj_set_style_bg_opa(decor->mark, LV_OPA_COVER, 0);
    ui_paint(decor->mark, UI_PAINT_BG, UI_ROLE_ACCENT, 0);
    lv_obj_add_flag(decor->mark, LV_OBJ_FLAG_HIDDEN);
}

/* `shown` says which rows are on screen; a line goes only between two that
 * are, never trailing into the blanks of a short list. The stripe goes on
 * `cursor_row` at `mark_x`, or nowhere for a row past the end. */
static void ui_list_decor_update(ui_list_decor_t *decor, const bool *shown, size_t cursor_row,
                                 int32_t mark_x)
{
    for (size_t row = 0; row + 1U < decor->rows; ++row) {
        bool hidden = !(shown[row] && shown[row + 1U]);
        // Not across the cursor's tile, where the rows touch.
        if (decor->touching && (row == cursor_row || row + 1U == cursor_row)) hidden = true;
        if (hidden != lv_obj_has_flag(decor->dividers[row], LV_OBJ_FLAG_HIDDEN)) {
            if (hidden) lv_obj_add_flag(decor->dividers[row], LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(decor->dividers[row], LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (cursor_row >= decor->rows || !shown[cursor_row]) {
        lv_obj_add_flag(decor->mark, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_pos(decor->mark, mark_x,
                   decor->row_y + (int32_t)cursor_row * decor->pitch + decor->mark_inset);
    lv_obj_remove_flag(decor->mark, LV_OBJ_FLAG_HIDDEN);
}

/* The code covers the settings screen, and nothing on it moves - so unlike a
 * list there is no activity to measure, only how long it has been up. Long
 * enough for a phone to be fetched from another room, short enough that the
 * screen does not sit on a QR code all evening. */
#define UI_QR_IDLE_TIMEOUT_MS 30000U
/* How long a list waits with nothing on it before giving up and going back,
 * and how long an idle station list stays open. */
#define UI_RADIO_EMPTY_LIST_DELAY_MS 250U
/* Counted from the moment the source is up and the search is over, not from
 * the command: a search takes a second or two on its own, and a screen flipped
 * away during it would be flipping away from a resume that was about to
 * work. */
#define UI_DLNA_RESUME_LIST_DELAY_MS 1500U
/* And the whole wait gives up after this, so a select that was refused - no
 * network yet, the source switched off - does not leave the browser waiting to
 * open for the rest of the session. Longer than a search and a browse
 * together, which is what it is waiting out. */
#define UI_DLNA_RESUME_GIVE_UP_MS 20000U
#define UI_STATION_LIST_IDLE_TIMEOUT_MS 10000U
/* The "no drive" notice over a source that plays on: a line to read, not a
 * list to scroll, so it gives the player back sooner (Ден, 2026-11-21). */
#define UI_FILES_NOTICE_TIMEOUT_MS 3000U

static const char *TAG = "ui";
static QueueHandle_t s_input_queue;
/* Whether the queue above is the screen's own, made because the board has
 * none; the board's is not the screen's to delete. */
static bool s_input_queue_owned;

static void ui_release_input_queue(void)
{
    if (s_input_queue_owned && s_input_queue != NULL) vQueueDelete(s_input_queue);
    s_input_queue = NULL;
    s_input_queue_owned = false;
}
static ui_menu_state_t s_menu;
static lv_display_t *s_display;
static lv_obj_t *s_menu_screen;
static lv_obj_t *s_source_screen;
static lv_obj_t *s_menu_rows[UI_MENU_ITEM_COUNT];
static lv_obj_t *s_menu_icons[UI_MENU_ITEM_COUNT];
static lv_obj_t *s_menu_notice;
static lv_obj_t *s_feed_screen;
static lv_obj_t *s_feed_title;
static lv_obj_t *s_feed_notice;
static lv_obj_t *s_feed_icons[UI_FEED_SLOTS];
static lv_obj_t *s_feed_dots[UI_FEED_ITEM_COUNT];
static ui_feed_model_t s_feed_model;
/* The FM frequency in the seven-segment face. It stands where the title and
 * the track are on every other source, and those two are hidden under it. */
static lv_obj_t *s_source_fm_digits;
/* The FM reception, in place of the readings line: "Stereo", the signal as
 * rising steps, and an RDS mark. Each in a place of its own, so a change of
 * station or of signal moves nothing - the last of them is RDS, which comes
 * and goes, so nothing stands after it to be pushed about. */
#define UI_FM_SIGNAL_STEPS 5
static lv_obj_t *s_fm_marks;
static lv_obj_t *s_fm_stereo;
static lv_obj_t *s_fm_signal[UI_FM_SIGNAL_STEPS];
static lv_obj_t *s_fm_rds;
// What is on the marks now, so a pass that changes nothing redraws nothing.
static int s_fm_marks_stereo = -1;
static int s_fm_marks_signal = -1;
static int s_fm_marks_rds = -1;
/* The marks as shown, held until a new reading has lasted (ui_min_steady):
 * at the edge of reception the chip's stereo flag and level flip several
 * times a second, and the Minimal look already sat that out (Ден asked for
 * the same here, 2026-12-26). The hold is the Minimal one. */
#define UI_FM_MARK_HOLD_MS 1000U
static ui_min_steady_t s_fm_stereo_steady;
static ui_min_steady_t s_fm_signal_steady;
static ui_min_steady_t s_fm_rds_steady;
static lv_obj_t *s_source_status;
/* A line that scrolls when it does not fit.
 *
 * Two objects rather than one, because an LVGL label clips its text to its own
 * area: moving the label to scroll the text moves the clip with it, and the
 * text spills across the screen. So the box stays put and clips, and a label
 * inside it does the travelling. The box carries the styling - background,
 * radius, padding - and LVGL inherits text colour and font from it, so callers
 * style the box exactly as they styled the label it replaced. */
typedef struct {
    lv_obj_t *box;
    lv_obj_t *text;
    /* When the current line appeared, so the animation is a function of the
     * clock rather than of how many frames have been drawn. */
    uint32_t started_ms;
    int32_t applied_x;
    bool scrolling;
    /* Where a line that fits comes to rest. List rows leave it false and start
     * at the left margin; the player's column in portrait centres, or a short
     * track name would sit against the margin under a centred cover while the
     * three plain labels around it were centred. */
    bool centred;
} ui_scroller_t;

static ui_scroller_t s_source_detail;
/* The station's or the album's name over the track. It travels when it is too
 * long, as the track line does: a station's name cut to "Radio Paradise -
 * Mai..." told the listener less than the name scrolling by. */
static ui_scroller_t s_source_title;
/* The FM radiotext under the station's name, travelling when it is too long -
 * on the panels that have a row for it (UI_SRC_FM_TEXT_ROW). */
#if UI_SRC_FM_TEXT_ROW
static ui_scroller_t s_fm_text;
#endif
static lv_obj_t *s_source_stream;
#if UI_SRC_SOURCE_ROW
/* The row of sources, left to right in the carousel's order, the ones it does
 * not show left out. Slot by slot: the frame, its mark, and the source it
 * stands for. What was last drawn - the carousel's mask and the lit source -
 * so a pass that changes neither touches nothing. */
static lv_obj_t *s_source_row_box[UI_SRC_SOURCE_MAX];
static lv_obj_t *s_source_row_mark[UI_SRC_SOURCE_MAX];
static audio_source_t s_source_row_source[UI_SRC_SOURCE_MAX];
static ui_menu_visible_mask_t s_source_row_mask;
static audio_source_t s_source_row_lit;
static bool s_source_row_drawn;
// Where each frame stands, for a tap to be found in.
static int32_t s_source_row_px[UI_SRC_SOURCE_MAX];
static int32_t s_source_row_py[UI_SRC_SOURCE_MAX];
#if UI_SRC_SOURCE_FM_MOVES
/* The meter's frame and its two letters, kept to be moved on FM: the blocks
 * are s_source_vu already. */
static lv_obj_t *s_source_rule_top;
static lv_obj_t *s_source_rule_bottom;
static lv_obj_t *s_source_vu_mark[2];
#define UI_SRC_FM_RULE_BOTTOM \
    (UI_SRC_FM_VU_Y + UI_SRC_VU_PITCH + UI_SRC_VU_BLOCK_H + (UI_SRC_FM_VU_Y - UI_SRC_FM_RULE_TOP - 1))
_Static_assert(UI_SRC_FM_RULE_BOTTOM < UI_SRC_LEVEL_Y,
               "on FM the meter's bottom rule runs into the levelling reading");
#endif
_Static_assert(UI_SRC_SOURCE_MAX == UI_FEED_ITEM_COUNT - 1,
               "the row of sources is not one frame per carousel source");
#endif
static lv_obj_t *s_source_buffer;
/* The same reading as a strip: one object, whose bars are drawn into it from
 * the model below rather than being objects of their own. Both faces exist for
 * the life of the screen and one of them is hidden - building either on demand
 * would mean allocating on the poll loop, and the setting can change while the
 * player is on screen. */
static lv_obj_t *s_source_buffer_graph;
static ui_buffer_graph_t s_buffer_graph;
static lv_obj_t *s_source_artist;
/* Every screen carries the same strip, so it is built once and each screen
 * gets its own instance - LVGL objects belong to one parent, so they cannot be
 * moved between screens. Only the active screen's is refreshed. */
/* Four rising bars. Drawn rather than taken from a font: LVGL's symbol set has
 * one Wi-Fi glyph with no strength in it, and the strength is the half worth
 * showing. */
#define UI_WIFI_BARS 4

typedef struct {
    lv_obj_t *band;
    lv_obj_t *context;
    lv_obj_t *clock;
    lv_obj_t *rssi;
    // The reading's width the bars were last placed for.
    int32_t rssi_w;
    /* The weather, at the left edge: a picture and a reading. Both hidden
     * while there is nothing to show, and the screen's name is shown in
     * their place - see ui_status_strip_update_weather(). */
    lv_obj_t *weather_icon;
    lv_obj_t *weather_text;
    bool weather_shown;
    weather_icon_t weather_icon_kind;
    /* The sleep timer's crescent and the minutes beside it, hidden while no
     * timer is running - which is nearly always, so they cost a hidden object
     * and a compare. The reading last drawn, so a strip is only touched when
     * it changes rather than every pass. */
    lv_obj_t *sleep_icon;
    lv_obj_t *sleep_text;
    sleep_timer_reading_t sleep_reading;
    /* Whether that same icon is currently the alarm's bell rather than the
     * timer's crescent: one mark at a time in the one slot. */
    bool alarm_shown;
    lv_obj_t *bars[UI_WIFI_BARS];
    /* Per strip, not shared: only the active screen's is refreshed, so a
     * shared cache would go stale the moment the screen changed and leave the
     * new strip painted at whatever it was built with. */
    uint32_t bar_colour[UI_WIFI_BARS];
    /* On the cable the first of the four is the box the wired mark is drawn
     * in, and the rest hide: no new objects, the pool has no room for them. */
    bool wired;
} ui_status_strip_t;

static void ui_status_wired_draw(lv_event_t *event);

static ui_status_strip_t s_source_strip;
static ui_status_strip_t s_menu_strip;
static ui_status_strip_t s_feed_strip;
static ui_status_strip_t s_list_strip;
static ui_status_strip_t s_yandex_strip;
static lv_obj_t *s_source_art;
/* The note drawn on the empty tile, its own object rather than the tile's
 * text: it is a bitmap now, and it is hidden while a cover is up. It used to
 * be left underneath, which was invisible only as long as every cover was
 * square and filled the tile - a portrait picture is fitted inside the square
 * and leaves a margin down each side for the note to show through. */
static lv_obj_t *s_source_art_note;
/* The cover sits on top of the placeholder tile rather than replacing it. The
 * two change over often - every track, and back to nothing the moment the
 * radio is selected - and showing or hiding one object is steadier than
 * rebuilding the other. */
static lv_obj_t *s_source_cover;
static lv_image_dsc_t s_source_cover_dsc;
/* The screen's own copy of the pixels, so LVGL can draw from them whenever it
 * likes without the playback task writing underneath it. */
static uint16_t *s_source_cover_pixels;
static unsigned int s_source_cover_generation;
static lv_obj_t *s_source_volume;
/* The levelling's correction, small, over the volume figure. */
static lv_obj_t *s_source_level;
static lv_obj_t *s_source_volume_bar;
static lv_obj_t *s_source_volume_icon;
#ifdef UI_SRC_BT_ICON_X
static lv_obj_t *s_source_bt_icon;
#endif
/* Where the sound goes, as the rune beside the volume says it. */
typedef enum {
    UI_SOUND_OUT_LOCAL = 0,
    UI_SOUND_OUT_BLUETOOTH,
    UI_SOUND_OUT_SPDIF,
} ui_sound_out_t;
static ui_sound_out_t s_source_sound_out;
/* The like mark, between the buffer reading and the volume. Only the rotor's
 * tracks have one, so it is hidden for every other source rather than shown
 * empty - an empty heart on a radio station would offer something the button
 * cannot do there. */
static lv_obj_t *s_source_like;
/* What the heart is currently drawing: -1 nothing, 0 empty, 1 filled. Swapping
 * the bitmap invalidates the area, and this is decided on every pass of a
 * 10 ms loop while the mark changes about once a track. */
static int8_t s_source_like_shown = -1;
static lv_obj_t *s_source_pause;
static lv_obj_t *s_source_progress;
/* Four rising bars. Drawn rather than taken from a font: LVGL's symbol set has
 * one Wi-Fi glyph with no strength in it, and the strength is the half worth
 * showing. */
/* The volume step before the settings are read. Five percent is 2 dB on this
 * curve - a step you can hear without hunting, and 20 clicks from silence to
 * full - and it is where the setting starts out. */
#define UI_VOLUME_STEP_PERCENT 5
/* How long the knob has to be still before the setting is written to flash.
 * Long enough to cover a whole gesture, short enough that a power cut right
 * after adjusting is unlikely to lose it. */
#define UI_VOLUME_SETTLE_MS 1500U
/* Same deal as the volume, and for the same reason: the panel follows the knob
 * on the very next detent, settings.csv follows once it stops turning. */
#define UI_BRIGHTNESS_SETTLE_MS 1500U
/* How long the quick panel takes to come down from the top edge, and to go
 * back up.
 *
 * Measured, not chosen: one frame of this window is the window's own area plus
 * the strip it uncovers, and on the 320x480 panel that is 35-45 ms - so this
 * is five or six frames. Set it to 0 and the window simply appears, which is
 * the fallback if a slower panel turns the slide into the stepping motion the
 * screensaver's first three attempts had. */
#define UI_QUICK_SLIDE_MS 180U
/* The sleep timer's last seconds. The music is taken down rather than cut
 * off: waking up to the last half-second of a song at full volume is what a
 * sleep timer exists to avoid, and ten seconds is long enough to be a fade
 * and short enough that the device is not left playing quietly for a minute
 * after its time. The ramp is on the output only - settings.csv is never
 * written with it, so the level the listener chose is what the device wakes
 * at. */
#define UI_SLEEP_FADE_MS 10000U

/* Going to sleep: how long the stream is given to stop before the power goes
 * anyway. Bounded because a source that will not stop must not keep the board
 * awake with its screen already dark. */
#define UI_SLEEP_STOP_WAIT_MS 2000
/* And how long the module is given to answer "off". Short: a module that is
 * not talking loses power a moment later either way. */
#define UI_SLEEP_BT_TIMEOUT_MS 500U

static lv_obj_t *s_source_vu[2][UI_VU_SEGMENTS];
/* Colour last written to each block, so an unchanged one is left alone; see
 * ui_update_vu() for why that matters so much. 0 is not a colour any block
 * takes, so the first pass always paints. */
static uint32_t s_vu_colour[2][UI_VU_SEGMENTS];
static ui_vu_meter_t s_vu_state[2];
static uint32_t s_vu_updated_ms;
static lv_obj_t *s_settings_screen;
static lv_obj_t *s_settings_rows[UI_SETTINGS_MAX_ROWS];
/* The open/closed mark at the right end of a group heading - a symbol the
 * text face has no glyph for, so a label of its own in the icon face, one
 * size down from the list marks: at their size it shouted over the heading
 * it belongs to. */
#if UI_FONT_ICON_PX >= 32
#define UI_SET_GROUP_MARK_PX 24
#else
#define UI_SET_GROUP_MARK_PX 14
#endif
#define UI_SET_GROUP_MARK_FONT (&UI_FONT_ICON_FACE(UI_SET_GROUP_MARK_PX))
static lv_obj_t *s_settings_group_marks[UI_SETTINGS_MAX_ROWS];
/* The colour each line under a settings row was last given: the update runs
 * on every pass while the screen is open, and setting a style repaints the
 * object whether or not the value moved. The colour, not the kind of line, so
 * a new theme is a change. */
static uint32_t s_settings_divider_colour[UI_SETTINGS_MAX_ROWS];
static lv_obj_t *s_settings_more_above;
static lv_obj_t *s_settings_more_below;
/* One per boolean setting, not per row on screen: only one group is open at
 * a time, so at most three are ever visible, but each keeps its own object. */
#define UI_SETTINGS_SWITCH_COUNT 12U
static lv_obj_t *s_settings_switches[UI_SETTINGS_SWITCH_COUNT];
static lv_obj_t *s_settings_web_band;
static lv_obj_t *s_settings_web_address;
static lv_obj_t *s_settings_web_hint;
/* The About overlay, built with the settings screen and hidden until asked
 * for - the same shape as the QR overlay below it, and for the same reason:
 * the settings loop is already running, so a screen of its own would mean a
 * second copy of everything that keeps one up to date. */
static lv_obj_t *s_about_overlay;
static lv_obj_t *s_about_rows[UI_ABOUT_ROWS];
static lv_obj_t *s_about_author;
static lv_obj_t *s_about_hint;
static bool s_about_open;
static uint32_t s_about_opened_ms;

static lv_obj_t *s_qr_overlay;
static lv_obj_t *s_qr_code;
static lv_obj_t *s_qr_caption;
static lv_obj_t *s_qr_back;
static bool s_qr_open;
static uint32_t s_qr_opened_ms;
/* What the code on screen currently encodes, so it is rebuilt only when the
 * payload actually changes: the settings screen updates on every pass of the
 * UI loop, and a rebuild is a full re-encode plus a canvas repaint. */
static char s_qr_shown[128];
static lv_obj_t *s_settings_notice;
static ui_settings_model_t s_settings_model;
static device_settings_t s_device_settings;
/* The style the screens were built in. Taken once at boot, before any screen
 * exists; the setting may change afterwards, and only a restart follows it. */
static device_style_t s_built_style;

/* Volume percent per encoder detent and per press of a remote's volume key -
 * one setting for both, since a user asked why the remote went 1, 6, 11 with
 * the encoder set to 1. Read through here rather than straight off the
 * struct: before the settings are first read it is zero, and a knob that
 * does nothing looks broken. */
static int ui_encoder_volume_step(void)
{
    const int step = (int)s_device_settings.volume_step;
    return step > 0 ? step : UI_VOLUME_STEP_PERCENT;
}

/* The current language, every time rather than cached: it changes from the row
 * above on this very screen, and from the browser while the screen is open. */
static const char *ui_text(device_text_id_t id)
{
    return device_text(id, s_device_settings.language);
}

static lv_obj_t *s_settings_title;
static bool s_settings_open;
/* Set when the radio could not be opened at once on a device with no home
 * screen - see ui_open_radio_home(). Retried from the poll loop, which is
 * where the pending command it is waiting on gets resolved. */
static bool s_radio_home_pending;
static lv_obj_t *s_yandex_screen;
static lv_obj_t *s_yandex_status;
static lv_obj_t *s_yandex_code_panel;
static lv_obj_t *s_yandex_code;
static lv_obj_t *s_yandex_url;
static lv_obj_t *s_yandex_countdown;
static lv_obj_t *s_yandex_hint;
static bool s_yandex_open;
/* The row waiting to be started, and when to give up on it. Long enough to
 * cover selecting a source, which stops whatever was playing and can block for
 * seconds while a decoder task exits. */
#define UI_YANDEX_START_TIMEOUT_MS 15000U
static size_t s_yandex_start_row = PLAYER_ITEM_NONE;
static uint32_t s_yandex_start_deadline_ms;
/* The station rows are the list screen's rows, built from the same constants
 * rather than from a set of their own: this screen is a third list, and the
 * geometry it had - a shorter row at a tighter pitch, no rounded corner - was
 * the whole of why it did not look like one.
 *
 * The hint line the old pitch was making room for is gone in list mode; the
 * rule and the position bar take that space, the way they do on the other two
 * lists. */
#define UI_YANDEX_LIST_ROWS UI_STATION_LIST_MAX_ROWS
/* Long enough to read, short enough that the button hints come back before
 * the next press. */
#define UI_YANDEX_NOTICE_MS 3000U
static ui_scroller_t s_yandex_rows[UI_YANDEX_LIST_ROWS];
static lv_obj_t *s_yandex_rule;
static lv_obj_t *s_yandex_progress;
/* The "nothing to list" screen: the same drive-and-a-sentence shape the file
 * browser uses when there is no disc, with the Yandex mark in place of the
 * drive. It replaces a grey 14-pixel line in the top corner, which read as a
 * caption rather than as the message the screen existed for. */
static lv_obj_t *s_yandex_message_icon;
static lv_obj_t *s_yandex_message;
static station_list_state_t s_yandex_list;
/* What the rows were last drawn from. Setting a label's text restarts its
 * scroll animation, so the rows are redrawn only when one of these moved -
 * never on every pass of the poll loop. */
static unsigned int s_yandex_drawn_revision;
static size_t s_yandex_drawn_selected;
static size_t s_yandex_drawn_count;
static size_t s_yandex_drawn_active;
static bool s_yandex_rows_drawn;
/* What the last pass decided the screen is showing. The idle timer only
 * applies to the list - a pairing code takes a minute to type on a phone, and
 * closing that screen out from under someone doing it would be a fault. */
static ui_yandex_mode_t s_yandex_mode = UI_YANDEX_MODE_PAIRING;
static uint32_t s_yandex_notice_until_ms;
static const char *s_yandex_notice;
static lv_obj_t *s_station_list_screen;
static lv_obj_t *s_station_list_title;
static lv_obj_t *s_station_list_notice;
/* A refused folder. Not the notice above, which stands where rows would be and
 * belongs to a list that has none: this one comes up over a list that stays. */
static lv_obj_t *s_station_list_refused;
/* The notice replaces the list rather than sitting above it, so the two parts
 * that only make sense with rows behind them - the rule and the drive picture
 * that stands in for them - are held to be shown and hidden together with it. */
static lv_obj_t *s_station_list_notice_icon;
static lv_obj_t *s_station_list_rule;
static ui_scroller_t s_station_list_rows[UI_STATION_LIST_MAX_ROWS];
/* The folder mark is a label of its own rather than a glyph inside the row's
 * text: inline it would take the row's font and colour, and it has to be
 * bigger than the name beside it and in its own colour. */
static lv_obj_t *s_station_list_icons[UI_STATION_LIST_MAX_ROWS];
/* The index down the left of a station row. Its own label rather than part of
 * the row text: the row under the cursor scrolls, and the number is what the
 * eye counts down - it has to stay where it is while the name travels. */
static lv_obj_t *s_station_list_numbers[UI_STATION_LIST_MAX_ROWS];
static ui_list_decor_t s_station_list_decor;
static ui_list_decor_t s_yandex_decor;
static ui_list_decor_t s_settings_decor;
static ui_list_decor_t s_menu_decor;
/* The first visible item on the home list's top row. */
static uint8_t s_menu_window_top;
/* The minimal style's menu, over the classic one; built only in that style.
 * The source it marks as playing is kept from the poll loop, since the
 * menu is also redrawn from input, which has no snapshot to hand. */
static ui_min_list_t s_min_menu;
static audio_source_t s_min_menu_playing;
// The station list's - and the presets', and the browser's - in that style.
static ui_min_list_t s_min_stations;
// The Yandex waves', up only while that screen is a list rather than a code.
static ui_min_list_t s_min_yandex;
// The settings', stopping above the notice line and the address band.
static ui_min_list_t s_min_settings;
// The address band's cursor stripe, built only in that style.
static lv_obj_t *s_settings_band_stripe;
static lv_obj_t *s_station_list_progress;
/* A scrollbar over the right end of the rows, for a finger: a folder of a few
 * hundred files is a long way to push a row at a time (Ден, 2026-12-10). Only
 * with a touch panel, and only on a list longer than the screen. */
#define UI_LIST_BAR_W 6
#define UI_LIST_BAR_X (UI_CONTENT_X + UI_CONTENT_W - UI_LIST_BAR_W - 2)
#define UI_LIST_BAR_H ((int)(UI_STATION_LIST_MAX_ROWS - 1U) * UI_LIST_ROW_PITCH + UI_LIST_ROW_H)
#define UI_LIST_BAR_THUMB_MIN_H 16
typedef struct {
    lv_obj_t *track;
    lv_obj_t *thumb;
} ui_list_bar_t;
// The Yandex list's too: one way to move through any long list (Ден, 2026-12-11).
static ui_list_bar_t s_station_list_bar;
static ui_list_bar_t s_yandex_bar;
static station_list_state_t s_station_list;
static ui_player_state_t s_player_ui;
// Only the player screen tells a single click from a double one, so only
// there does a click wait out the window; every other screen acts at once.
static ui_click_gesture_t s_player_click;
/* The like key has its own gesture, because it is its own button: a press of
 * it must not join a gesture the encoder started, and both can be pending at
 * once. Only the rotor arms it - everywhere else BTN_PREV steps a list and a
 * 350 ms wait for a second press would be felt. */
static ui_click_gesture_t s_like_click;
/* The second encoder's press on the player (ui_knobs.h): the list once, a
 * mode twice. Its own, for the reason the like key has one. */
static ui_click_gesture_t s_list_click;
// A second encoder is wired: both are read through ui_knobs_translate().
static bool s_two_knobs;
/* The playing track's mark as the last snapshot had it, for the quick
 * panel's two rows: -1 a track that takes none, 0 unmarked, 1 liked, 2
 * disliked. Kept rather than asked, because the panel redraws every pass. */
static int8_t s_track_marks = -1;
/* Open only while the encoder is scrubbing the playing file. It takes over
 * both the knob and the progress bar, so everything that leaves the player
 * screen has to close it - a thick bar left behind would be a mode with no way
 * back into it. */
static ui_seek_t s_player_seek;
/* Tuning the FM receiver by hand, and whether the digits are following a seek
 * asked for from inside the mode - from which frequency, and since when. */
static ui_fm_tune_t s_fm_tune;
static bool s_fm_tune_following;
// FM was chosen and the mode has not been offered yet; see ui_fm_tune_opens_on_entry().
static bool s_fm_tune_entry_pending = true;
static uint32_t s_fm_tune_follow_from;
static uint32_t s_fm_tune_follow_ms;
// A seek that comes back with no station leaves the digits where they were.
#define UI_FM_TUNE_FOLLOW_MS 8000U
/* What a long press while tuning did with the frequency, said under the
 * digits for a moment: the press closes the mode, and without a word the
 * listener cannot tell a kept preset from a press that only left. */
static device_text_id_t s_fm_saved_note = DEVICE_TEXT_COUNT;
static uint32_t s_fm_saved_note_ms;
#define UI_FM_SAVED_NOTE_MS 2500U
/* A source is open with nothing playing and nothing chosen - so its list is
 * what the screen should be showing. Armed when that source's screen is
 * loaded, and read a moment later, because "nothing is playing" is only true
 * once the start that may be on its way has had time to arrive. */
static bool s_waiting_for_source_item;
/* Autoplay asked the media server to resume, and whether anything came of it
 * is only knowable by waiting: the search and the browse happen on the player
 * task, and the answer arrives as a snapshot. Nothing playing means the server
 * is off or the remembered container is gone, and the browser is what that
 * leaves off - it says "медиасервер не найден в сети", or shows the root to
 * pick from, either of which is something to act on where a silent player
 * screen is not. */
static bool s_dlna_resume_waiting;
/* What played before the media server was chosen, started again when no
 * server answers - see ui_dlna_fallback.h. */
static ui_dlna_fallback_t s_dlna_fallback;
static uint32_t s_dlna_resume_started_ms;
static bool s_dlna_resume_settled;
static uint32_t s_dlna_resume_settled_ms;
static uint32_t s_source_item_wait_started_ms;
/* Both browsers reuse this list screen - the volumes' and the media server's.
 * Anywhere but at the top of the tree it shows a ".." row above the entries, so
 * every listing index is one below its row. */
static bool s_browser_has_parent_row;
static unsigned int s_files_listing_revision;
// The USB source screen has nothing to show until a file is picked, so
// selecting the source jumps straight to the browser. The jump waits for the
// listing revision to move, otherwise the list would open on the previous
// directory's rows for a poll or two.
// The USB screen can be opened with no usable drive: it then shows the reason
// instead of rows. Kept from the last snapshot because ui_show_source() runs
// on a key press, not on the poll that carries the snapshot.
static bool s_files_unavailable;
// One per volume, as the snapshot last reported them, so the menu can answer
// "can this source be opened" for whichever row the cursor is on.
static bool s_last_wifi_connected;
static bool s_last_wifi_setup_ap;
static file_browser_media_t s_last_usb_media = FILE_BROWSER_MEDIA_ABSENT;
static file_browser_media_t s_last_sd_media = FILE_BROWSER_MEDIA_ABSENT;
static size_t s_last_files_entry_count;
/* Which source the "nothing to browse" screen is explaining. Without it the
 * notice would name a USB drive while the user was asking for the card, and
 * the pick-up below would select the wrong source when a volume appeared. */
static audio_source_t s_files_unavailable_source = AUDIO_SOURCE_NONE;
/* The card selects player_control has turned down, as last seen here. See
 * player_control_sd_refusals(). */
static unsigned int s_sd_refusals_seen;
// Autoplay runs once, and only after what it depends on has had time to
// appear: deciding "no drive" or "no network" any earlier would be deciding it
// before the answer exists. Both are caps and not only waits - a device that
// will never get either has to stop waiting and show something.
//
// A drive mounts around five seconds in, later still when the root port needs
// re-enumerating, so twelve seconds covers it.
#define UI_AUTOPLAY_WAIT_MS 12000U
// The network gets its own, longer cap, because it stopped being the three or
// four seconds a DHCP lease takes. Joining a network whose name is served by
// more than one access point means walking them until one finishes the
// handshake, and on the network this was measured on (2026-09-05) the broken
// one is the louder and is therefore tried first: the address arrives at 10 to
// 12 seconds, and twelve would have been a coin toss decided by how many times
// that access point answered the scan.
#define UI_AUTOPLAY_NETWORK_WAIT_MS 25000U
/* The Bluetooth module is a board of its own and does not reboot with us, so it
 * meets a returning UART link in the middle of its own re-setup and refuses the
 * mode change: "mode 1 refused: now 0" and then "module did not take the bus".
 * Measured on the bench - the first ask landed at 2.99 s and the module was
 * settled by 3.9 - so the answer is to ask again rather than to guess a delay
 * long enough for every case. Four asks, a second and a half apart, and then
 * the home screen. */
#define UI_AUTOPLAY_BT_RETRY_MS 1500U
#define UI_AUTOPLAY_BT_ATTEMPTS 4U
static bool s_autoplay_pending;
/* Armed by the alarm set to "last source" rather than by the boot: the same
 * steps, but past the autoplay switch, which is about the power button. */
static bool s_autoplay_for_alarm;
/* Armed by the remote's source key: that source's own place is resumed, not
 * the last source's. AUDIO_SOURCE_NONE otherwise. */
static audio_source_t s_autoplay_target = AUDIO_SOURCE_NONE;
/* Whether the select for that volume has gone to the controller - see the
 * file case in ui_autoplay_step(). */
static bool s_autoplay_select_sent;
/* Whether that volume has a file of its own to resume, read once when the
 * key is pressed: the other volume's place lives in settings.csv, and the
 * step runs every pass. */
static bool s_autoplay_volume_has_file;
/* A source key that came while the controller was still busy with the last
 * command - see ui_remote_source_poll(). AUDIO_SOURCE_NONE otherwise. */
static audio_source_t s_remote_source_waiting = AUDIO_SOURCE_NONE;
// Whether that key is the web page's source tab rather than a key in the room.
static bool s_remote_source_from_web;
/* The source that played before the one playing now, for the remote's Back;
 * and the last one seen playing, which it is worked out from. Not saved: a
 * restart begins a new evening. */
static audio_source_t s_previous_source = AUDIO_SOURCE_NONE;
static audio_source_t s_last_seen_source = AUDIO_SOURCE_NONE;
/* From the web server's task - see ui_request_source(). */
static atomic_int s_web_source_request = ATOMIC_VAR_INIT(AUDIO_SOURCE_NONE);
// From the web server's task - see ui_note_web_activity().
static atomic_bool s_web_activity = ATOMIC_VAR_INIT(false);
/* The remote's Mute: the level it took the sound down from, so Mute again
 * or any volume key puts it back. Not a setting - a muted board comes back
 * from a power cut at the level it was muted at, not silent. */
static bool s_muted;
static uint8_t s_muted_level;
static ui_station_dial_t s_dial;
static uint8_t s_autoplay_bt_attempts;
static uint32_t s_autoplay_bt_asked_ms;
static uint32_t s_autoplay_started_ms;
/* The station's screen is up and autoplay is waiting on it for the network.
 * See ui_autoplay_hold_for_network(). */
static bool s_autoplay_network_held;
/* The station or wave autoplay started, tried again while it fails to start.
 * See ui_autoplay_retry_t. */
static ui_autoplay_retry_t s_autoplay_retry;
// player_control_start_failures() when the last play went out.
static unsigned int s_autoplay_retry_failures;
/* Set around the retry's own play. Any other command from this screen is the
 * listener deciding - a stop above all, which would otherwise leave
 * "reconnecting" on screen over a player told to be quiet. */
static bool s_autoplay_retry_sending;
static bool s_files_list_open_requested;
static unsigned int s_files_list_open_revision;
/* A browse the device has been asked for and has not answered yet.
 *
 * Opening a container on a media server is an HTTP round trip, and a large one
 * is several: the listing on screen does not move for a second or two, and
 * nothing else on the screen changes either, so the press reads as ignored.
 * The revision is what says the answer arrived - it is the only field that
 * moves when a listing is replaced by one of the same length - and until it
 * does, the notice line says so. */
static bool s_browse_waiting;
static unsigned int s_browse_waiting_revision;
static uint32_t s_browse_waiting_started_ms;

static bool ui_list_shows_files(void)
{
    return audio_source_is_files(ui_player_state_source(&s_player_ui));
}

/* The third kind of list. A media server browses like a volume - a tree, a
 * ".." row, containers to open - and plays like a station, through the radio's
 * own path. So it shares this screen with the volumes and shares the transport
 * with the radio, and the two questions have to be asked separately. */
static bool ui_list_shows_dlna(void)
{
    return ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_DLNA;
}

static file_browser_media_t ui_media_for_source(audio_source_t source)
{
    return source == AUDIO_SOURCE_SD ? s_last_sd_media : s_last_usb_media;
}

/* The icon that goes with a source, for the screen that explains why its
 * browser is empty. Asked of the feed's own mapping rather than kept as a
 * second table: a card drawn as a flash drive sends the user to the wrong
 * socket, which is the same mistake the notice text exists to avoid. */
static const lv_image_dsc_t *ui_source_icon(audio_source_t source)
{
    ui_feed_model_t model;
    ui_feed_model_init(&model, 0U);
    if (!ui_feed_model_select_source(&model, source)) return NULL;
    return ui_feed_icon_image(ui_feed_model_selected(&model), UI_FEED_ICON_LARGE);
}

/* The tuner as the screens see it: named in the wiring *and* found at boot.
 * The wiring alone listed FM in the menu, the carousel and the remote's key on
 * a board whose module was not plugged in, and opening it drew the frequency's
 * empty digit boxes over the texts and the buffer while the player had refused
 * the select (Ден, 2026-11-22). fm_tuner_init() runs before the UI starts and
 * is not tried again, so the answer is read once. */
static bool ui_fm_tuner_answered(void)
{
    static int8_t s_answered = -1;
    if (s_answered < 0) {
        player_snapshot_t snapshot;
        player_control_get_snapshot(&snapshot);
        s_answered = (snapshot.capabilities & PLAYER_CAP_FM) != 0U ? 1 : 0;
    }
    return s_answered == 1;
}

// Short name for the strip and the list title.
static const char *ui_source_short_name(audio_source_t source)
{
    if (source == AUDIO_SOURCE_DLNA) return "DLNA";
    return source == AUDIO_SOURCE_SD ? "SD" : "USB";
}

static size_t ui_browser_row_offset(void)
{
    return s_browser_has_parent_row ? 1U : 0U;
}

static uint32_t ui_tick_get_ms(void);
/* Set when the volume has moved but not yet been saved; see
 * ui_volume_commit_due() for why the two are separate. */
static bool s_volume_save_pending;
static uint32_t s_volume_changed_ms;
/* The sleep timer's fade, between its expiry and the board going down. The
 * volume is walked to zero while it is set, and nothing saves the volume
 * meanwhile - see the poll loop. */
static bool s_sleep_fading;
static uint32_t s_sleep_fade_started_ms;
/* Where the fade starts, taken when it does. Read again on every step it
 * would move: the alarm's hold below ends as soon as the fade has moved the
 * volume off the alarm's level, and the fade would jump to the listener's
 * own level halfway down. */
static uint8_t s_sleep_fade_from;
/* The end of a fade in the pause mode (device_timer_off_t): the pause posted
 * and waited for with the volume held at zero, since put back while the
 * stream still plays it would be heard at full level for the moment the
 * pause takes. */
static bool s_sleep_pausing;
static uint32_t s_sleep_pause_sent_ms;
/* The power mark says POWER_MARK_PAUSED: the timer stopped the sound, or the
 * power came back to a radio whose sound was off. The first sound after it
 * puts AWAKE back, so a cut then resumes what plays - written once each way,
 * not on every pass. */
static bool s_power_mark_paused;
static bool s_brightness_save_pending;
static uint32_t s_brightness_changed_ms;
/* The tone controls turned on this screen: heard at once, saved once the
 * knob settles, the way the brightness is. */
static bool s_tone_save_pending;
static uint32_t s_tone_changed_ms;

/* The alarm clock. The guard turns "is it the alarm's minute" - asked on every
 * pass - into one firing; the ring is then pending until there is a network to
 * reach the station over, the way autoplay's is. */
static alarm_guard_t s_alarm_guard;
static bool s_alarm_ring_pending;
static uint32_t s_alarm_ring_started_ms;
/* The panel stays dark between the alarm's own boot and the alarm itself: the
 * board comes up a minute early on purpose, and lighting a bedroom at 6:59 is
 * not what was asked for. Cleared by the alarm going off or by any press. */
static bool s_alarm_boot_dark;
/* The level the alarm set, and that it is still standing. The poll loop below
 * adopts and saves any volume that moved under it - that is how a phone's
 * Bluetooth slider reaches the card - and the alarm's must not be adopted: it
 * is applied for the ringing only, so that waking quietly does not cost the
 * listener the level they set last night. The hold ends the moment anything
 * moves the volume off it, and from then on it is theirs. */
static bool s_alarm_volume_held;
static uint8_t s_alarm_volume;
/* The alarm comes up from silence over ALARM_RISE_MS, in both of the ways
 * the radio can be lying in wait - asleep or with its sound paused - and
 * counted from the first sound rather than from the minute: a station takes
 * seconds to connect, a resumed source can wait a minute for the network,
 * and a rise spent on silence is a jump. Up to UI_ALARM_RISE_WAIT_MS, after
 * which it rises anyway rather than leave a quiet radio that later plays at
 * zero. */
static bool s_alarm_rising;
static bool s_alarm_rise_started;
static uint32_t s_alarm_rise_started_ms;
static uint32_t s_alarm_rang_ms;
#define UI_ALARM_RISE_WAIT_MS 60000U
/* The switch-off alarm's one-per-minute, which starts disarmed: switched on
 * during its minute, the radio is left on. */
static alarm_guard_t s_alarm_off_guard;
/* How long the ring waits for Wi-Fi before trying anyway: a station cannot be
 * selected while the network is down - player_control_decide() answers INVALID
 * - and an alarm that gives up silently is worse than one that tries and shows
 * the error. */
#define UI_ALARM_NETWORK_WAIT_MS 60000U

/* Every write to the backlight goes through here, so the screensaver knows
 * what the panel is at and can put it back: it applies its own level on every
 * pass, and a direct write from a settings reload would otherwise have lit the
 * panel behind its back for good. 255 is "never set" - no percentage. */
static uint8_t s_backlight_applied = 255U;
static void ui_backlight_apply(uint8_t percent)
{
    /* The minute the board is up for the alarm and nothing else: every level
     * anyone asks for reads as zero until it rings. */
    if (s_alarm_boot_dark) percent = 0U;
    if (percent == s_backlight_applied) return;
    s_backlight_applied = percent;
    (void)board_backlight_set(percent);
}

/* The light sensor leading the backlight (ui_auto_backlight.h). While it
 * leads, s_device_settings.brightness holds the sensor's level - in this
 * task's copy and in the published one, never on the card - so everything
 * that lights the panel at "the brightness", the screensaver's waking and the
 * peek included, follows it without a path of its own. The manual level stays
 * in NVS and comes back with the reload that switching it off brings. The
 * knob does not move it meanwhile (Ден, 2026-12-23). The screensaver's idle
 * level goes the same way, and the page drops its row: the sensor already
 * has the panel low in a dark room, which is what the idle level was for. */
static ui_auto_backlight_t s_auto_backlight;
static uint32_t s_auto_backlight_read_ms;
static atomic_uint s_auto_backlight_now = ATOMIC_VAR_INIT(0U);

static bool ui_auto_backlight_leads(void)
{
    return s_device_settings.auto_brightness && board_light_sensor() != LIGHT_SENSOR_NONE;
}

uint8_t ui_auto_backlight_now(void)
{
    return (uint8_t)atomic_load_explicit(&s_auto_backlight_now, memory_order_acquire);
}

/* After the card has been read again, which put the manual level back: the
 * sensor's is laid over it, or - switched off - forgotten, so that switching
 * it on later starts from a fresh reading. */
static void ui_auto_backlight_hold(void)
{
    if (!ui_auto_backlight_leads()) {
        ui_auto_backlight_reset(&s_auto_backlight);
        atomic_store_explicit(&s_auto_backlight_now, 0U, memory_order_release);
        return;
    }
    if (!s_auto_backlight.primed) return;
    s_device_settings.brightness = ui_auto_backlight_level(&s_auto_backlight, 0U);
    s_device_settings.screensaver_brightness = s_device_settings.brightness;
}

/* The last answer the now-playing derivation gave, whichever source gave it.
 * Kept because the screensaver's clock names the track, and it is drawn over
 * whatever screen was up - the player's labels may be on a screen LVGL is not
 * showing, but the derivation runs on every pass regardless. */
static ui_now_playing_t s_now_playing;
static void ui_note_now_playing(const ui_now_playing_t *now)
{
    s_now_playing = *now;
}

static void ui_set_label_text_if_changed(lv_obj_t *label, const char *text)
{
    if (label == NULL || text == NULL) {
        return;
    }
    const char *current = lv_label_get_text(label);
    if (current == NULL || strcmp(current, text) != 0) {
        lv_label_set_text(label, text);
    }
}

/* For the screens that rewrite every row to change one. A style set redraws its
 * object even with the value it already has, and LVGL does not look: on the
 * settings list, rewritten on every pass, that kept the whole list repainting,
 * 160 ms of every 180, with nothing on it changing and a finger waiting its
 * turn. */
static void ui_set_bg_color_if_changed(lv_obj_t *object, uint32_t colour)
{
    const lv_color_t wanted = lv_color_hex(colour);
    if (!lv_color_eq(lv_obj_get_style_bg_color(object, 0), wanted)) {
        lv_obj_set_style_bg_color(object, wanted, 0);
    }
}

static void ui_set_text_color_if_changed(lv_obj_t *object, uint32_t colour)
{
    const lv_color_t wanted = lv_color_hex(colour);
    if (!lv_color_eq(lv_obj_get_style_text_color(object, 0), wanted)) {
        lv_obj_set_style_text_color(object, wanted, 0);
    }
}

static ui_scroller_t ui_scroller_create(lv_obj_t *parent, int32_t x, int32_t y, int32_t width,
                                        int32_t height)
{
    ui_scroller_t scroller = {0};
    scroller.box = lv_obj_create(parent);
    /* Bare: lv_obj_create brings a border, a background and scrollbars, none
     * of which the label it stands in for had. */
    lv_obj_remove_style_all(scroller.box);
    lv_obj_remove_flag(scroller.box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(scroller.box, x, y);
    lv_obj_set_size(scroller.box, width, height);

    scroller.text = lv_label_create(scroller.box);
    lv_obj_set_pos(scroller.text, 0, 0);
    lv_label_set_long_mode(scroller.text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(scroller.text, width);
    lv_label_set_text(scroller.text, "");
    return scroller;
}

/* Width of the box's inside, which is what the text has to fit within. Read
 * from the object rather than remembered: callers change the padding per row,
 * and a directory row pads further than a file row. */
static int32_t ui_scroller_view_width(const ui_scroller_t *scroller)
{
    lv_area_t content;
    lv_obj_get_content_coords(scroller->box, &content);
    return lv_area_get_width(&content);
}

static int32_t ui_scroller_text_width(const ui_scroller_t *scroller)
{
    lv_point_t size = {0};
    const char *text = lv_label_get_text(scroller->text);
    if (text == NULL) return 0;
    lv_text_get_size(&size, text, lv_obj_get_style_text_font(scroller->text, LV_PART_MAIN),
                     lv_obj_get_style_text_letter_space(scroller->text, LV_PART_MAIN), 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* Whether this line travels at all. A row that is not the one being pointed at
 * keeps its ellipsis: a screen of marquees at once is unreadable. */
static void ui_scroller_set_scrolling(ui_scroller_t *scroller, bool scrolling)
{
    if (scroller->scrolling == scrolling) return;
    scroller->scrolling = scrolling;
    lv_label_set_long_mode(scroller->text,
                           scrolling ? LV_LABEL_LONG_MODE_CLIP : LV_LABEL_LONG_MODE_DOTS);
    /* Content-sized while scrolling, so the label may be wider than the box
     * and have somewhere to travel to; box-sized otherwise, so the ellipsis
     * has an edge to appear at. */
    lv_obj_set_width(scroller->text,
                     scrolling ? LV_SIZE_CONTENT : ui_scroller_view_width(scroller));
    scroller->started_ms = ui_tick_get_ms();
    scroller->applied_x = 0;
    lv_obj_set_x(scroller->text, 0);
}

/* Resting x for the label inside the box. Zero unless the scroller is centred
 * and the line fits: a line too long to fit fills the view, is about to
 * travel, and has nowhere to be centred.
 *
 * Only meaningful while the label is content-sized, which is what scrolling
 * makes it - a box-sized label is already the full width and moving it would
 * push it out of the box. Nothing sets `centred` on a scroller that is ever
 * switched out of scrolling. */
static int32_t ui_scroller_rest_x(const ui_scroller_t *scroller)
{
    if (!scroller->centred || !scroller->scrolling) return 0;
    const int32_t view = ui_scroller_view_width(scroller);
    const int32_t text = ui_scroller_text_width(scroller);
    return text >= view ? 0 : (view - text) / 2;
}

static void ui_scroller_set_text(ui_scroller_t *scroller, const char *text)
{
    if (scroller->text == NULL || text == NULL) return;
    const char *current = lv_label_get_text(scroller->text);
    if (current != NULL && strcmp(current, text) == 0) return;
    lv_label_set_text(scroller->text, text);
    /* A new line starts from its beginning, however far the old one had got. */
    scroller->started_ms = ui_tick_get_ms();
    const int32_t rest = ui_scroller_rest_x(scroller);
    scroller->applied_x = rest;
    lv_obj_set_x(scroller->text, rest);
}

/* Called every frame. Cheap when there is nothing to do: the offset only
 * reaches LVGL when it actually changed, so a line at rest costs one compare. */
static void ui_scroller_tick(ui_scroller_t *scroller, ui_text_scroll_mode_t mode, uint32_t now_ms)
{
    if (scroller->text == NULL || !scroller->scrolling) return;
    if (lv_obj_has_flag(scroller->box, LV_OBJ_FLAG_HIDDEN)) return;
    const int32_t offset = ui_text_scroll_offset(mode, ui_scroller_text_width(scroller),
                                                 ui_scroller_view_width(scroller),
                                                 now_ms - scroller->started_ms);
    /* The two never both apply: the resting offset is zero for any line wide
     * enough to travel, so this is the travel while moving and the centring
     * while still. */
    const int32_t x = offset + ui_scroller_rest_x(scroller);
    if (x == scroller->applied_x) return;
    scroller->applied_x = x;
    lv_obj_set_x(scroller->text, x);
}

static const char *ui_radio_state_text(player_playback_state_t state)
{
    switch (state) {
    case PLAYER_PLAYBACK_CONNECTING: return "Connecting...";
    case PLAYER_PLAYBACK_PLAYING: return "Playing";
    case PLAYER_PLAYBACK_PAUSED: return "Paused";
    case PLAYER_PLAYBACK_RECONNECTING: return "Reconnecting...";
    case PLAYER_PLAYBACK_ERROR: return "Connection error";
    case PLAYER_PLAYBACK_STOPPED: return "Stopped";
    }
    return "Unknown";
}

/* The sleep timer's crescent at this panel's strip size. Two levels so the
 * size macro is expanded before it is pasted - the same shape the weather's
 * picture uses below, and the fonts before it. */
#define UI_ALARM_BITMAP_(px) ui_feed_icon_alarm_##px
#define UI_SLEEP_BITMAP_(px) ui_feed_icon_bedtime_##px
#define UI_SLEEP_BITMAP(px) UI_SLEEP_BITMAP_(px)
#define UI_ALARM_BITMAP(px) UI_ALARM_BITMAP_(px)

/* Builds the strip on `screen`. Left slot names the screen, centre carries the
 * clock and the right the signal - the same three positions everywhere, so
 * moving between screens does not move the eye. */
static void ui_status_strip_create(lv_obj_t *screen, ui_status_strip_t *strip,
                                   const char *context)
{
    lv_obj_t *band = lv_obj_create(screen);
    strip->band = band;
    lv_obj_set_pos(band, 0, 0);
    lv_obj_set_size(band, TFT_WIDTH, UI_STRIP_H);
    ui_paint(band, UI_PAINT_BG, UI_ROLE_STRIP, 0);
    lv_obj_set_style_border_width(band, 0, 0);
    lv_obj_set_style_radius(band, 0, 0);
    lv_obj_set_style_pad_all(band, 0, 0);
    lv_obj_clear_flag(band, LV_OBJ_FLAG_SCROLLABLE);
    /* A rule along the band's last pixel row, the full width: the strip reads
     * as a header rather than as a lighter stripe of the screen. Inside the
     * band, below the labels, so nothing under the strip moves. */
    lv_obj_t *edge = lv_obj_create(screen);
    lv_obj_remove_style_all(edge);
    lv_obj_set_pos(edge, 0, UI_STRIP_H - 1);
    lv_obj_set_size(edge, TFT_WIDTH, 1);
    lv_obj_set_style_bg_opa(edge, LV_OPA_COVER, 0);
    ui_paint(edge, UI_PAINT_BG, UI_ROLE_RULE, 0);

    /* The strip is sized from the body face, and its labels say so themselves
     * rather than inheriting the screen's: the menu screen is set in the
     * title face, and its 35 px lines in a 31 px strip left the clock and the
     * temperature cut off at the bottom on the ST7796S. */
    strip->context = lv_label_create(screen);
    lv_obj_set_pos(strip->context, UI_STRIP_CONTEXT_X, 5);
    /* The face's own line, not the 14 px one's 19: on the 18 px panels a
     * fixed 19 cut the bottom off "jRadio" and the screen names (2026-11-06). */
    lv_obj_set_size(strip->context, UI_STRIP_CONTEXT_W, UI_FONT_BODY_LINE_H);
    lv_obj_set_style_text_font(strip->context, UI_FONT_BODY, 0);
    lv_label_set_long_mode(strip->context, LV_LABEL_LONG_DOT);
    ui_paint(strip->context, UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);
    lv_label_set_text(strip->context, context);

    // Centred rather than left-aligned: it is the one thing on the screen read
    // from across the room, and the middle is where the eye goes first.
    strip->clock = lv_label_create(screen);
    lv_obj_set_pos(strip->clock, UI_STRIP_CLOCK_X, 5);
    lv_obj_set_width(strip->clock, UI_STRIP_CLOCK_W);
    lv_obj_set_style_text_font(strip->clock, UI_FONT_BODY, 0);
    lv_obj_set_style_text_align(strip->clock, LV_TEXT_ALIGN_CENTER, 0);
    ui_paint(strip->clock, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(strip->clock, "");

    /* Built hidden: the weather is off on a fresh card, and the first report
     * is a quarter of a minute away at best. The picture is an A8 bitmap
     * recoloured to the clock's shade, the same way the carousel's are. */
    strip->weather_icon = lv_image_create(screen);
    lv_obj_set_pos(strip->weather_icon, UI_STRIP_WEATHER_ICON_X, UI_STRIP_WEATHER_ICON_Y);
    ui_paint(strip->weather_icon, UI_PAINT_RECOLOR, UI_ROLE_TEXT, 0);
    lv_obj_set_style_image_recolor_opa(strip->weather_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(strip->weather_icon, LV_OBJ_FLAG_HIDDEN);
    strip->weather_text = lv_label_create(screen);
    lv_obj_set_pos(strip->weather_text, UI_STRIP_WEATHER_TEXT_X, 5);
    lv_obj_set_width(strip->weather_text, UI_STRIP_WEATHER_TEXT_W);
    lv_obj_set_style_text_font(strip->weather_text, UI_FONT_BODY, 0);
    /* One line whatever the reading: a label with a width wraps by default,
     * and a wrapped degree sign hung under the strip. */
    lv_label_set_long_mode(strip->weather_text, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(strip->weather_text, LV_TEXT_ALIGN_LEFT, 0);
    ui_paint(strip->weather_text, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(strip->weather_text, "");
    lv_obj_add_flag(strip->weather_text, LV_OBJ_FLAG_HIDDEN);
    strip->weather_shown = false;
    strip->weather_icon_kind = WEATHER_ICON_NONE;

    /* The sleep timer, right of the clock. Built hidden and stays that way
     * unless somebody sets a timer. */
    strip->sleep_icon = lv_image_create(screen);
    lv_obj_set_pos(strip->sleep_icon, UI_STRIP_SLEEP_ICON_X, UI_STRIP_SLEEP_ICON_Y);
    lv_image_set_src(strip->sleep_icon, &UI_SLEEP_BITMAP(UI_STRIP_SLEEP_ICON_PX));
    /* The accent, where the weather's picture is the clock's shade: one says
     * what the sky is doing, the other that the device is about to switch
     * itself off, and only one of those is worth a colour. */
    ui_paint(strip->sleep_icon, UI_PAINT_RECOLOR, UI_ROLE_ACCENT, 0);
    lv_obj_set_style_image_recolor_opa(strip->sleep_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(strip->sleep_icon, LV_OBJ_FLAG_HIDDEN);

    strip->sleep_text = lv_label_create(screen);
    lv_obj_set_pos(strip->sleep_text, UI_STRIP_SLEEP_TEXT_X, 5);
    lv_obj_set_width(strip->sleep_text, UI_STRIP_SLEEP_TEXT_W);
    lv_obj_set_style_text_font(strip->sleep_text, UI_FONT_BODY, 0);
    lv_label_set_long_mode(strip->sleep_text, LV_LABEL_LONG_CLIP);
    ui_paint(strip->sleep_text, UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);
    lv_label_set_text(strip->sleep_text, "");
    lv_obj_add_flag(strip->sleep_text, LV_OBJ_FLAG_HIDDEN);
    strip->sleep_reading = (sleep_timer_reading_t){0U, false};
    strip->alarm_shown = false;

    for (int bar = 0; bar < UI_WIFI_BARS; ++bar) {
        lv_obj_t *block = lv_obj_create(screen);
        const int height = 3 + bar * 3;
        lv_obj_set_size(block, 3, height);
        // Grown from a common baseline so the four read as one rising shape.
        lv_obj_set_pos(block, UI_STRIP_BARS_X + bar * 5, 7 + (12 - height));
        lv_obj_set_style_border_width(block, 0, 0);
        lv_obj_set_style_radius(block, 1, 0);
        lv_obj_set_style_pad_all(block, 0, 0);
        ui_paint(block, UI_PAINT_BG, UI_ROLE_BAR_OFF, 0);
        lv_obj_clear_flag(block, LV_OBJ_FLAG_SCROLLABLE);
        strip->bars[bar] = block;
        strip->bar_colour[bar] = ui_hex(UI_ROLE_BAR_OFF);
    }
    lv_obj_add_event_cb(strip->bars[0], ui_status_wired_draw, LV_EVENT_DRAW_MAIN_END, strip);
    /* On the clock's line, as the temperature is: a pixel lower, the two
     * figures at that end of the strip did not line up (2026-11-06). */
    strip->rssi = lv_label_create(screen);
    /* Against the right margin, so the strip's two ends sit the same distance
     * in: from a fixed left edge a two-digit reading stopped 13 px short on
     * the 480 px panel while the weather began 11 in (Ден, 2026-11-22). */
    lv_obj_align(strip->rssi, LV_ALIGN_TOP_RIGHT, -UI_CONTENT_X, 5);
    strip->rssi_w = -1;
    lv_obj_set_style_text_font(strip->rssi, UI_FONT_BODY, 0);
    ui_paint(strip->rssi, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    lv_label_set_text(strip->rssi, "");
}

/* The bitmap for a report's picture at this panel's strip size, NULL when
 * there is none to draw. One table per size the generator emitted, chosen by
 * the shape file's UI_STRIP_WEATHER_ICON_PX the way the fonts are. */
#define UI_WEATHER_BITMAP_(name, px) ui_feed_icon_##name##_##px
#define UI_WEATHER_BITMAP(name, px) UI_WEATHER_BITMAP_(name, px)
static const lv_image_dsc_t *ui_weather_bitmap(weather_icon_t icon)
{
    switch (icon) {
    case WEATHER_ICON_CLEAR_DAY:
        return &UI_WEATHER_BITMAP(clear_day, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_CLEAR_NIGHT:
        return &UI_WEATHER_BITMAP(clear_night, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_PARTLY_CLOUDY_DAY:
        return &UI_WEATHER_BITMAP(partly_cloudy_day, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_PARTLY_CLOUDY_NIGHT:
        return &UI_WEATHER_BITMAP(partly_cloudy_night, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_CLOUDY: return &UI_WEATHER_BITMAP(cloudy, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_FOG: return &UI_WEATHER_BITMAP(fog, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_RAIN: return &UI_WEATHER_BITMAP(rain, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_SNOW: return &UI_WEATHER_BITMAP(snow, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_SLEET: return &UI_WEATHER_BITMAP(sleet, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_THUNDERSTORM:
        return &UI_WEATHER_BITMAP(thunderstorm, UI_STRIP_WEATHER_ICON_PX);
    case WEATHER_ICON_NONE:
    case WEATHER_ICON_COUNT: break;
    }
    return NULL;
}

static void ui_status_strip_update_weather(ui_status_strip_t *strip)
{
    weather_report_t report;
    const bool shown = weather_current(&report);
    if (shown != strip->weather_shown) {
        strip->weather_shown = shown;
        /* The screen's name gives its place to the weather: it stood beside
         * the reading until 2026-09-12, and of the three things at that end
         * of the strip it is the one the user already knows, being on the
         * screen it names. With the weather off the strip is what it was. */
        if (shown) {
            lv_obj_add_flag(strip->context, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_flag(strip->context, LV_OBJ_FLAG_HIDDEN);
        }
        if (shown) {
            lv_obj_clear_flag(strip->weather_text, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(strip->weather_text, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(strip->weather_icon, LV_OBJ_FLAG_HIDDEN);
            strip->weather_icon_kind = WEATHER_ICON_NONE;
        }
    }
    if (!shown) return;
    char text[16];
    weather_temperature_text(text, sizeof(text), &report);
    ui_set_label_text_if_changed(strip->weather_text, text);
    if (report.icon != strip->weather_icon_kind) {
        strip->weather_icon_kind = report.icon;
        const lv_image_dsc_t *bitmap = ui_weather_bitmap(report.icon);
        if (bitmap != NULL) {
            lv_image_set_src(strip->weather_icon, bitmap);
            lv_obj_clear_flag(strip->weather_icon, LV_OBJ_FLAG_HIDDEN);
        } else {
            /* A reading with no picture - a code none of the tables know -
             * is still a reading. */
            lv_obj_add_flag(strip->weather_icon, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

/* The screensaver: a cover over every screen on LVGL's top layer, and
 * a clock block that is drawn past LVGL altogether.
 *
 * The cover rather than a screen of its own because whatever was up stays up
 * and comes back the instant the cover lifts, with nothing to rebuild. While
 * it is up, LVGL's invalidation is switched off - see ui_screensaver_poll()
 * for what that saves. (Hiding the screen objects instead was tried: clearing
 * the flag on a screen walks to its parent, which a screen does not have.)
 *
 * The block itself never goes through LVGL's frame. It is rendered once into
 * a bitmap - a snapshot, whenever its text changes - and the bitmap is written
 * to the panel straight from PSRAM, by DMA, at whatever position the drift
 * has reached, with the strip it uncovered filled behind it. Through
 * LVGL, a frame of the moving block cost 70 ms however it was arranged: the
 * digits drawn afresh, then a bitmap blitted, then the band copy - the
 * redraw of a sixth of the panel through the software renderer is simply that
 * slow on this core. Written straight, a frame is the bus and nothing else. */
static ui_screensaver_t s_saver;
static ui_screensaver_view_t s_saver_view;
/* The remote's look at the clock and the weather, and what the panel shows
 * with it laid over the saver's view - the saver's own stays the saver's,
 * so a look that ends goes back to it. */
static ui_peek_t s_peek;
static ui_screensaver_view_t s_shown_view;
static bool s_have_shown_view;
static lv_obj_t *s_saver_cover;
static lv_obj_t *s_saver_block;
static lv_obj_t *s_saver_time;
static lv_obj_t *s_saver_date;
static lv_obj_t *s_saver_icon;
static lv_obj_t *s_saver_temperature;
/* The sleep timer, on the same middle line: the crescent and the minutes
 * left. This is the screen the timer is actually watched from - the panel is
 * asleep and the room is dark - so here it always gets its number. */
static lv_obj_t *s_saver_sleep_icon;
static lv_obj_t *s_saver_sleep_text;
static bool s_saver_sleep_shown;
/* How much of the date the middle line has room for. Decided by measuring
 * (see ui_screensaver_refresh_text) and then kept, because the decision is
 * what stops the line flipping between two forms: written long every pass and
 * shortened every pass, the block would be rendered afresh every second
 * instead of once a minute. Reset whenever something else on the line appears
 * or goes, which is the only way it can get roomier. */
typedef enum {
    UI_SAVER_DATE_FULL = 0,
    UI_SAVER_DATE_NO_WEEKDAY,
    UI_SAVER_DATE_NONE,
} ui_saver_date_form_t;
static ui_saver_date_form_t s_saver_date_form;
/* A theme came in with the cover up: what was written past LVGL is in the old
 * ground, and LVGL takes the cover for painted, so the next pass paints all
 * of it again. */
static bool s_saver_recolour;
static lv_obj_t *s_saver_track;
/* The block's bitmap, in the panel's wire order once rendered. */
static lv_draw_buf_t s_saver_bitmap;
static bool s_saver_bitmap_ok;
static int s_saver_block_w;
static int s_saver_block_h;
static int s_saver_line_h;
/* The line above the digits, including the gap under it: what the sleep timer
 * is drawn on, and what everything else is pushed down by. */
static int s_saver_sleep_line_h;
static uint32_t s_saver_text_ms;
static bool s_saver_icon_shown;
static weather_icon_t s_saver_icon_kind;
/* Where the block is written in the frame, and whether it has been. */
static int s_saver_x;
static int s_saver_y;
static bool s_saver_drawn;
static bool s_saver_dirty;
static uint32_t s_saver_draw_after_ms;
/* Between the three lines of the block, and between the date, the picture and
 * the temperature on the middle one. */
#define UI_SAVER_GAP 6
#define UI_SAVER_INLINE_GAP 10
/* How often the block's text is looked at while it is up: the time changes
 * once a minute and the track once a song, so a second is plenty. */
#define UI_SAVER_TEXT_MS 1000U
/* How long after the cover goes up before the block is first written: LVGL
 * paints the cover on its own next cycle, and a block written before that
 * would be painted over. */
#define UI_SAVER_FIRST_DRAW_MS 80U

static void ui_create_screensaver(void)
{
    s_saver_cover = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_saver_cover);
    lv_obj_set_pos(s_saver_cover, 0, 0);
    lv_obj_set_size(s_saver_cover, TFT_WIDTH, TFT_HEIGHT);
    // Its own role, not the ground - see UI_ROLE_SAVER.
    ui_paint(s_saver_cover, UI_PAINT_BG, UI_ROLE_SAVER, 0);
    lv_obj_set_style_bg_opa(s_saver_cover, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(s_saver_cover, UI_FONT_SAVER_TEXT, 0);
    lv_obj_clear_flag(s_saver_cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_saver_cover, LV_OBJ_FLAG_HIDDEN);

    /* Measured rather than laid out: the seven-segment face's width is the
     * font's business, and the block is as wide as the widest time it can
     * show - or three fifths of the panel, so the lines under it have room
     * on the narrow one. Rounded up to 32 pixels: the bitmap goes to the DMA
     * from PSRAM, and every chunk of it has to start and end on a cache
     * line, which a row of 64 bytes guarantees. */
    lv_point_t time_size;
    lv_text_get_size(&time_size, "88:88", UI_FONT_SAVER_CLOCK, 0, 0, LV_COORD_MAX,
                     LV_TEXT_FLAG_NONE);
    const int text_h = lv_font_get_line_height(UI_FONT_SAVER_TEXT);
    s_saver_line_h = text_h > UI_SAVER_WEATHER_ICON_PX ? text_h : UI_SAVER_WEATHER_ICON_PX;
    /* A small line above the digits, kept for the sleep timer. Above them
     * because it is the one thing here that is about to happen rather than
     * about now, and in the text face because a countdown in seven-segment
     * digits would read as a second clock.
     *
     * The line is reserved whether or not a timer is running: the block is one
     * bitmap, sized once. What it costs is that much of the range the block is
     * placed in across the panel - on the shortest one, 170 px with a 122 px
     * block, about half of it. The drift itself is along the other axis and is
     * not touched; what shrinks is how differently the block can sit from one
     * night to the next. */
    const int sleep_line_h =
        text_h > UI_STRIP_SLEEP_ICON_PX ? text_h : UI_STRIP_SLEEP_ICON_PX;
    s_saver_sleep_line_h = sleep_line_h + UI_SAVER_GAP;
    const int floor_w = TFT_WIDTH * 3 / 5;
    int width = time_size.x > floor_w ? time_size.x : floor_w;
    width = (width + 31) / 32 * 32;
    s_saver_block_w = width > TFT_WIDTH ? TFT_WIDTH / 32 * 32 : width;
    s_saver_block_h = s_saver_sleep_line_h + time_size.y + UI_SAVER_GAP + s_saver_line_h +
                      UI_SAVER_GAP + text_h;

    /* Hidden for good: the snapshot draws a hidden object all the same, and
     * a visible one would be drawn on the panel by LVGL as well. */
    s_saver_block = lv_obj_create(s_saver_cover);
    lv_obj_remove_style_all(s_saver_block);
    lv_obj_set_size(s_saver_block, s_saver_block_w, s_saver_block_h);
    /* Filled, because the snapshot of a bare block comes out black whatever
     * the cover around it is. */
    ui_paint(s_saver_block, UI_PAINT_BG, UI_ROLE_SAVER, 0);
    lv_obj_set_style_bg_opa(s_saver_block, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_saver_block, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_saver_block, LV_OBJ_FLAG_HIDDEN);

    /* Grey, not the accent: this is a night screen, and the digits are the
     * biggest thing on it. The lines under them a shade darker again. */
    s_saver_time = lv_label_create(s_saver_block);
    lv_obj_set_pos(s_saver_time, 0, s_saver_sleep_line_h);
    lv_obj_set_width(s_saver_time, s_saver_block_w);
    lv_obj_set_style_text_align(s_saver_time, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_saver_time, UI_FONT_SAVER_CLOCK, 0);
    ui_paint(s_saver_time, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    lv_label_set_text(s_saver_time, "--:--");

    /* The middle line is three things laid side by side and centred as one:
     * the date, the weather's picture and its temperature. Their x is set
     * whenever their text is, from their measured widths. */
    const int line_y = s_saver_sleep_line_h + time_size.y + UI_SAVER_GAP;
    s_saver_date = lv_label_create(s_saver_block);
    lv_obj_set_pos(s_saver_date, 0, line_y + (s_saver_line_h - text_h) / 2);
    ui_paint(s_saver_date, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_saver_date, "");

    s_saver_icon = lv_image_create(s_saver_block);
    lv_obj_set_pos(s_saver_icon, 0, line_y + (s_saver_line_h - UI_SAVER_WEATHER_ICON_PX) / 2);
    ui_paint(s_saver_icon, UI_PAINT_RECOLOR, UI_ROLE_DIM, 0);
    lv_obj_set_style_image_recolor_opa(s_saver_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_saver_icon, LV_OBJ_FLAG_HIDDEN);

    s_saver_temperature = lv_label_create(s_saver_block);
    lv_obj_set_pos(s_saver_temperature, 0, line_y + (s_saver_line_h - text_h) / 2);
    ui_paint(s_saver_temperature, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_saver_temperature, "");

    /* The top line: the crescent at the strip's size rather than the
     * screensaver's, because this line is one line of text tall and the
     * weather's 24 px picture would not sit in it. Their x is set with their
     * text, from the measured width of the pair. */
    s_saver_sleep_icon = lv_image_create(s_saver_block);
    lv_obj_set_pos(s_saver_sleep_icon, 0, (sleep_line_h - UI_STRIP_SLEEP_ICON_PX) / 2);
    lv_image_set_src(s_saver_sleep_icon, &UI_SLEEP_BITMAP(UI_STRIP_SLEEP_ICON_PX));
    ui_paint(s_saver_sleep_icon, UI_PAINT_RECOLOR, UI_ROLE_DIM, 0);
    lv_obj_set_style_image_recolor_opa(s_saver_sleep_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_saver_sleep_icon, LV_OBJ_FLAG_HIDDEN);

    s_saver_sleep_text = lv_label_create(s_saver_block);
    lv_obj_set_pos(s_saver_sleep_text, 0, (sleep_line_h - text_h) / 2);
    ui_paint(s_saver_sleep_text, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_saver_sleep_text, "");
    lv_obj_add_flag(s_saver_sleep_text, LV_OBJ_FLAG_HIDDEN);

    s_saver_track = lv_label_create(s_saver_block);
    lv_obj_set_pos(s_saver_track, 0, line_y + s_saver_line_h + UI_SAVER_GAP);
    lv_obj_set_width(s_saver_track, s_saver_block_w);
    lv_obj_set_style_text_align(s_saver_track, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_saver_track, LV_LABEL_LONG_DOT);
    ui_paint(s_saver_track, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_saver_track, "");

    /* The bitmap, in PSRAM: 128 KB on the wide panel, which the LVGL pool
     * does not have and the SPI RAM does not miss. Aligned, and sized to a
     * whole number of cache lines, for the DMA. Without it the clock is not
     * offered - the mode falls back to a dark panel. */
    const uint32_t stride =
        lv_draw_buf_width_to_stride((uint32_t)s_saver_block_w, LV_COLOR_FORMAT_RGB565);
    const uint32_t size = (stride * (uint32_t)s_saver_block_h + BOARD_DISPLAY_WIRE_ALIGN - 1U) /
                          BOARD_DISPLAY_WIRE_ALIGN * BOARD_DISPLAY_WIRE_ALIGN;
    void *pixels = heap_caps_aligned_alloc(BOARD_DISPLAY_WIRE_ALIGN, size, MALLOC_CAP_SPIRAM);
    if (pixels == NULL) {
        ESP_LOGW(TAG, "screensaver bitmap: no %u bytes of PSRAM; clock unavailable",
                 (unsigned)size);
        return;
    }
    lv_draw_buf_init(&s_saver_bitmap, (uint32_t)s_saver_block_w, (uint32_t)s_saver_block_h,
                     LV_COLOR_FORMAT_RGB565, stride, pixels, size);
    s_saver_bitmap_ok = true;
}

/* Renders the block into its bitmap and turns the bitmap to wire order. */
static void ui_screensaver_render_block(void)
{
    if (!s_saver_bitmap_ok) return;
    if (lv_snapshot_take_to_draw_buf(s_saver_block, LV_COLOR_FORMAT_RGB565, &s_saver_bitmap) !=
        LV_RESULT_OK) {
        ESP_LOGW(TAG, "screensaver bitmap: snapshot failed");
        return;
    }
    board_display_to_wire((uint16_t *)s_saver_bitmap.data,
                          (size_t)s_saver_block_w * (size_t)s_saver_block_h);
    s_saver_dirty = true;
}

/* True when the label's text was not already this, and sets it. */
static bool ui_set_label_text_note_change(lv_obj_t *label, const char *text)
{
    const char *current = lv_label_get_text(label);
    if (current != NULL && strcmp(current, text) == 0) return false;
    lv_label_set_text(label, text);
    return true;
}

/* Lays the middle line out from the widths its labels now have: the three
 * parts centred together, the picture and its number close, the date a
 * clear gap away. The labels size themselves to their text, which is why the
 * layout pass has to come first. */
/* What the middle line would take, laid out as below. Measured rather than
 * estimated: the parts are labels that size themselves to their text, and the
 * text is a month name in one of two languages. */
static int ui_screensaver_middle_line_width(void)
{
    lv_obj_update_layout(s_saver_block);
    const int date_w = lv_obj_get_width(s_saver_date);
    const int temperature_w = s_saver_icon_shown ? lv_obj_get_width(s_saver_temperature) : 0;
    const int weather_w =
        s_saver_icon_shown ? UI_SAVER_WEATHER_ICON_PX + UI_SAVER_GAP / 2 + temperature_w : 0;
    return date_w + (weather_w > 0 && date_w > 0 ? UI_SAVER_INLINE_GAP : 0) + weather_w;
}

static void ui_screensaver_place_middle_line(void)
{
    lv_obj_update_layout(s_saver_block);
    const int date_w = lv_obj_get_width(s_saver_date);
    const int total = ui_screensaver_middle_line_width();
    int x = (s_saver_block_w - total) / 2;
    if (x < 0) x = 0;
    lv_obj_set_x(s_saver_date, x);
    x += date_w + (date_w > 0 ? UI_SAVER_INLINE_GAP : 0);
    lv_obj_set_x(s_saver_icon, x);
    lv_obj_set_x(s_saver_temperature, x + UI_SAVER_WEATHER_ICON_PX + UI_SAVER_GAP / 2);
}

/* The line above the digits: the crescent and the minutes, centred as one
 * pair. Its own function because it is its own line - the middle one is three
 * things that have to share a width, this is two that always fit. */
static void ui_screensaver_place_sleep_line(void)
{
    if (!s_saver_sleep_shown) return;
    lv_obj_update_layout(s_saver_block);
    const int minutes_w = lv_obj_get_width(s_saver_sleep_text);
    const int total = UI_STRIP_SLEEP_ICON_PX + UI_SAVER_GAP / 2 + minutes_w;
    int x = (s_saver_block_w - total) / 2;
    if (x < 0) x = 0;
    lv_obj_set_x(s_saver_sleep_icon, x);
    lv_obj_set_x(s_saver_sleep_text, x + UI_STRIP_SLEEP_ICON_PX + UI_SAVER_GAP / 2);
}

/* The bitmap for a report's picture at the screensaver's size. */
static const lv_image_dsc_t *ui_saver_weather_bitmap(weather_icon_t icon)
{
    switch (icon) {
    case WEATHER_ICON_CLEAR_DAY:
        return &UI_WEATHER_BITMAP(clear_day, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_CLEAR_NIGHT:
        return &UI_WEATHER_BITMAP(clear_night, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_PARTLY_CLOUDY_DAY:
        return &UI_WEATHER_BITMAP(partly_cloudy_day, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_PARTLY_CLOUDY_NIGHT:
        return &UI_WEATHER_BITMAP(partly_cloudy_night, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_CLOUDY: return &UI_WEATHER_BITMAP(cloudy, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_FOG: return &UI_WEATHER_BITMAP(fog, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_RAIN: return &UI_WEATHER_BITMAP(rain, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_SNOW: return &UI_WEATHER_BITMAP(snow, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_SLEET: return &UI_WEATHER_BITMAP(sleet, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_THUNDERSTORM:
        return &UI_WEATHER_BITMAP(thunderstorm, UI_SAVER_WEATHER_ICON_PX);
    case WEATHER_ICON_NONE:
    case WEATHER_ICON_COUNT: break;
    }
    return NULL;
}

static void ui_screensaver_refresh_text(bool force)
{
    bool changed = force;
    int hour = 0;
    int minute = 0;
    const bool have_time = device_clock_now(&hour, &minute);
    char text[96];
    ui_screensaver_time_text(text, sizeof(text), have_time, hour, minute);
    changed |= ui_set_label_text_note_change(s_saver_time, text);

    int day = 0;
    int month = 0;
    int weekday = 0;
    const bool have_date = device_clock_today(&day, &month, &weekday);
    /* In whatever form last fitted; the decision is remade at the end of this
     * function, once everything else on the line has its text - what has to
     * fit is the whole line, and the date is the only part of it that can
     * give way. */
    if (s_saver_date_form == UI_SAVER_DATE_NONE) {
        text[0] = '\0';
    } else if (s_saver_date_form == UI_SAVER_DATE_NO_WEEKDAY) {
        ui_screensaver_date_short_text(text, sizeof(text), s_device_settings.language, have_date,
                                       day, month);
    } else {
        ui_screensaver_date_text(text, sizeof(text), s_device_settings.language, have_date, day,
                                 month, weekday);
    }
    changed |= ui_set_label_text_note_change(s_saver_date, text);

    /* The same reading the strip shows, so the two never disagree. */
    weather_report_t report;
    const bool weather = weather_current(&report);
    const lv_image_dsc_t *bitmap = weather ? ui_saver_weather_bitmap(report.icon) : NULL;
    const bool show_weather = bitmap != NULL;
    if (show_weather) {
        weather_temperature_text(text, sizeof(text), &report);
        changed |= ui_set_label_text_note_change(s_saver_temperature, text);
        if (report.icon != s_saver_icon_kind) {
            s_saver_icon_kind = report.icon;
            lv_image_set_src(s_saver_icon, bitmap);
            changed = true;
        }
    }
    if (show_weather != s_saver_icon_shown) {
        changed = true;
        /* The line just gained or lost a part, so how much date fits is an
         * open question again. */
        s_saver_date_form = UI_SAVER_DATE_FULL;
        s_saver_icon_shown = show_weather;
        if (show_weather) {
            lv_obj_clear_flag(s_saver_icon, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(s_saver_temperature, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_saver_icon, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_saver_temperature, LV_OBJ_FLAG_HIDDEN);
            s_saver_icon_kind = WEATHER_ICON_NONE;
        }
    }

    /* The minutes left, with their unit: the line has room here, and "45"
     * alone beside a date and a temperature would be one number too many to
     * read at a glance in the dark. */
    const sleep_timer_reading_t sleep = sleep_timer_service_reading();
    if (sleep.value != 0U) {
        snprintf(text, sizeof(text), "%u %s", (unsigned)sleep.value,
                 ui_text(sleep.seconds ? DEVICE_TEXT_SECONDS_SHORT : DEVICE_TEXT_MINUTES_SHORT));
        changed |= ui_set_label_text_note_change(s_saver_sleep_text, text);
    }
    if ((sleep.value != 0U) != s_saver_sleep_shown) {
        changed = true;
        s_saver_sleep_shown = sleep.value != 0U;
        if (s_saver_sleep_shown) {
            lv_obj_clear_flag(s_saver_sleep_icon, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(s_saver_sleep_text, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_saver_sleep_icon, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_saver_sleep_text, LV_OBJ_FLAG_HIDDEN);
        }
    }

    char track[2 * PLAYER_TITLE_MAX_LEN + 4];
    ui_screensaver_track_text(track, sizeof(track), s_now_playing.heading, s_now_playing.artist,
                              s_now_playing.title);
    changed |= ui_set_label_text_note_change(s_saver_track, track);

    /* The line has to fit inside the block, and in Russian on a portrait panel
     * it does not: "16 сентября, вт" beside a crescent and +11° measured 293 px
     * in a 256 px block, and what ran off the right edge was the temperature -
     * the degrees disappeared and the plus stayed, which is how it was
     * reported. So the date gives way in two steps, the weekday first and then
     * the date itself; the weather and the timer are readings that cannot be
     * shortened, and a person knows what day it is.
     *
     * Only ever measured here, after every part has its text - that is what
     * makes it the whole line rather than a guess about one of them. */
    /* Measured only when something on the line moved - otherwise the answer is
     * the one this already acted on. Each step drops the part a person can
     * best do without: the weekday, then the date. The weather and the timer
     * are readings that cannot be shortened. */
    while (changed && have_date && s_saver_date_form != UI_SAVER_DATE_NONE) {
        const int width = ui_screensaver_middle_line_width();
        if (width <= s_saver_block_w) break;
        s_saver_date_form = s_saver_date_form == UI_SAVER_DATE_FULL ? UI_SAVER_DATE_NO_WEEKDAY
                                                                   : UI_SAVER_DATE_NONE;
        if (s_saver_date_form == UI_SAVER_DATE_NO_WEEKDAY) {
            ESP_LOGI(TAG, "screensaver: the middle line wants %d px of %d; the weekday goes",
                     width, s_saver_block_w);
            ui_screensaver_date_short_text(text, sizeof(text), s_device_settings.language,
                                           have_date, day, month);
        } else {
            ESP_LOGI(TAG, "screensaver: still %d px of %d; the date goes too", width,
                     s_saver_block_w);
            text[0] = '\0';
        }
        (void)ui_set_label_text_note_change(s_saver_date, text);
    }

    /* Once a minute in practice: the time is what changes. */
    if (changed) {
        ui_screensaver_place_middle_line();
        ui_screensaver_place_sleep_line();
        ui_screensaver_render_block();
    }
}

/* The drift. The panel does the moving: every controller in the catalogue
 * can shift its whole picture along its long axis in hardware, at its own
 * refresh, and that is tear-free where any rewrite of the block is not - a
 * frame of it takes the bus 33 ms and the panel's own scan crosses it every
 * time, which on the thin strokes of the text read as a blink at each step.
 * So the block is written once, at the near end of that axis, and LVGL's
 * animation engine walks the scroll offset back and forth along the free
 * length; the writing of the block happens only when its text changes.
 *
 * The axis the panel offers is its gate axis: screen x on a landscape build,
 * y on a portrait one. Across the other axis the block does not travel - it
 * is placed at a different height each time the clock comes up instead. */
static bool ui_saver_scroll_axis_x(void)
{
    return TFT_WIDTH > TFT_HEIGHT;
}

/* How far the block can travel: the panel's long side less the block's
 * extent along it. */
static int ui_saver_travel(void)
{
    const int room = ui_saver_scroll_axis_x() ? TFT_WIDTH - s_saver_block_w
                                              : TFT_HEIGHT - s_saver_block_h;
    return room > 0 ? room : 0;
}

static void ui_saver_leg(int from, int to);

static void ui_saver_set_offset(void *target, int32_t value)
{
    (void)target;
    (void)board_display_scroll((int)value);
}

static void ui_saver_leg_done(lv_anim_t *anim)
{
    const int at = (int)anim->end_value;
    ui_saver_leg(at, at == 0 ? ui_saver_travel() : 0);
}

static void ui_saver_leg(int from, int to)
{
    lv_anim_t anim;
    lv_anim_init(&anim);
    /* The variable is only what tells this animation from the others; the
     * value goes to the panel, not to an object. */
    lv_anim_set_var(&anim, &s_saver);
    lv_anim_set_exec_cb(&anim, ui_saver_set_offset);
    lv_anim_set_values(&anim, from, to);
    lv_anim_set_duration(&anim, ui_screensaver_leg_ms(from, to));
    lv_anim_set_completed_cb(&anim, ui_saver_leg_done);
    lv_anim_start(&anim);
}

static void ui_saver_drift_start(void)
{
    ui_saver_leg(0, ui_saver_travel());
}

static void ui_saver_drift_stop(void)
{
    lv_anim_delete(&s_saver, NULL);
    /* Before the cover comes down and LVGL repaints: a picture written under
     * a scrolled frame would come up shifted. */
    (void)board_display_scroll(0);
}

/* Writes the block where it lives in the frame: at the near end of the
 * scroll axis, and at the height the drift chose for this showing. */
static void ui_screensaver_draw(void)
{
    if (!s_saver_bitmap_ok) return;
    if (s_saver_drawn && !s_saver_dirty) return;
    (void)board_display_draw_wire(s_saver_x, s_saver_y, s_saver_x + s_saver_block_w,
                                  s_saver_y + s_saver_block_h,
                                  (const uint16_t *)s_saver_bitmap.data);
    s_saver_drawn = true;
    s_saver_dirty = false;
}

/* --- the weather screensaver --------------------------------------------- */

/* Drawn the way the clock is, for the clock's reason: a redraw through LVGL
 * on this core is slow, and under the cover LVGL is told to look at nothing.
 * The screen is laid out once in a hidden block, snapshotted into a bitmap in
 * PSRAM when anything on it changes - the minute, the weather, the language -
 * and written to the panel in one piece. Once a minute is every change it
 * has, so the half second a full-panel snapshot costs is paid once a minute.
 *
 * The block is the panel's width rounded down to 32 pixels (the bitmap goes
 * to the DMA from PSRAM, a row of 64 bytes keeps every chunk on a cache line)
 * and its full height; what moves against burn-in is the content inside it,
 * a pixel a minute round a small square (ui_wx_shift). */
static lv_obj_t *s_wx_block;
static lv_obj_t *s_wx_content;
static lv_obj_t *s_wx_time;
static lv_obj_t *s_wx_date;
static lv_obj_t *s_wx_icon;
static lv_obj_t *s_wx_temperature;
static lv_obj_t *s_wx_feels;
static lv_obj_t *s_wx_none;
static lv_obj_t *s_wx_readings;
static lv_obj_t *s_wx_picto[3];
static lv_obj_t *s_wx_value[3];
static lv_obj_t *s_wx_name[3];
static lv_obj_t *s_wx_sunrise_picto;
static lv_obj_t *s_wx_sunrise;
static lv_obj_t *s_wx_sunset_picto;
static lv_obj_t *s_wx_sunset;
static lv_obj_t *s_wx_sky;
// The days' row, on the shapes tall enough for it.
#if UI_WX_FORECAST
static lv_obj_t *s_wx_days;
static lv_obj_t *s_wx_day_name[WEATHER_FORECAST_DAYS];
static lv_obj_t *s_wx_day_icon[WEATHER_FORECAST_DAYS];
static lv_obj_t *s_wx_day_range[WEATHER_FORECAST_DAYS];
static lv_obj_t *s_wx_day_drop[WEATHER_FORECAST_DAYS];
static lv_obj_t *s_wx_day_chance[WEATHER_FORECAST_DAYS];
#endif
static lv_obj_t *s_wx_source;
static lv_draw_buf_t s_wx_bitmap;
static bool s_wx_bitmap_ok;
static int s_wx_block_w;
static int s_wx_content_w;
static int s_wx_content_h;
// Where the weather group starts on a portrait panel, under the clock.
static int s_wx_weather_y;
static bool s_wx_up;
static bool s_wx_dirty;
static uint32_t s_wx_text_ms;
static uint32_t s_wx_draw_after_ms;
static uint32_t s_wx_minutes;
static weather_report_t s_wx_report;
static bool s_wx_have_report;

#define UI_WX_FONT_BIG (&UI_FONT_BOLD_DIGITS(UI_WX_BIG_PX))
#define UI_WX_FONT_TEXT (&UI_FONT_TEXT(UI_WX_TEXT_PX))
#define UI_WX_FONT_SMALL (&UI_FONT_TEXT(UI_WX_SMALL_PX))
#define UI_WX_FONT_RANGE (&UI_FONT_TEXT(UI_WX_RANGE_PX))

#define UI_WX_WEATHER_CASES(size)                                                          \
    case WEATHER_ICON_CLEAR_DAY: return &UI_WX_BITMAP(clear_day, size);                    \
    case WEATHER_ICON_CLEAR_NIGHT: return &UI_WX_BITMAP(clear_night, size);                \
    case WEATHER_ICON_PARTLY_CLOUDY_DAY: return &UI_WX_BITMAP(partly_cloudy_day, size);    \
    case WEATHER_ICON_PARTLY_CLOUDY_NIGHT: return &UI_WX_BITMAP(partly_cloudy_night, size); \
    case WEATHER_ICON_CLOUDY: return &UI_WX_BITMAP(cloudy, size);                          \
    case WEATHER_ICON_FOG: return &UI_WX_BITMAP(fog, size);                                \
    case WEATHER_ICON_RAIN: return &UI_WX_BITMAP(rain, size);                              \
    case WEATHER_ICON_SNOW: return &UI_WX_BITMAP(snow, size);                              \
    case WEATHER_ICON_SLEET: return &UI_WX_BITMAP(sleet, size);                            \
    case WEATHER_ICON_THUNDERSTORM: return &UI_WX_BITMAP(thunderstorm, size);              \
    default: return NULL;

static const lv_image_dsc_t *ui_wx_icon_bitmap(weather_icon_t icon)
{
    switch (icon) { UI_WX_WEATHER_CASES(UI_WX_ICON_PX) }
}

#if UI_WX_FORECAST
static const lv_image_dsc_t *ui_wx_day_bitmap(weather_icon_t icon)
{
    switch (icon) { UI_WX_WEATHER_CASES(UI_WX_DAY_ICON_PX) }
}
#endif

// The arrow for where the wind goes, from where it comes (weather_wind_point).
static const lv_image_dsc_t *ui_wx_wind_bitmap(int point)
{
    switch (point) {
    case 0: return &UI_WX_BITMAP(wind_0, UI_WX_PICTO_PX);
    case 1: return &UI_WX_BITMAP(wind_45, UI_WX_PICTO_PX);
    case 2: return &UI_WX_BITMAP(wind_90, UI_WX_PICTO_PX);
    case 3: return &UI_WX_BITMAP(wind_135, UI_WX_PICTO_PX);
    case 4: return &UI_WX_BITMAP(wind_180, UI_WX_PICTO_PX);
    case 5: return &UI_WX_BITMAP(wind_225, UI_WX_PICTO_PX);
    case 6: return &UI_WX_BITMAP(wind_270, UI_WX_PICTO_PX);
    case 7: return &UI_WX_BITMAP(wind_315, UI_WX_PICTO_PX);
    default: return NULL;
    }
}

static lv_obj_t *ui_wx_label(lv_obj_t *parent, const lv_font_t *font, ui_role_t role)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    ui_paint(label, UI_PAINT_TEXT, role, 0);
    lv_label_set_text(label, "");
    return label;
}

static lv_obj_t *ui_wx_image(lv_obj_t *parent, const lv_image_dsc_t *src)
{
    lv_obj_t *image = lv_image_create(parent);
    if (src != NULL) lv_image_set_src(image, src);
    return image;
}

static lv_obj_t *ui_wx_rule(lv_obj_t *parent, int y)
{
    lv_obj_t *rule = lv_obj_create(parent);
    lv_obj_remove_style_all(rule);
    lv_obj_set_pos(rule, 0, y);
    lv_obj_set_size(rule, s_wx_content_w, 1);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    ui_paint(rule, UI_PAINT_BG, UI_ROLE_RULE, 0);
    return rule;
}

static lv_obj_t *ui_wx_group(lv_obj_t *parent, int y, int h)
{
    lv_obj_t *group = lv_obj_create(parent);
    lv_obj_remove_style_all(group);
    lv_obj_set_pos(group, 0, y);
    lv_obj_set_size(group, s_wx_content_w, h);
    lv_obj_clear_flag(group, LV_OBJ_FLAG_SCROLLABLE);
    return group;
}

/* Builds the hidden block. Nothing is allocated for the bitmap here: the
 * mode is one of five, and 300 KB of PSRAM is taken the first time it is
 * actually used.
 *
 * Three choices a shape file makes (ui_layout.h): the top as clock left and
 * weather right, or both centred one over the other (UI_WX_PORTRAIT); the
 * readings as three columns or as rows (UI_WX_READING_ROWS); a forecast day
 * as its picture with the figures beside it, or stacked (UI_WX_DAYS_STACKED).
 * Everything else is measured from the faces. */
static void ui_create_weather_saver(void)
{
    s_wx_block_w = TFT_WIDTH / 32 * 32;
    s_wx_content_w = s_wx_block_w - 2 * UI_WX_MARGIN - UI_WX_SHIFT_PX;
    s_wx_content_h = TFT_HEIGHT - 2 * UI_WX_MARGIN - UI_WX_SHIFT_PX;
    const int big_h = lv_font_get_line_height(UI_WX_FONT_BIG);
    const int text_h = lv_font_get_line_height(UI_WX_FONT_TEXT);
    const int small_h = lv_font_get_line_height(UI_WX_FONT_SMALL);
    const int cw = s_wx_content_w;

    // Hidden for good, like the clock's: the snapshot draws it all the same.
    s_wx_block = lv_obj_create(s_saver_cover);
    lv_obj_remove_style_all(s_wx_block);
    lv_obj_set_size(s_wx_block, s_wx_block_w, TFT_HEIGHT);
    ui_paint(s_wx_block, UI_PAINT_BG, UI_ROLE_SAVER, 0);
    lv_obj_set_style_bg_opa(s_wx_block, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_wx_block, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_wx_block, LV_OBJ_FLAG_HIDDEN);
    s_wx_content = lv_obj_create(s_wx_block);
    lv_obj_remove_style_all(s_wx_content);
    lv_obj_set_size(s_wx_content, cw, s_wx_content_h);
    lv_obj_set_pos(s_wx_content, UI_WX_MARGIN, UI_WX_MARGIN);
    lv_obj_clear_flag(s_wx_content, LV_OBJ_FLAG_SCROLLABLE);

    s_wx_time = ui_wx_label(s_wx_content, UI_WX_FONT_BIG, UI_ROLE_TEXT);
    s_wx_date = ui_wx_label(s_wx_content, UI_WX_FONT_TEXT, UI_ROLE_SECONDARY);
    s_wx_temperature = ui_wx_label(s_wx_content, UI_WX_FONT_BIG, UI_ROLE_TEXT);
    s_wx_feels = ui_wx_label(s_wx_content, UI_WX_FONT_TEXT, UI_ROLE_SECONDARY);
    s_wx_icon = ui_wx_image(s_wx_content, NULL);
    s_wx_none = ui_wx_label(s_wx_content, UI_WX_FONT_TEXT, UI_ROLE_DIM);
    int y = 0;
#if UI_WX_PORTRAIT
    /* The clock and the date centred on top; the weather centred under them
     * as one group, placed when its text is known (ui_wx_place_weather). */
    lv_obj_set_width(s_wx_time, cw);
    lv_obj_set_style_text_align(s_wx_time, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_wx_date, cw);
    lv_obj_set_style_text_align(s_wx_date, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_wx_time, 0, 0);
    lv_obj_set_pos(s_wx_date, 0, big_h + 2);
    s_wx_weather_y = big_h + 2 + text_h + UI_WX_GAP;
    lv_obj_set_width(s_wx_none, cw);
    lv_obj_set_style_text_align(s_wx_none, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_wx_none, 0, s_wx_weather_y + (UI_WX_ICON_PX - text_h) / 2);
    const int weather_h = big_h + 2 + text_h > UI_WX_ICON_PX ? big_h + 2 + text_h : UI_WX_ICON_PX;
    y = s_wx_weather_y + weather_h + UI_WX_GAP;
#else
    lv_obj_set_pos(s_wx_time, 0, 0);
    lv_obj_set_pos(s_wx_date, 0, big_h + 2);
    lv_obj_align(s_wx_temperature, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_align(s_wx_feels, LV_ALIGN_TOP_RIGHT, 0, big_h + 2);
    lv_obj_align(s_wx_none, LV_ALIGN_TOP_RIGHT, 0, (big_h - text_h) / 2);
    s_wx_weather_y = 0;
    const int top_h = big_h + 2 + text_h > UI_WX_ICON_PX ? big_h + 2 + text_h : UI_WX_ICON_PX;
    y = top_h + UI_WX_GAP;
#endif
    (void)ui_wx_rule(s_wx_content, y);
    y += UI_WX_GAP + 2;

    lv_point_t hhmm;
    lv_text_get_size(&hhmm, "00:00", UI_WX_FONT_TEXT, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int picto_y = (text_h - UI_WX_PICTO_PX) / 2;
#if UI_WX_READING_ROWS
    /* The narrow panel: humidity and pressure side by side, the wind on its
     * own, then the sun - no names, the pictograms say them. */
    const int row_h = text_h + 2;
    const int readings_h = row_h * 3;
    s_wx_readings = ui_wx_group(s_wx_content, y, readings_h);
    for (int index = 0; index < 3; ++index) {
        const int row_x = index == 1 ? cw / 2 : 0;
        const int row_y = index == 2 ? row_h : 0;
        s_wx_picto[index] = ui_wx_image(s_wx_readings, NULL);
        lv_obj_set_pos(s_wx_picto[index], row_x, row_y + picto_y);
        s_wx_value[index] = ui_wx_label(s_wx_readings, UI_WX_FONT_TEXT, UI_ROLE_TEXT);
        lv_obj_set_pos(s_wx_value[index], row_x + UI_WX_PICTO_PX + 6, row_y);
        s_wx_name[index] = ui_wx_label(s_wx_readings, UI_WX_FONT_SMALL, UI_ROLE_DIM);
        lv_obj_add_flag(s_wx_name[index], LV_OBJ_FLAG_HIDDEN);
    }
    const int sun_y = row_h * 2;
#else
    /* Without the names under the figures on a small panel: the pictogram
     * says what each one is, and the line they took is the forecast's. */
    const int names_h = UI_WX_READING_NAMES ? small_h : 0;
    const int readings_h = text_h + names_h + 6 + text_h;
    s_wx_readings = ui_wx_group(s_wx_content, y, readings_h);
    const int column_w = cw / 3;
    for (int index = 0; index < 3; ++index) {
        const int x = index * column_w;
        const int text_x = x + UI_WX_PICTO_PX + 6;
        s_wx_picto[index] = ui_wx_image(s_wx_readings, NULL);
        lv_obj_set_pos(s_wx_picto[index], x, picto_y);
        s_wx_value[index] = ui_wx_label(s_wx_readings, UI_WX_FONT_TEXT, UI_ROLE_TEXT);
        lv_obj_set_pos(s_wx_value[index], text_x, 0);
        /* A name longer than its column is clipped with dots rather than
         * run into the next one: "ветер, порывы 12" on a 320 px panel. */
        s_wx_name[index] = ui_wx_label(s_wx_readings, UI_WX_FONT_SMALL, UI_ROLE_DIM);
        lv_label_set_long_mode(s_wx_name[index], LV_LABEL_LONG_DOT);
        lv_obj_set_size(s_wx_name[index], (index == 2 ? cw : x + column_w) - text_x, small_h);
        lv_obj_set_pos(s_wx_name[index], text_x, text_h);
        if (!UI_WX_READING_NAMES) lv_obj_add_flag(s_wx_name[index], LV_OBJ_FLAG_HIDDEN);
    }
    const int sun_y = text_h + names_h + 6;
#endif
    lv_image_set_src(s_wx_picto[0], &UI_WX_BITMAP(humidity, UI_WX_PICTO_PX));
    lv_image_set_src(s_wx_picto[1], &UI_WX_BITMAP(pressure, UI_WX_PICTO_PX));
    const int sun_w = UI_WX_PICTO_PX + 4 + hhmm.x + 14;
    s_wx_sunrise_picto = ui_wx_image(s_wx_readings, &UI_WX_BITMAP(sunrise, UI_WX_PICTO_PX));
    lv_obj_set_pos(s_wx_sunrise_picto, 0, sun_y + picto_y);
    s_wx_sunrise = ui_wx_label(s_wx_readings, UI_WX_FONT_TEXT, UI_ROLE_TEXT);
    lv_obj_set_pos(s_wx_sunrise, UI_WX_PICTO_PX + 4, sun_y);
    s_wx_sunset_picto = ui_wx_image(s_wx_readings, &UI_WX_BITMAP(sunset, UI_WX_PICTO_PX));
    lv_obj_set_pos(s_wx_sunset_picto, sun_w, sun_y + picto_y);
    s_wx_sunset = ui_wx_label(s_wx_readings, UI_WX_FONT_TEXT, UI_ROLE_TEXT);
    lv_obj_set_pos(s_wx_sunset, sun_w + UI_WX_PICTO_PX + 4, sun_y);
    s_wx_sky = ui_wx_label(s_wx_readings, UI_WX_FONT_SMALL, UI_ROLE_DIM);
    lv_label_set_long_mode(s_wx_sky, LV_LABEL_LONG_DOT);
#if UI_WX_PORTRAIT && UI_WX_READING_ROWS
    // The narrowest panel has no line to spare for the sky in words.
    lv_obj_add_flag(s_wx_sky, LV_OBJ_FLAG_HIDDEN);
    y += readings_h + UI_WX_GAP;
#elif UI_WX_PORTRAIT
    // No room beside the sun on a narrow panel: its own line under it.
    lv_obj_set_size(s_wx_sky, cw, small_h);
    lv_obj_set_pos(s_wx_sky, 0, sun_y + text_h + 2);
    lv_obj_set_height(s_wx_readings, readings_h + small_h + 2);
    y += readings_h + small_h + 2 + UI_WX_GAP;
#else
    lv_obj_set_size(s_wx_sky, cw - sun_w * 2, small_h);
    lv_obj_set_pos(s_wx_sky, sun_w * 2, sun_y + (text_h - small_h) / 2);
    y += readings_h + UI_WX_GAP;
#endif

#if UI_WX_FORECAST
    (void)ui_wx_rule(s_wx_content, y);
    y += UI_WX_GAP + 2;
    const int day_w = cw / WEATHER_FORECAST_DAYS;
    const int range_h = lv_font_get_line_height(UI_WX_FONT_RANGE);
#if UI_WX_DAYS_STACKED
    // Each day a column: the name, the picture, the range, the chance.
    const int days_h = small_h + 2 + UI_WX_DAY_ICON_PX + 2 + range_h + small_h;
#else
    // The chance line sits under the range, below the picture's middle.
    const int beside_h = small_h + 4 + UI_WX_DAY_ICON_PX / 2 + 2 + small_h;
    const int days_h = beside_h > small_h + 4 + UI_WX_DAY_ICON_PX ? beside_h
                                                                  : small_h + 4 + UI_WX_DAY_ICON_PX;
#endif
    s_wx_days = ui_wx_group(s_wx_content, y, days_h);
    for (int index = 0; index < WEATHER_FORECAST_DAYS; ++index) {
        const int x = index * day_w;
        s_wx_day_name[index] = ui_wx_label(s_wx_days, UI_WX_FONT_SMALL, UI_ROLE_SECONDARY);
        lv_obj_set_width(s_wx_day_name[index], day_w);
        lv_obj_set_style_text_align(s_wx_day_name[index], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_wx_day_name[index], x, 0);
        s_wx_day_icon[index] = ui_wx_image(s_wx_days, NULL);
        s_wx_day_range[index] = ui_wx_label(s_wx_days, UI_WX_FONT_RANGE, UI_ROLE_TEXT);
        s_wx_day_drop[index] = ui_wx_image(s_wx_days, &UI_WX_BITMAP(humidity, 16));
        s_wx_day_chance[index] = ui_wx_label(s_wx_days, UI_WX_FONT_SMALL, UI_ROLE_SECONDARY);
#if UI_WX_DAYS_STACKED
        lv_obj_set_pos(s_wx_day_icon[index], x + (day_w - UI_WX_DAY_ICON_PX) / 2, small_h + 2);
        const int range_y = small_h + 2 + UI_WX_DAY_ICON_PX + 2;
        lv_label_set_long_mode(s_wx_day_range[index], LV_LABEL_LONG_CLIP);
        lv_obj_set_size(s_wx_day_range[index], day_w, range_h);
        lv_obj_set_style_text_align(s_wx_day_range[index], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_wx_day_range[index], x, range_y);
        // The drop and the chance centred as a pair: placed with their text.
        lv_obj_set_pos(s_wx_day_drop[index], x, range_y + range_h + (small_h - 16) / 2);
        lv_obj_set_pos(s_wx_day_chance[index], x, range_y + range_h);
#else
        lv_obj_set_pos(s_wx_day_icon[index], x, small_h + 4);
        const int beside = x + UI_WX_DAY_ICON_PX + UI_WX_DAY_GAP;
        const int middle = small_h + 4 + UI_WX_DAY_ICON_PX / 2;
        lv_obj_set_pos(s_wx_day_range[index], beside, middle - range_h);
        lv_obj_set_pos(s_wx_day_drop[index], beside, middle + (small_h - 16) / 2 + 2);
        lv_obj_set_pos(s_wx_day_chance[index], beside + 16 + 4, middle + 2);
#endif
    }
#endif

    s_wx_source = ui_wx_label(s_wx_content, UI_WX_FONT_SMALL, UI_ROLE_DIM);
    lv_obj_align(s_wx_source, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
#if !UI_WX_SOURCE
    lv_obj_add_flag(s_wx_source, LV_OBJ_FLAG_HIDDEN);
#endif
}

/* The parts whose place depends on their text, set after it: the picture
 * beside the temperature, and on a narrow panel the reading's name after its
 * figure and a day's drop and chance centred under it. */
static void ui_wx_place(void)
{
    lv_obj_update_layout(s_wx_content);
    const int temperature_w = lv_obj_get_width(s_wx_temperature);
#if UI_WX_PORTRAIT
    const int feels_w = lv_obj_get_width(s_wx_feels);
    const int figures_w = temperature_w > feels_w ? temperature_w : feels_w;
    const int group_w = UI_WX_ICON_PX + 10 + figures_w;
    const int x = (s_wx_content_w - group_w) / 2;
    const int big_h = lv_font_get_line_height(UI_WX_FONT_BIG);
    const int text_h = lv_font_get_line_height(UI_WX_FONT_TEXT);
    const int block_h = big_h + 2 + text_h;
    const int top = s_wx_weather_y + (UI_WX_ICON_PX > block_h ? (UI_WX_ICON_PX - block_h) / 2 : 0);
    lv_obj_set_pos(s_wx_icon, x, s_wx_weather_y);
    lv_obj_set_pos(s_wx_temperature, x + UI_WX_ICON_PX + 10, top);
    lv_obj_set_pos(s_wx_feels, x + UI_WX_ICON_PX + 10, top + big_h + 2);
#else
    /* Left of the wider of the two lines it stands beside: a short "+9°"
     * over a long "ощущается +8°" had the picture over the second. */
    const int feels_w = lv_obj_get_width(s_wx_feels);
    const int figures_w = temperature_w > feels_w ? temperature_w : feels_w;
    int icon_x = s_wx_content_w - figures_w - 8 - UI_WX_ICON_PX;
    // And never over the clock, whatever a language makes of the line.
    const int clock_end = lv_obj_get_width(s_wx_time) + 6;
    if (icon_x < clock_end) icon_x = clock_end;
    lv_obj_set_pos(s_wx_icon, icon_x, 0);
#endif
#if UI_WX_READING_ROWS
    for (int index = 0; index < 3; ++index) {
        const int value_x = lv_obj_get_x(s_wx_value[index]);
        lv_obj_set_x(s_wx_name[index], value_x + lv_obj_get_width(s_wx_value[index]) + 8);
    }
#endif
#if UI_WX_FORECAST && UI_WX_DAYS_STACKED
    const int day_w = s_wx_content_w / WEATHER_FORECAST_DAYS;
    for (int index = 0; index < WEATHER_FORECAST_DAYS; ++index) {
        const int chance_w = lv_obj_get_width(s_wx_day_chance[index]);
        const int pair_w = 16 + 3 + chance_w;
        const int x = index * day_w + (day_w - pair_w) / 2;
        lv_obj_set_x(s_wx_day_drop[index], x);
        lv_obj_set_x(s_wx_day_chance[index], x + 16 + 3);
    }
#endif
}

static bool ui_wx_set_image(lv_obj_t *image, const lv_image_dsc_t *src)
{
    if (src == NULL) {
        if (lv_obj_has_flag(image, LV_OBJ_FLAG_HIDDEN)) return false;
        lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
        return true;
    }
    bool changed = false;
    if (lv_image_get_src(image) != src) {
        lv_image_set_src(image, src);
        changed = true;
    }
    if (lv_obj_has_flag(image, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(image, LV_OBJ_FLAG_HIDDEN);
        changed = true;
    }
    return changed;
}

static bool ui_wx_set_hidden(lv_obj_t *obj, bool hidden)
{
    if (obj == NULL || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return false;
    if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    return true;
}

/* Sets every label from the clock and the weather; true when anything the
 * snapshot would show is different. A new minute also takes the content one
 * step round its square. */
static bool ui_wx_refresh(bool force)
{
    const device_language_t language = s_device_settings.language;
    bool changed = force;
    char text[96];
    int hour = 0;
    int minute = 0;
    const bool have_time = device_clock_now(&hour, &minute);
    if (have_time) snprintf(text, sizeof(text), "%02d:%02d", hour, minute);
    else snprintf(text, sizeof(text), "--:--");
    if (ui_set_label_text_note_change(s_wx_time, text)) {
        changed = true;
        ++s_wx_minutes;
        int dx = 0;
        int dy = 0;
        ui_wx_shift(s_wx_minutes, UI_WX_SHIFT_PX, &dx, &dy);
        lv_obj_set_pos(s_wx_content, UI_WX_MARGIN + dx, UI_WX_MARGIN + dy);
    }
    int day = 0;
    int month = 0;
    int weekday = 0;
    const bool have_date = device_clock_today(&day, &month, &weekday);
    ui_screensaver_date_text(text, sizeof(text), language, have_date, day, month, weekday);
    changed |= ui_set_label_text_note_change(s_wx_date, text);

    weather_report_t report;
    const bool weather = weather_current(&report);
    if (!force && weather == s_wx_have_report &&
        (!weather || memcmp(&report, &s_wx_report, sizeof(report)) == 0) && !changed) {
        return false;
    }
    s_wx_have_report = weather;
    if (weather) s_wx_report = report;

    changed |= ui_wx_set_hidden(s_wx_none, weather);
    changed |= ui_wx_set_hidden(s_wx_temperature, !weather);
    changed |= ui_wx_set_hidden(s_wx_feels, !weather);
    changed |= ui_wx_set_hidden(s_wx_readings, !weather);
    changed |= ui_wx_set_hidden(s_wx_source, !weather || !UI_WX_SOURCE);
#if UI_WX_FORECAST
    changed |= ui_wx_set_hidden(s_wx_days, !weather || !report.days[0].valid);
#endif
    if (!weather) {
        changed |= ui_wx_set_image(s_wx_icon, NULL);
        changed |= ui_set_label_text_note_change(
            s_wx_none, language == DEVICE_LANGUAGE_EN ? "no weather" : "нет данных о погоде");
        return changed;
    }

    ui_wx_temperature_text(text, sizeof(text), report.temperature_c);
    changed |= ui_set_label_text_note_change(s_wx_temperature, text);
    ui_wx_feels_text(text, sizeof(text), language, &report, UI_WX_FEELS_BRIEF);
    changed |= ui_set_label_text_note_change(s_wx_feels, text);
    changed |= ui_wx_set_image(s_wx_icon, ui_wx_icon_bitmap(report.icon));

    ui_wx_humidity_text(text, sizeof(text), &report);
    changed |= ui_set_label_text_note_change(s_wx_value[0], text);
    changed |= ui_set_label_text_note_change(
        s_wx_name[0], language == DEVICE_LANGUAGE_EN ? "humidity" : "влажность");
    ui_wx_pressure_text(text, sizeof(text), language, &report);
    changed |= ui_set_label_text_note_change(s_wx_value[1], text);
    changed |= ui_set_label_text_note_change(
        s_wx_name[1], language == DEVICE_LANGUAGE_EN ? "pressure" : "давление");
    ui_wx_wind_text(text, sizeof(text), language, &report, UI_WX_WIND_POINT);
    changed |= ui_set_label_text_note_change(s_wx_value[2], text);
    ui_wx_wind_label(text, sizeof(text), language, &report);
    changed |= ui_set_label_text_note_change(s_wx_name[2], text);
    changed |= ui_wx_set_image(s_wx_picto[2],
                               ui_wx_wind_bitmap(weather_wind_point(report.wind_from_deg)));

    ui_wx_clock_text(text, sizeof(text), report.sunrise_min);
    changed |= ui_set_label_text_note_change(s_wx_sunrise, text);
    changed |= ui_wx_set_hidden(s_wx_sunrise_picto, text[0] == '\0');
    ui_wx_clock_text(text, sizeof(text), report.sunset_min);
    changed |= ui_set_label_text_note_change(s_wx_sunset, text);
    changed |= ui_wx_set_hidden(s_wx_sunset_picto, text[0] == '\0');
    ui_wx_sky_text(text, sizeof(text), language, &report);
    changed |= ui_set_label_text_note_change(s_wx_sky, text);

#if UI_WX_FORECAST
    for (int index = 0; index < WEATHER_FORECAST_DAYS; ++index) {
        const weather_day_t *forecast = &report.days[index];
        ui_wx_day_name(text, sizeof(text), language, index, forecast);
        changed |= ui_set_label_text_note_change(s_wx_day_name[index], text);
        changed |= ui_wx_set_image(s_wx_day_icon[index],
                                   forecast->valid ? ui_wx_day_bitmap(forecast->icon) : NULL);
        ui_wx_day_range_text(text, sizeof(text), forecast, UI_WX_RANGE_DEGREE,
                             UI_WX_RANGE_ONE_PLUS);
        changed |= ui_set_label_text_note_change(s_wx_day_range[index], text);
        ui_wx_day_chance_text(text, sizeof(text), forecast);
        changed |= ui_set_label_text_note_change(s_wx_day_chance[index], text);
        changed |= ui_wx_set_hidden(s_wx_day_drop[index], text[0] == '\0');
    }
#endif

    const char *source = s_device_settings.weather_provider == DEVICE_WEATHER_OPEN_METEO ? "Open-Meteo"
                         : s_device_settings.weather_provider == DEVICE_WEATHER_WTTR    ? "wttr.in"
                         : s_device_settings.weather_provider == DEVICE_WEATHER_OPENWEATHERMAP
                             ? "OpenWeatherMap"
                             : "";
    changed |= ui_set_label_text_note_change(s_wx_source, source);
    // Whatever moved with its text, placed once all of it is set.
    if (changed) {
        ui_wx_place();
#if !UI_WX_PORTRAIT
        /* The date shares the top with the weather's picture: one that runs
         * into it loses its weekday, as the clock screen's does. */
        if (lv_obj_get_width(s_wx_date) + 8 > lv_obj_get_x(s_wx_icon)) {
            ui_screensaver_date_short_text(text, sizeof(text), language, have_date, day, month);
            (void)ui_set_label_text_note_change(s_wx_date, text);
        }
#endif
    }
    return changed;
}

/* The bitmap, taken the first time the mode is used: the panel's width at
 * two bytes a pixel, in PSRAM, aligned for the DMA. */
static bool ui_wx_bitmap_ready(void)
{
    if (s_wx_bitmap_ok) return true;
    const uint32_t stride =
        lv_draw_buf_width_to_stride((uint32_t)s_wx_block_w, LV_COLOR_FORMAT_RGB565);
    const uint32_t size = (stride * (uint32_t)TFT_HEIGHT + BOARD_DISPLAY_WIRE_ALIGN - 1U) /
                          BOARD_DISPLAY_WIRE_ALIGN * BOARD_DISPLAY_WIRE_ALIGN;
    void *pixels = heap_caps_aligned_alloc(BOARD_DISPLAY_WIRE_ALIGN, size, MALLOC_CAP_SPIRAM);
    if (pixels == NULL) {
        ESP_LOGW(TAG, "weather screensaver: no %u bytes of PSRAM", (unsigned)size);
        return false;
    }
    lv_draw_buf_init(&s_wx_bitmap, (uint32_t)s_wx_block_w, (uint32_t)TFT_HEIGHT,
                     LV_COLOR_FORMAT_RGB565, stride, pixels, size);
    s_wx_bitmap_ok = true;
    return true;
}

static void ui_wx_render_and_draw(void)
{
    if (!ui_wx_bitmap_ready()) return;
    const int64_t started = esp_timer_get_time();
    if (lv_snapshot_take_to_draw_buf(s_wx_block, LV_COLOR_FORMAT_RGB565, &s_wx_bitmap) !=
        LV_RESULT_OK) {
        ESP_LOGW(TAG, "weather screensaver: snapshot failed");
        return;
    }
    board_display_to_wire((uint16_t *)s_wx_bitmap.data,
                          (size_t)s_wx_block_w * (size_t)TFT_HEIGHT);
    const int x = (TFT_WIDTH - s_wx_block_w) / 2;
    (void)board_display_draw_wire(x, 0, x + s_wx_block_w, TFT_HEIGHT,
                                  (const uint16_t *)s_wx_bitmap.data);
    s_wx_dirty = false;
    static bool s_logged;
    if (!s_logged) {
        s_logged = true;
        ESP_LOGI(TAG, "weather screensaver: first frame in %d ms",
                 (int)((esp_timer_get_time() - started) / 1000));
    }
}

static void ui_wx_poll(bool wanted, uint32_t now_ms)
{
    if (wanted && !s_wx_up) {
        s_wx_up = true;
        s_wx_text_ms = now_ms;
        s_wx_draw_after_ms = now_ms + UI_SAVER_FIRST_DRAW_MS;
        s_wx_dirty = ui_wx_refresh(true);
    } else if (!wanted && s_wx_up) {
        s_wx_up = false;
    }
    if (!s_wx_up) return;
    if ((uint32_t)(now_ms - s_wx_text_ms) >= UI_SAVER_TEXT_MS) {
        s_wx_text_ms = now_ms;
        s_wx_dirty |= ui_wx_refresh(false);
    }
    if (s_wx_dirty && (int32_t)(now_ms - s_wx_draw_after_ms) >= 0) ui_wx_render_and_draw();
}

static void ui_update_settings(void);

/* A reading every UI_AUTO_BACKLIGHT_PERIOD_MS while the sensor leads. Before
 * the screensaver's pass, which is what lights the panel at the new level. */
static void ui_auto_backlight_poll(uint32_t now_ms)
{
    if (!ui_auto_backlight_leads()) return;
    if ((uint32_t)(now_ms - s_auto_backlight_read_ms) < UI_AUTO_BACKLIGHT_PERIOD_MS) return;
    s_auto_backlight_read_ms = now_ms;
    uint32_t lux = 0U;
    if (!board_light_read_lux(&lux)) return;
    if (!ui_auto_backlight_update(&s_auto_backlight, lux)) return;
    const uint8_t level = ui_auto_backlight_level(&s_auto_backlight, s_device_settings.brightness);
    atomic_store_explicit(&s_auto_backlight_now, level, memory_order_release);
    if (s_device_settings.brightness == level && s_device_settings.screensaver_brightness == level) {
        return;
    }
    s_device_settings.brightness = level;
    s_device_settings.screensaver_brightness = level;
    device_settings_publish(&s_device_settings);
    ui_update_settings();
}

/* One pass: the pure part decides, this applies. The backlight is applied on
 * every pass and not only on a change, because the reload path writes it too
 * - see ui_backlight_apply(). */
static void ui_screensaver_poll(uint32_t now_ms)
{
    /* Connecting and reconnecting count as playing: a station being fetched
     * again is music about to come back, not a device left alone. Paused is
     * not - nothing is heard. */
    const player_playback_state_t playback = ui_player_state_playback(&s_player_ui);
    const bool playing = playback == PLAYER_PLAYBACK_PLAYING ||
                         playback == PLAYER_PLAYBACK_CONNECTING ||
                         playback == PLAYER_PLAYBACK_RECONNECTING;
    ui_screensaver_note_playing(&s_saver, &s_device_settings, playing, now_ms);
    (void)ui_screensaver_step(&s_saver, &s_device_settings, now_ms, TFT_WIDTH, TFT_HEIGHT,
                              s_saver_block_w, s_saver_block_h, &s_saver_view);
    ui_screensaver_view_t next = s_saver_view;
    ui_peek_apply(ui_peek_face(&s_peek, now_ms), &s_device_settings, TFT_WIDTH, TFT_HEIGHT,
                  s_saver_block_w, s_saver_block_h, &next);
    const bool changed = !s_have_shown_view || next.active != s_shown_view.active ||
                         next.backlight != s_shown_view.backlight ||
                         next.cover != s_shown_view.cover || next.clock != s_shown_view.clock ||
                         next.still != s_shown_view.still ||
                         next.weather != s_shown_view.weather || next.x != s_shown_view.x ||
                         next.y != s_shown_view.y;
    s_shown_view = next;
    s_have_shown_view = true;
    const ui_screensaver_view_t *view = &s_shown_view;
    ui_backlight_apply(view->backlight);
    /* Logged on the way in and out: the one question the log has to answer
     * is whether the panel went dark on its own. */
    static bool s_logged_active;
    if (view->active != s_logged_active) {
        s_logged_active = view->active;
        ESP_LOGI(TAG, "screensaver %s (mode=%d backlight=%u)",
                 view->active ? "on" : "off", (int)s_device_settings.screensaver,
                 (unsigned)view->backlight);
    }
    static bool s_clock_up;
    // Up standing still: placed in the middle, with no drift to run.
    static bool s_clock_still;
    static bool s_cover_up;
    static uint32_t s_cover_up_ms;
    if (changed) {
        if (view->cover && !s_cover_up) {
            s_cover_up = true;
            s_cover_up_ms = now_ms;
            lv_obj_clear_flag(s_saver_cover, LV_OBJ_FLAG_HIDDEN);
        } else if (!view->cover && s_cover_up) {
            s_cover_up = false;
            /* Invalidation back on first, or the cover coming down would
             * mark nothing and the screen under it would stay black. */
            lv_display_enable_invalidation(s_display, true);
            lv_obj_add_flag(s_saver_cover, LV_OBJ_FLAG_HIDDEN);
        } else if (s_cover_up &&
                   (view->clock != s_clock_up || view->weather != s_wx_up ||
                    (view->clock && view->still != s_clock_still))) {
            /* The mode changed under a cover already up - from the web page,
             * while the panel rests. What the old mode wrote went to the panel
             * past LVGL, which still takes the cover for painted, so it is
             * painted again: left alone, the weather stayed on round the
             * clock. Both modes wait out the first-draw delay, so the cover
             * goes down before either writes. */
            s_cover_up_ms = now_ms;
            lv_display_enable_invalidation(s_display, true);
            lv_obj_invalidate(s_saver_cover);
            /* Drifting to still or back: taken down here and put up again
             * below in its new place, on the cover painted over the old. */
            if (view->clock && s_clock_up && view->still != s_clock_still) {
                s_clock_up = false;
                ui_saver_drift_stop();
            }
        }
        if (view->clock && !s_clock_up) {
            s_clock_up = true;
            s_clock_still = view->still;
            s_saver_text_ms = now_ms;
            s_saver_draw_after_ms = now_ms + UI_SAVER_FIRST_DRAW_MS;
            s_saver_drawn = false;
            /* At the near end of the scroll axis, and across it wherever the
             * pure part put the block this time; standing still, just where
             * it put it. */
            s_saver_x = view->still || !ui_saver_scroll_axis_x() ? view->x : 0;
            s_saver_y = view->still || ui_saver_scroll_axis_x() ? view->y : 0;
            ui_screensaver_refresh_text(true);
            if (!view->still) ui_saver_drift_start();
        } else if (!view->clock && s_clock_up) {
            s_clock_up = false;
            ui_saver_drift_stop();
            s_saver_drawn = false;
        }
    }
    if (s_saver_recolour) {
        s_saver_recolour = false;
        if (s_cover_up) {
            s_cover_up_ms = now_ms;
            lv_display_enable_invalidation(s_display, true);
            lv_obj_invalidate(s_saver_cover);
            if (s_clock_up) {
                ui_screensaver_render_block();
                s_saver_drawn = false;
                s_saver_draw_after_ms = now_ms + UI_SAVER_FIRST_DRAW_MS;
            }
            if (s_wx_up) {
                s_wx_dirty = true;
                s_wx_draw_after_ms = now_ms + UI_SAVER_FIRST_DRAW_MS;
            }
        }
    }
    /* Once the cover has had its cycle to be painted, LVGL stops marking
     * anything dirty: the screen under the cover keeps living - the title
     * scroller every frame, the meter every pass - and every area it marked
     * was flushed to the panel as black, a full screen's worth every frame.
     * The screen's state is untouched; only LVGL stops looking at it. */
    if (s_cover_up && lv_display_is_invalidation_enabled(s_display) &&
        (uint32_t)(now_ms - s_cover_up_ms) >= UI_SAVER_FIRST_DRAW_MS) {
        lv_display_enable_invalidation(s_display, false);
    }
    ui_wx_poll(s_cover_up && view->weather, now_ms);
    if (!s_clock_up) return;
    if ((uint32_t)(now_ms - s_saver_text_ms) >= UI_SAVER_TEXT_MS) {
        s_saver_text_ms = now_ms;
        ui_screensaver_refresh_text(false);
    }
    if ((int32_t)(now_ms - s_saver_draw_after_ms) >= 0) ui_screensaver_draw();
}

/* Shows or hides the crescent and its minutes. Zero minutes is the whole of
 * "no timer" - see sleep_timer_remaining_minutes(), which never returns it
 * while one is running. */
/* The one slot beside the clock, and what stands in it: the sleep timer's
 * crescent with the minutes left, or the alarm clock's bell, or nothing.
 *
 * The timer wins when both are set, which is Ден's call and the right one: the
 * timer is the one about to act, and the alarm will still be there tomorrow.
 * The bell carries no time - the slot holds two characters and an alarm's is
 * five - and it does not need to: the mark's job is to say the device will act
 * on its own, and when is on the settings page and in the browser. */
static void ui_status_strip_update_sleep(ui_status_strip_t *strip)
{
    const sleep_timer_reading_t reading = sleep_timer_service_reading();
    const bool running = reading.value != 0U;
    const bool alarm = !running && alarm_config_valid(&s_device_settings.alarm);
    if (reading.value == strip->sleep_reading.value &&
        reading.seconds == strip->sleep_reading.seconds && alarm == strip->alarm_shown) {
        return;
    }
    const bool was_shown = strip->sleep_reading.value != 0U || strip->alarm_shown;
    const bool was_alarm = strip->alarm_shown;
    const bool shown = running || alarm;
    strip->sleep_reading = reading;
    strip->alarm_shown = alarm;

    if (alarm != was_alarm) {
        lv_image_set_src(strip->sleep_icon,
                         alarm ? (const void *)&UI_ALARM_BITMAP(UI_STRIP_SLEEP_ICON_PX)
                               : (const void *)&UI_SLEEP_BITMAP(UI_STRIP_SLEEP_ICON_PX));
    }
    if (shown != was_shown) {
        if (shown) {
            lv_obj_clear_flag(strip->sleep_icon, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(strip->sleep_icon, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (running && UI_STRIP_SLEEP_TEXT_FITS) {
        /* Seconds as ":45" - the slot has room for three digits and no unit,
         * and a bare "45" ticking down would read as minutes. */
        char text[8];
        snprintf(text, sizeof(text), reading.seconds ? ":%02u" : "%u", (unsigned)reading.value);
        ui_set_label_text_if_changed(strip->sleep_text, text);
        lv_obj_clear_flag(strip->sleep_text, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(strip->sleep_text, LV_OBJ_FLAG_HIDDEN);
    }
}

/* The four objects at `x`, as bars or, on the cable, the first alone as the
 * box the wired mark is drawn in. */
static void ui_status_strip_place_bars(ui_status_strip_t *strip, int32_t x)
{
    if (strip->wired) {
        lv_obj_set_pos(strip->bars[0], x, 6);
        return;
    }
    for (int bar = 0; bar < UI_WIFI_BARS; ++bar) {
        lv_obj_set_pos(strip->bars[bar], x + bar * 5, 7 + (12 - (3 + bar * 3)));
    }
}

static void ui_status_strip_shape_bars(ui_status_strip_t *strip)
{
    for (int bar = 0; bar < UI_WIFI_BARS; ++bar) {
        lv_obj_t *block = strip->bars[bar];
        if (bar > 0) {
            if (strip->wired) {
                lv_obj_add_flag(block, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_clear_flag(block, LV_OBJ_FLAG_HIDDEN);
            }
        } else if (strip->wired) {
            lv_obj_set_size(block, UI_WIRED_ICON_W, UI_WIRED_ICON_H);
            lv_obj_set_style_bg_opa(block, LV_OPA_TRANSP, 0);
        } else {
            lv_obj_set_size(block, 3, 3);
            lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
        }
        // Repainted by the next update, whatever was there.
        strip->bar_colour[bar] = 0U;
    }
}

/* The wired mark in the first bar's box, once LVGL has drawn the box - which
 * on the cable is see-through. A callback on an object the strip already has,
 * where three more objects for the mark's parts would cost the pool. */
static void ui_status_wired_draw(lv_event_t *event)
{
    const ui_status_strip_t *strip = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (strip == NULL || !strip->wired || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(lv_event_get_target_obj(event), &box);
    ui_wired_icon_draw(layer, &box, lv_color_hex(strip->bar_colour[0]));
}

static void ui_status_strip_update(ui_status_strip_t *strip,
                                   const player_snapshot_t *snapshot)
{
    if (strip == NULL || strip->clock == NULL) return;

    int hour = 0;
    int minute = 0;
    const bool have_time = device_clock_now(&hour, &minute);
    char clock_text[8];
    ui_status_clock_text(clock_text, sizeof(clock_text), have_time, hour, minute);
    ui_set_label_text_if_changed(strip->clock, clock_text);
    ui_status_strip_update_weather(strip);
    ui_status_strip_update_sleep(strip);

    if (snapshot->wired != strip->wired) {
        strip->wired = snapshot->wired;
        ui_status_strip_shape_bars(strip);
        strip->rssi_w = -1;  // placed afresh below
    }
    const uint8_t bars = ui_status_wifi_bars(snapshot->wifi_rssi_valid,
                                             snapshot->wifi_rssi_dbm);
    for (int bar = 0; bar < UI_WIFI_BARS; ++bar) {
        // Unlit bars stay visible in a dim shade rather than hiding, so the
        // shape reads as a scale at rest instead of a missing icon.
        const uint32_t colour = strip->wired || bar < (int)bars ? ui_hex(UI_ROLE_SECONDARY)
                                                                : ui_hex(UI_ROLE_BAR_OFF);
        if (strip->bar_colour[bar] == colour) continue;
        strip->bar_colour[bar] = colour;
        if (strip->wired && bar == 0) {
            lv_obj_invalidate(strip->bars[bar]);  // the mark takes the colour when drawn
        } else {
            lv_obj_set_style_bg_color(strip->bars[bar], lv_color_hex(colour), 0);
        }
    }
    char rssi_text[8];
    if (strip->wired) {
        rssi_text[0] = '\0';  // a cable has no signal to read
    } else if (snapshot->wifi_rssi_valid) {
        snprintf(rssi_text, sizeof(rssi_text), "%d", (int)snapshot->wifi_rssi_dbm);
    } else {
        snprintf(rssi_text, sizeof(rssi_text), "--");
    }
    ui_set_label_text_if_changed(strip->rssi, rssi_text);
    lv_point_t rssi_size;
    lv_text_get_size(&rssi_size, rssi_text, UI_FONT_BODY, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (rssi_size.x != strip->rssi_w) {
        strip->rssi_w = rssi_size.x;
        // The mark against the margin, where the reading would end.
        ui_status_strip_place_bars(strip, strip->wired ? TFT_WIDTH - UI_CONTENT_X - UI_WIRED_ICON_W
                                                       : TFT_WIDTH - UI_CONTENT_X - rssi_size.x - 23);
    }
}

/* Draws the bars, called by LVGL once the strip's own background is down.
 *
 * They are drawn rather than being objects of their own, and the difference is
 * not a matter of taste: LVGL's pool is 64 KB and mostly spoken for, twenty
 * eight more objects ran it dry, and with LV_USE_LOG off an allocation that
 * fails ends in LV_ASSERT_NULL - a bare `while(1)` inside the refresh, which
 * showed up as the UI task pinning its core from the first frame and the
 * screen never appearing at all. One object costs nothing per bar. */
static void ui_buffer_graph_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);

    lv_draw_rect_dsc_t bar;
    lv_draw_rect_dsc_init(&bar);
    bar.bg_color = ui_color(UI_ROLE_SECONDARY);
    bar.bg_opa = LV_OPA_COVER;

    for (size_t column = 0U; column < UI_BUFFER_GRAPH_BARS; ++column) {
        uint8_t percent = 0U;
        if (!ui_buffer_graph_bar(&s_buffer_graph, column, &percent)) continue;
        const int height = ui_buffer_graph_bar_height(percent, UI_SRC_BUFFER_GRAPH_H);
        /* A column with no bar at all - the strip still filling, or a buffer
         * that ran dry - is left as ground rather than drawn one pixel high,
         * which would read as "a little" where there is none. */
        if (height <= 0) continue;
        const int32_t left = box.x1 + (int32_t)column * UI_BUFFER_GRAPH_PITCH;
        // Bars stand on the strip's floor, so they grow upwards.
        const lv_area_t area = {
            .x1 = left,
            .x2 = left + UI_BUFFER_GRAPH_BAR_W - 1,
            .y1 = box.y2 - height + 1,
            .y2 = box.y2,
        };
        lv_draw_rect(layer, &bar, &area);
    }
}

/* Puts the strip on screen or takes it off, and while it is on, walks it.
 *
 * `known` is false where the source has no backlog to report at all: the
 * strip is emptied then rather than fed zeroes, because a buffer nobody is
 * filling is not a buffer running dry. */
static void ui_show_buffer_graph(bool visible, bool known, uint8_t percent)
{
    if (s_source_buffer_graph == NULL) return;
    if (!visible) {
        if (!lv_obj_has_flag(s_source_buffer_graph, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_add_flag(s_source_buffer_graph, LV_OBJ_FLAG_HIDDEN);
            /* Emptied on the way out, not on the way in: the bars of the
             * station that was playing say nothing about the next one, and
             * clearing here means the strip is already right when it returns.
             */
            ui_buffer_graph_reset(&s_buffer_graph, ui_tick_get_ms());
        }
        return;
    }
    const bool was_hidden = lv_obj_has_flag(s_source_buffer_graph, LV_OBJ_FLAG_HIDDEN);
    if (was_hidden) lv_obj_clear_flag(s_source_buffer_graph, LV_OBJ_FLAG_HIDDEN);
    if (!known) {
        ui_buffer_graph_reset(&s_buffer_graph, ui_tick_get_ms());
        return;
    }
    /* Invalidated only when a bar was actually taken, or when the strip has
     * just come back: the draw runs from the refresh, and asking for one every
     * poll would redraw the footer a hundred times a second. */
    if (ui_buffer_graph_step(&s_buffer_graph, ui_tick_get_ms(), percent) || was_hidden) {
        lv_obj_invalidate(s_source_buffer_graph);
    }
}

/* Runs every poll rather than only on a snapshot change: both readings here
 * come straight from the owning subsystem and move far too often to belong in
 * a structure the web diffs against. */
static void ui_update_footer(void)
{
    if (lv_screen_active() != s_source_screen) return;

    /* A file has a position, a stream does not, so the left of the footer says
     * different things for each. Where a track is matters more than how full
     * the buffer is - reading a file, the buffer sits at the brim and never
     * moves. */
    uint32_t elapsed = 0U;
    uint32_t total = 0U;
    // Two hour-long times and a separator: 12 + 3 + 12 and room to spare, so
    // the compiler can see it never truncates.
    char left_text[32];
    /* Set only where the buffer is what the footer's left slot is showing. The
     * strip is the same reading in another form, so it belongs to that one
     * branch and not to the time a file or a track shows there. */
    bool buffer_slot = false;
    uint8_t buffer_fill = 0U;
    bool buffer_known = false;
    uint8_t played_percent = 0U;
    const bool have_track = player_control_track_progress(&elapsed, &total);
    bool have_bar = have_track && file_track_progress_percent(elapsed, total,
                                                             &played_percent);
    if (ui_seek_is_active(&s_player_seek)) {
        /* Both readouts follow the knob rather than the file while the mode
         * is open: the bar is being aimed, not reported, and the number
         * beside it is how the place being aimed at is read exactly. The
         * track plays on underneath, a second or two away from either. */
        elapsed = ui_seek_target(&s_player_seek);
        played_percent = ui_seek_percent(&s_player_seek);
        have_bar = true;
    }
    if (have_track) {
        char elapsed_text[12];
        file_track_time_text(elapsed_text, sizeof(elapsed_text), elapsed);
        if (total > 0U) {
            char total_text[12];
            file_track_time_text(total_text, sizeof(total_text), total);
            snprintf(left_text, sizeof(left_text), "%s / %s", elapsed_text, total_text);
        } else {
            // The length is not known until the first frame is decoded; the
            // position already is, and is worth showing on its own.
            snprintf(left_text, sizeof(left_text), "%s", elapsed_text);
        }
    } else if (audio_source_is_files(ui_player_state_source(&s_player_ui)) ||
               ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_DLNA ||
               ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_FM) {
        /* A file's buffer sits at the brim from the first block, so the
         * reading says nothing; and until the decoder has found its first
         * frame there is no position to show either. The slot stays empty
         * rather than opening the screen with a number about nothing.
         *
         * A media server is here for a blunter reason: nothing feeds the
         * reading at all. player_control_input_fill() answers only for files
         * and for stations, so this source got the slot, the strip and a
         * permanent "Буфер --" - a gauge with no needle, which is worse than
         * no gauge. The tuner has no buffer at all - its samples go from the
         * I2S input to the output block by block - and kept the radio's
         * strip on screen until it was added here. */
        left_text[0] = '\0';
    } else {
        buffer_slot = true;
        buffer_known = player_control_input_fill(&buffer_fill);
        if (buffer_known) {
            snprintf(left_text, sizeof(left_text), ui_text(DEVICE_TEXT_BUFFER_FORMAT),
                     (unsigned int)buffer_fill);
        } else {
            // Nothing playing, or a source with no backlog at all. A dash says
            // that; a zero would claim the buffer had run dry.
            snprintf(left_text, sizeof(left_text), "%s", ui_text(DEVICE_TEXT_BUFFER_UNKNOWN));
        }
    }
    /* One reading, two faces, and exactly one of them on screen: the strip
     * only when the setting asks for it and the slot is the buffer's, so a
     * file's elapsed time is never drawn over by bars about a buffer it does
     * not have. */
    const bool graph_slot = buffer_slot &&
                            s_device_settings.buffer_view == DEVICE_BUFFER_VIEW_GRAPH;
    ui_show_buffer_graph(graph_slot, buffer_known, buffer_fill);
    ui_set_label_text_if_changed(s_source_buffer, graph_slot ? "" : left_text);

    if (have_bar) {
        lv_obj_clear_flag(s_source_progress, LV_OBJ_FLAG_HIDDEN);
        lv_obj_t *played = lv_obj_get_child(s_source_progress, 0);
        if (played != NULL) {
            const int32_t width = (int32_t)(((unsigned int)UI_SRC_BODY_W * played_percent) / 100U);
            const int32_t clamped = width < 1 ? 1 : width;
            // Written only on a change, like every other value in this loop:
            // a resize invalidates, and this runs every pass.
            if (lv_obj_get_width(played) != clamped) lv_obj_set_width(played, clamped);
        }
    } else {
        lv_obj_add_flag(s_source_progress, LV_OBJ_FLAG_HIDDEN);
    }

    /* Where the sound goes: the rune appears (or the speaker icon becomes
     * it, on a shape with no room) while a Bluetooth speaker has it, or while
     * it goes out over S/PDIF. A speaker wins: it is what is heard, and the
     * board stops S/PDIF while one has the bus. Only on a change - this runs
     * every pass. */
    const ui_sound_out_t sound_out = bt_link_output_connected() ? UI_SOUND_OUT_BLUETOOTH
                                     : board_audio_spdif_active() ? UI_SOUND_OUT_SPDIF
                                                                  : UI_SOUND_OUT_LOCAL;
    if (sound_out != s_source_sound_out) {
        s_source_sound_out = sound_out;
        const lv_image_dsc_t *rune = sound_out == UI_SOUND_OUT_SPDIF ? &ui_feed_icon_spdif_16
                                                                      : &ui_feed_icon_bluetooth_16;
        const uint32_t colour = sound_out == UI_SOUND_OUT_BLUETOOTH ? UI_COLOR_BLUETOOTH
                                : sound_out == UI_SOUND_OUT_SPDIF   ? UI_COLOR_SPDIF
                                                                    : ui_hex(UI_ROLE_SECONDARY);
#ifdef UI_SRC_BT_ICON_X
        if (sound_out != UI_SOUND_OUT_LOCAL) {
            lv_image_set_src(s_source_bt_icon, rune);
            lv_obj_set_style_image_recolor(s_source_bt_icon, lv_color_hex(colour), 0);
            lv_obj_clear_flag(s_source_bt_icon, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_source_bt_icon, LV_OBJ_FLAG_HIDDEN);
        }
#else
        lv_image_set_src(s_source_volume_icon,
                         sound_out != UI_SOUND_OUT_LOCAL ? rune : &ui_feed_icon_volume_16);
#endif
        lv_obj_set_style_image_recolor(s_source_volume_icon, lv_color_hex(colour), 0);
    }

    const uint8_t volume = board_audio_volume();
    char volume_text[8];
    snprintf(volume_text, sizeof(volume_text), "%u", (unsigned int)volume);
    ui_set_label_text_if_changed(s_source_volume, volume_text);
    /* Only where nothing else stands in that strip: a station, or a rotor
     * track before it has a length. A file's correction would come from its
     * tags and never move - nothing there to watch - and its bar has the
     * room. */
    audio_level_status_t level;
    board_audio_level_status(&level);
    /* For the bench: what the levelling makes of a station, when it changes
     * its mind and every half minute while it is still on its way. */
    static uint8_t s_level_logged_phase = AUDIO_LEVEL_OFF;
    static uint32_t s_level_logged_ms;
    const uint32_t level_now_ms = lv_tick_get();
    if (level.phase != s_level_logged_phase ||
        (level.phase == AUDIO_LEVEL_LEARNING && level_now_ms - s_level_logged_ms >= 30000U)) {
        static const char *const k_phases[] = {"off", "measuring", "learning", "settled"};
        ESP_LOGI(TAG, "level: %s, est %.1f LUFS, gain %.1f dB -> %.1f dB%s",
                 k_phases[level.phase < 4U ? level.phase : 0U], (double)level.loudness,
                 (double)level.gain_db, (double)level.wanted_db,
                 level.capped ? ", no room to lift" : "");
        s_level_logged_phase = level.phase;
        s_level_logged_ms = level_now_ms;
    }
    char level_text[24];
    const bool stream = s_player_ui.source == AUDIO_SOURCE_INTERNET_RADIO ||
                        s_player_ui.source == AUDIO_SOURCE_YANDEX;
    const bool show_level =
        stream && !have_bar &&
        ui_level_text(&level, ui_text(DEVICE_TEXT_DB_SHORT), ui_text(DEVICE_TEXT_LEVEL_MEASURING),
                      ui_text(DEVICE_TEXT_LEVEL_CAPPED), level_text, sizeof(level_text));
    if (show_level) {
        ui_set_label_text_if_changed(s_source_level, level_text);
        /* The station name's colour while the level is still being found,
         * its own once it is: the colour says whether the figure is the
         * station's yet. Set only on a change - of the phase, or of the
         * theme, which moves the accent's value. */
        static bool s_level_tinted;
        static uint32_t s_level_tint;
        const bool tinted = ui_level_settling(&level);
        const uint32_t tint = ui_hex(UI_ROLE_ACCENT);
        if (tinted != s_level_tinted || (tinted && tint != s_level_tint)) {
            s_level_tinted = tinted;
            s_level_tint = tint;
            if (tinted) {
                lv_obj_set_style_text_color(s_source_level, lv_color_hex(tint), 0);
            } else {
                lv_obj_remove_local_style_prop(s_source_level, LV_STYLE_TEXT_COLOR, 0);
            }
        }
        if (lv_obj_has_flag(s_source_level, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_clear_flag(s_source_level, LV_OBJ_FLAG_HIDDEN);
        }
    } else if (!lv_obj_has_flag(s_source_level, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(s_source_level, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_t *fill_bar = lv_obj_get_child(s_source_volume_bar, 0);
    if (fill_bar != NULL) {
        const int32_t width = (int32_t)(((unsigned int)UI_SRC_VOLUME_BAR_W * volume) / 100U);
        const int32_t clamped = width < 1 ? 1 : width;
        // Same reason as the meter blocks: resizing invalidates, and this runs
        // every pass while the volume changes only when the knob turns.
        if (lv_obj_get_width(fill_bar) != clamped) lv_obj_set_width(fill_bar, clamped);
    }
}

/* The badge and the state line answer the same question, so they are decided
 * together: whichever is showing, the other is not, and the performer row is
 * only the performer's when neither wants it. */
static void ui_update_playback_marks(const player_snapshot_t *snapshot)
{
    const bool paused = snapshot->playback_state == PLAYER_PLAYBACK_PAUSED;
    if (paused) {
        lv_obj_clear_flag(s_source_pause, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_source_pause, LV_OBJ_FLAG_HIDDEN);
    }

    /* A bitmap per state rather than one recoloured: an outline heart, a solid
     * one and a struck-through one are different shapes, and marks told apart
     * by brightness alone would read as "liked, dimly" rather than as three
     * different answers. */
    const int8_t like = !snapshot->track_likeable ? -1
                        : snapshot->track_disliked ? 2
                        : snapshot->track_liked    ? 1
                                                   : 0;
    if (like != s_source_like_shown) {
        s_source_like_shown = like;
        if (like < 0) {
            lv_obj_add_flag(s_source_like, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_image_set_src(s_source_like, like == 2 ? &ui_feed_icon_heart_slash_16
                                            : like == 1 ? &ui_feed_icon_heart_filled_16
                                                        : &ui_feed_icon_heart_16);
            /* The rejection is muted like the empty heart, not accented like
             * the filled one: it is not something the screen is celebrating,
             * and the shape already says which of the two it is. */
            lv_obj_set_style_image_recolor(
                s_source_like, lv_color_hex(like == 1 ? ui_hex(UI_ROLE_ACCENT) : ui_hex(UI_ROLE_SECONDARY)), 0);
            lv_obj_clear_flag(s_source_like, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

/* Puts `state` on the performer row, or gives the row back to the performer.
 *
 * Hiding one of the two is what makes this safe. They share a row because
 * there is no third line to spare, and an earlier version relied on the
 * performer being empty whenever a state was worth showing - which is false on
 * pause, where the title is still there and the two drew on top of each
 * other. */
/* The line under the title, chosen from the snapshot.
 *
 * A message from the player wins over the name of the state: "Stopped" is true
 * and useless, and why it is stopped is the thing worth the row. Nothing on
 * this panel showed snapshot->error at all until now - it reached the browser
 * and stopped there - so a press that started nothing, or an account without a
 * subscription, was a screen with no explanation on it. */
static void ui_set_state_line(const char *state, const char *artist, bool error);

/* Whether the play autoplay sent last failed. A station's shows as its error
 * state; a Yandex station's does not - the API out of reach, it never opened
 * a stream, and the player reads plain "stopped" (bench, 2026-11-15) - so a
 * play refused since the last one went out counts as well. */
static bool ui_autoplay_retry_failed(const player_snapshot_t *snapshot)
{
    return snapshot->playback_state == PLAYER_PLAYBACK_ERROR ||
           (snapshot->playback_state == PLAYER_PLAYBACK_STOPPED &&
            player_control_start_failures() != s_autoplay_retry_failures);
}

static void ui_set_state_line_from(const player_snapshot_t *snapshot,
                                   const char *state, const char *artist)
{
    // A start that will be tried again is not a failure to report yet.
    if (ui_autoplay_retry_pending(&s_autoplay_retry, snapshot->active_source,
                                  ui_autoplay_retry_failed(snapshot),
                                  snapshot->playback_state == PLAYER_PLAYBACK_PLAYING ||
                                      snapshot->playback_state == PLAYER_PLAYBACK_PAUSED)) {
        ui_set_state_line(ui_text(DEVICE_TEXT_STATE_RECONNECTING), artist, false);
        return;
    }
    if (snapshot->error[0] != '\0') {
        ui_set_state_line(snapshot->error, artist, true);
        return;
    }
    ui_set_state_line(state, artist, snapshot->playback_state == PLAYER_PLAYBACK_ERROR);
}

static void ui_set_state_line(const char *state, const char *artist, bool error)
{
    const bool show_state = state != NULL && state[0] != '\0';
    ui_set_label_text_if_changed(s_source_status, show_state ? state : "");
    /* Set on every pass rather than only when it changes: the label is shared
     * by every state the screen shows, and a colour left behind would paint the
     * next "Connecting..." in the failure's red. */
    lv_obj_set_style_text_color(s_source_status,
                                lv_color_hex(error ? UI_COLOR_ERROR : ui_hex(UI_ROLE_DIM)), 0);
    ui_set_label_text_if_changed(s_source_artist, show_state ? "" : artist);
    if (show_state) {
        lv_obj_add_flag(s_source_artist, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_source_status, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_source_status, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_source_artist, LV_OBJ_FLAG_HIDDEN);
    }
}

/* The same three readings either way; only their shape follows the space they
 * are given - one line across the wide panel, a stacked column beside the
 * cover on the narrow one. */
static void ui_set_stream_readings(const player_snapshot_t *snapshot)
{
    char text[64];
#if UI_SRC_STREAM_LINES
    ui_radio_stream_lines(text, sizeof(text), snapshot->codec, snapshot->bitrate_kbps,
                          snapshot->sample_rate_hz);
#elif UI_SRC_STREAM_BRIEF
    ui_radio_stream_brief(text, sizeof(text), snapshot->codec, snapshot->bitrate_kbps,
                          snapshot->sample_rate_hz);
#else
    ui_radio_stream_text(text, sizeof(text), snapshot->codec, snapshot->bitrate_kbps,
                         snapshot->sample_rate_hz);
#endif
    ui_set_label_text_if_changed(s_source_stream, text);
}

/* The snapshot's two strings and the tags are about the source the player
 * is on, and for a moment after a source is picked the screen is already the
 * new one's while the player is still on the old: the tuner's "Стерео, сигнал
 * 5/5" came up as a Yandex track (Ден, 2026-12-17). Until the two agree there
 * is nothing to say about the new source's track. */
static bool ui_snapshot_is_shown_source(const player_snapshot_t *snapshot)
{
    return snapshot->active_source == ui_player_state_source(&s_player_ui);
}

static const char *ui_snapshot_context(const player_snapshot_t *snapshot)
{
    return ui_snapshot_is_shown_source(snapshot) ? snapshot->context : "";
}

static const char *ui_snapshot_stream_title(const player_snapshot_t *snapshot)
{
    return ui_snapshot_is_shown_source(snapshot) ? snapshot->stream_title : "";
}

static void ui_update_files_status(const player_snapshot_t *snapshot)
{
    audio_tags_t tags;
    const bool tagged =
        ui_snapshot_is_shown_source(snapshot) && player_control_track_tags(&tags);
    ui_now_playing_t now;
    ui_now_playing_for_file(ui_snapshot_context(snapshot), ui_snapshot_stream_title(snapshot),
                            tagged ? &tags : NULL, &now);
    ui_note_now_playing(&now);

    ui_scroller_set_text(&s_source_title, now.heading);
    ui_scroller_set_text(&s_source_detail, now.title);
    // The performer row is the state line's whenever there is a state worth
    // naming. Pause is not one - the badge says it.
    /* A file that will not open is a failure too, and it reaches this line the
     * same way the radio's does. */
    ui_set_state_line_from(snapshot,
                           snapshot->playback_state == PLAYER_PLAYBACK_STOPPED
                               ? ui_text(DEVICE_TEXT_CHOOSE_FILE)
                               : "",
                           now.artist);
    ui_set_stream_readings(snapshot);
}

/* A media server has no list to take a name from and no tags of its own to
 * read: what it knows arrives the way a station's does, in the two strings the
 * chain filled - the container it is playing out of, and "performer - track".
 * So it is drawn by the station derivation with no list behind it, which is
 * exactly what web_socket.c falls back to, and the panel and the page cannot
 * end up saying different things about the same track. */
static void ui_update_dlna_status(const player_snapshot_t *snapshot)
{
    ui_now_playing_t now;
    ui_now_playing_for_station(false, "", ui_snapshot_context(snapshot),
                               ui_snapshot_stream_title(snapshot), &now);
    ui_note_now_playing(&now);

    ui_scroller_set_text(&s_source_title, now.heading);
    ui_scroller_set_text(&s_source_detail, now.title);

    /* Nothing playing yet is a browser waiting to be used, not a failure - the
     * same line the volumes show, worded for a server. */
    const char *state = "";
    if (snapshot->playback_state == PLAYER_PLAYBACK_STOPPED) {
        state = ui_text(DEVICE_TEXT_CHOOSE_TRACK);
    } else if (snapshot->playback_state != PLAYER_PLAYBACK_PLAYING &&
               snapshot->playback_state != PLAYER_PLAYBACK_PAUSED) {
        state = ui_radio_state_text(snapshot->playback_state);
    }
    ui_set_state_line_from(snapshot, state, now.artist);
    ui_set_stream_readings(snapshot);
}

/* The phone, drawn the way a media server's track is: its name where a
 * station's goes, "performer - track" under it. With no phone on, the state
 * line says where to find the device; a phone on but idle says nothing,
 * since its own screen is where play is pressed. */
static void ui_update_bluetooth_status(const player_snapshot_t *snapshot)
{
    audio_tags_t tags;
    const bool tagged =
        ui_snapshot_is_shown_source(snapshot) && player_control_track_tags(&tags);
    ui_now_playing_t now;
    ui_now_playing_for_phone(ui_snapshot_context(snapshot), tagged ? &tags : NULL, &now);
    ui_note_now_playing(&now);

    ui_scroller_set_text(&s_source_title, now.heading[0] != '\0'
                                                     ? now.heading
                                                     : ui_text(DEVICE_TEXT_SOURCE_BLUETOOTH));
    ui_scroller_set_text(&s_source_detail, now.title);
    const char *state = "";
    /* Room for the longer of the two texts with a 32-byte name in it. */
    char pairing[96];
    if (snapshot->playback_state == PLAYER_PLAYBACK_STOPPED && snapshot->context[0] == '\0') {
        char name[DEVICE_NAME_MAX];
        device_settings_device_name(name, sizeof(name));
        snprintf(pairing, sizeof(pairing), ui_text(DEVICE_TEXT_BLUETOOTH_PAIRING), name);
        state = pairing;
    } else if (snapshot->playback_state != PLAYER_PLAYBACK_PLAYING &&
               snapshot->playback_state != PLAYER_PLAYBACK_PAUSED &&
               snapshot->playback_state != PLAYER_PLAYBACK_STOPPED) {
        state = ui_radio_state_text(snapshot->playback_state);
    }
    ui_set_state_line_from(snapshot, state, now.artist);
    ui_set_stream_readings(snapshot);
}

/* Hidden or shown only when that changes: every flag change invalidates, and
 * this runs on every pass of the poll loop. */
static void ui_set_hidden(lv_obj_t *object, bool hidden)
{
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN) == hidden) return;
    if (hidden) {
        lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
}

#if UI_SRC_SOURCE_ROW
/* The lit frame is the source the player screen is drawing, not the
 * snapshot's: while a select is confirmed the rest of the screen is already
 * the new source's, and the row should not be the one thing still showing the
 * old one. The row follows the carousel, so a source switched off in Settings
 * leaves it at once - and with one source left there is no row: a lamp that
 * is always lit says nothing. The frames line up with the rows above them,
 * from the column's left edge or about its middle, however many there are. */
#if UI_SRC_SOURCE_FM_MOVES
/* The meter under the row on FM, which stands under the radiotext there, or
 * back where every other source has it. */
static void ui_place_meter(bool fm)
{
    static bool s_placed_fm;
    if (fm == s_placed_fm) return;
    s_placed_fm = fm;
    const int32_t vu_y = fm ? UI_SRC_FM_VU_Y : UI_SRC_VU_Y;
    lv_obj_set_y(s_source_rule_top, fm ? UI_SRC_FM_RULE_TOP : UI_SRC_RULE_TOP);
    lv_obj_set_y(s_source_rule_bottom, fm ? UI_SRC_FM_RULE_BOTTOM : UI_SRC_RULE_BOTTOM);
    for (size_t channel = 0; channel < 2U; ++channel) {
        for (size_t segment = 0; segment < UI_VU_SEGMENTS; ++segment) {
            lv_obj_set_y(s_source_vu[channel][segment], vu_y + (int32_t)channel * UI_SRC_VU_PITCH);
        }
        lv_obj_set_y(s_source_vu_mark[channel],
                     vu_y + (channel == 0U ? UI_SRC_VU_MARK_L_DY : UI_SRC_VU_MARK_R_DY));
    }
}
#endif

/* Where a frame stands: along the row - from the column's left edge, or about
 * its middle - or, on FM where the shape has no row's room, in a block of
 * short rows in the footer's empty left slot. */
static void ui_place_source_frame(unsigned slot, unsigned shown, bool fm)
{
#if UI_SRC_SOURCE_FM_GRID
    if (fm) {
        s_source_row_px[slot] =
            UI_SRC_SOURCE_FM_GRID_X + (int32_t)(slot % UI_SRC_SOURCE_FM_PER_ROW) * UI_SRC_SOURCE_PITCH;
        s_source_row_py[slot] =
            UI_SRC_SOURCE_FM_GRID_Y +
            (int32_t)(slot / UI_SRC_SOURCE_FM_PER_ROW) * (UI_SRC_SOURCE_H + UI_SRC_SOURCE_FM_ROW_GAP);
        lv_obj_set_pos(s_source_row_box[slot], s_source_row_px[slot], s_source_row_py[slot]);
        return;
    }
#endif
    int32_t first = UI_SRC_SOURCE_X;
#if UI_SRC_SOURCE_CENTRED
    first += (UI_SRC_TEXT_W - ((int32_t)(shown - 1U) * UI_SRC_SOURCE_PITCH + UI_SRC_SOURCE_W)) / 2;
#else
    (void)shown;
#endif
    s_source_row_px[slot] = UI_SRC_SOURCE_LONE ? first : first + (int32_t)slot * UI_SRC_SOURCE_PITCH;
    s_source_row_py[slot] = fm ? UI_SRC_SOURCE_FM_Y : UI_SRC_SOURCE_Y;
    lv_obj_set_pos(s_source_row_box[slot], s_source_row_px[slot], s_source_row_py[slot]);
}

static void ui_update_source_row(void)
{
    if (lv_screen_active() != s_source_screen) return;
    const ui_menu_visible_mask_t mask = ui_feed_model_visible_mask(&s_feed_model);
    const audio_source_t lit = ui_player_state_source(&s_player_ui);
    if (s_source_row_drawn && mask == s_source_row_mask && lit == s_source_row_lit) return;
    s_source_row_drawn = true;
    s_source_row_mask = mask;
    s_source_row_lit = lit;
    unsigned shown = 0U;
    for (unsigned rank = 0U; rank < UI_FEED_ITEM_COUNT && shown < UI_SRC_SOURCE_MAX; ++rank) {
        const unsigned item = (unsigned)ui_menu_item_in_order((uint8_t)rank);
        if (!ui_menu_item_is_visible((ui_menu_item_t)item, mask)) continue;
        /* Yandex by name: activation leaves it out, because on the carousel
         * it opens a list rather than a source - and asked through it, the
         * row had no Yandex frame, so a wave lit nothing at all. */
        audio_source_t source = AUDIO_SOURCE_NONE;
        if (item == UI_FEED_YANDEX) {
            source = AUDIO_SOURCE_YANDEX;
        } else if (!ui_feed_model_activate((ui_feed_item_t)item, &source)) {
            continue;
        }
        s_source_row_source[shown] = source;
        lv_image_set_src(s_source_row_mark[shown], ui_feed_icon_row((ui_feed_item_t)item));
        if (source == lit) {
            lv_obj_add_state(s_source_row_box[shown], LV_STATE_CHECKED);
            lv_obj_add_state(s_source_row_mark[shown], LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(s_source_row_box[shown], LV_STATE_CHECKED);
            lv_obj_remove_state(s_source_row_mark[shown], LV_STATE_CHECKED);
        }
        ++shown;
    }
    const bool fm = lit == AUDIO_SOURCE_FM;
#if UI_SRC_SOURCE_FM_MOVES
    ui_place_meter(fm);
#endif
    for (unsigned slot = 0U; slot < UI_SRC_SOURCE_MAX; ++slot) {
        const bool on = slot < shown && shown >= 2U &&
                        (!UI_SRC_SOURCE_LONE || s_source_row_source[slot] == lit);
        if (!on) s_source_row_source[slot] = AUDIO_SOURCE_NONE;
        if (on) ui_place_source_frame(slot, shown, fm);
        ui_set_hidden(s_source_row_box[slot], !on);
    }
}

/* The source under a tap, or none. Each frame reaches halfway to its
 * neighbour and UI_SRC_SOURCE_SLACK_PX past its own edges otherwise: with the
 * frames alone a finger a few pixels wide of one fell through to the pause
 * underneath, and the music stopped instead of changing (Ден, 2026-12-06). */
#define UI_SRC_SOURCE_SLACK_PX 12
static audio_source_t ui_source_row_at(int x, int y)
{
    const int half_gap = (UI_SRC_SOURCE_PITCH - UI_SRC_SOURCE_W + 1) / 2;
    for (unsigned slot = 0U; !UI_SRC_SOURCE_LONE && slot < UI_SRC_SOURCE_MAX; ++slot) {
        if (s_source_row_source[slot] == AUDIO_SOURCE_NONE) continue;
        const bool before = slot > 0U && s_source_row_source[slot - 1U] != AUDIO_SOURCE_NONE &&
                            s_source_row_py[slot - 1U] == s_source_row_py[slot];
        const bool after = slot + 1U < UI_SRC_SOURCE_MAX &&
                           s_source_row_source[slot + 1U] != AUDIO_SOURCE_NONE &&
                           s_source_row_py[slot + 1U] == s_source_row_py[slot];
        const int left = s_source_row_px[slot] - (before ? half_gap : UI_SRC_SOURCE_SLACK_PX);
        const int right =
            s_source_row_px[slot] + UI_SRC_SOURCE_W + (after ? half_gap : UI_SRC_SOURCE_SLACK_PX);
        if (x >= left && x < right && y >= s_source_row_py[slot] - UI_SRC_SOURCE_SLACK_PX &&
            y < s_source_row_py[slot] + UI_SRC_SOURCE_H + UI_SRC_SOURCE_SLACK_PX) {
            return s_source_row_source[slot];
        }
    }
    return AUDIO_SOURCE_NONE;
}
#endif

/* The digits over the title and the track and the marks over the readings,
 * or the four of them back. */
static void ui_show_fm_face(bool fm)
{
    ui_set_hidden(s_source_fm_digits, !fm);
    ui_set_hidden(s_source_title.box, fm);
    ui_set_hidden(s_source_detail.box, fm);
    ui_set_hidden(s_fm_marks, !fm);
    ui_set_hidden(s_source_stream, fm);
#if UI_SRC_FM_TEXT_ROW
    ui_set_hidden(s_fm_text.box, !fm);
#endif
}

/* Sized off the body face, so they sit on the readings line as text would
 * on every panel: the stereo mark as tall as a capital, the steps half
 * that, the RDS mark a boxed word. */
#define UI_FM_STEREO_H (UI_FONT_BODY_PX * 7 / 10)
// Two rings overlapping by a third, as on the Minimal look.
#define UI_FM_STEREO_W (UI_FM_STEREO_H * 3 / 2 + 2)
/* The signal as five blocks in a row, the level meter's shape made small:
 * as wide as a narrow letter, half as tall as a capital. */
#define UI_FM_STEP_W (UI_FONT_BODY_PX / 2)
#define UI_FM_STEP_H (UI_FONT_BODY_PX / 3)
#define UI_FM_STEP_GAP 2
// Clear of the word, so the two read as two marks.
#define UI_FM_STEPS_X (UI_FM_STEREO_W + UI_FONT_BODY_PX / 2)
#define UI_FM_STEPS_W (UI_FM_SIGNAL_STEPS * (UI_FM_STEP_W + UI_FM_STEP_GAP))
// Room inside the RDS frame, round the capitals.
#define UI_FM_RDS_PAD 2

/* Two overlapping rings, the mark a receiver lights for stereo - the
 * Minimal look's, in place of the word, which said the same in more room. */
static void ui_fm_stereo_draw(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    if (object == NULL || layer == NULL) return;
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const int32_t height = lv_area_get_height(&box);
    lv_draw_arc_dsc_t ring;
    lv_draw_arc_dsc_init(&ring);
    ring.color = lv_color_hex(s_fm_marks_stereo == 1 ? UI_COLOR_FM_STEREO : ui_hex(UI_ROLE_DIM));
    ring.width = 1;
    ring.start_angle = 0;
    ring.end_angle = 360;
    ring.radius = (uint16_t)(height / 2);
    ring.center.y = box.y1 + height / 2;
    ring.center.x = box.x1 + height / 2;
    lv_draw_arc(layer, &ring);
    ring.center.x = box.x2 - height / 2;
    lv_draw_arc(layer, &ring);
}

static void ui_create_fm_marks(void)
{
#if UI_SRC_FM_TEXT_ROW
    s_fm_text = ui_scroller_create(s_source_screen, UI_SRC_FM_TEXT_X, UI_SRC_FM_TEXT_Y,
                                   UI_SRC_FM_TEXT_W, UI_SRC_LINE_H);
    lv_obj_set_style_text_font(s_fm_text.box, UI_FONT_BODY, 0);
    ui_paint(s_fm_text.box, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    ui_scroller_set_scrolling(&s_fm_text, true);
#if UI_SRC_FM_TEXT_CENTRED
    s_fm_text.centred = true;
#endif
    lv_obj_add_flag(s_fm_text.box, LV_OBJ_FLAG_HIDDEN);
#endif

    s_fm_marks = lv_obj_create(s_source_screen);
    lv_obj_remove_style_all(s_fm_marks);
    lv_obj_remove_flag(s_fm_marks, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_fm_marks, UI_SRC_FM_MARKS_X, UI_SRC_FM_MARKS_Y);
    lv_obj_set_size(s_fm_marks, UI_SRC_FM_MARKS_W, UI_SRC_FM_MARKS_H);
    lv_obj_add_flag(s_fm_marks, LV_OBJ_FLAG_HIDDEN);

    /* Where the signal blocks and the RDS frame stand: after the word on one
     * row, or each on a row of its own under it. */
#if UI_SRC_FM_MARKS_STACKED
    const int32_t steps_x = 0;
    const int32_t steps_row = UI_SRC_LINE_H;
    const int32_t rds_x = 0;
    const int32_t rds_row = 2 * UI_SRC_LINE_H;
#else
    const int32_t steps_x = UI_FM_STEPS_X;
    const int32_t steps_row = 0;
    const int32_t rds_x = UI_FM_STEPS_X + UI_FM_STEPS_W + UI_FONT_BODY_PX / 2;
    const int32_t rds_row = 0;
#endif

    /* Five equal blocks, lit from the left in the stereo mark's yellow - the
     * level meter's look, not a fan like the Wi-Fi mark in the strip, since
     * the two signals are not the same thing. Standing on the text's
     * baseline, as the rings do: the face says how far above the bottom of
     * its line that is. */
    const int32_t baseline = UI_SRC_LINE_H - UI_FONT_BODY->base_line;
    s_fm_stereo = lv_obj_create(s_fm_marks);
    lv_obj_remove_style_all(s_fm_stereo);
    lv_obj_remove_flag(s_fm_stereo, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_fm_stereo, UI_FM_STEREO_W, UI_FM_STEREO_H);
    lv_obj_set_pos(s_fm_stereo, 0, baseline - UI_FM_STEREO_H);
    lv_obj_add_event_cb(s_fm_stereo, ui_fm_stereo_draw, LV_EVENT_DRAW_MAIN, NULL);
    for (int step = 0; step < UI_FM_SIGNAL_STEPS; ++step) {
        s_fm_signal[step] = lv_obj_create(s_fm_marks);
        lv_obj_remove_style_all(s_fm_signal[step]);
        lv_obj_set_style_bg_opa(s_fm_signal[step], LV_OPA_COVER, 0);
        ui_paint(s_fm_signal[step], UI_PAINT_BG, UI_ROLE_FM_UNLIT, 0);
        lv_obj_set_size(s_fm_signal[step], UI_FM_STEP_W, UI_FM_STEP_H);
        lv_obj_set_pos(s_fm_signal[step], steps_x + step * (UI_FM_STEP_W + UI_FM_STEP_GAP),
                       steps_row + baseline - UI_FM_STEP_H);
    }

    /* The RDS mark: a frame the height of the capitals with a little room
     * round them, standing on the baseline like the rest, and the word in it
     * on that same baseline. A label with a border was a line tall, taller
     * than the row, and the row cut its frame off at the bottom. */
    const int32_t cap = UI_FONT_BODY_PX * 7 / 10;
    const int32_t frame_h = cap + 2 * UI_FM_RDS_PAD + 2;
    s_fm_rds = lv_obj_create(s_fm_marks);
    lv_obj_remove_style_all(s_fm_rds);
    lv_obj_remove_flag(s_fm_rds, LV_OBJ_FLAG_SCROLLABLE);
    ui_paint(s_fm_rds, UI_PAINT_BORDER, UI_ROLE_SECONDARY, 0);
    lv_obj_set_style_border_width(s_fm_rds, 1, 0);
    lv_obj_set_style_radius(s_fm_rds, 3, 0);
    lv_obj_set_style_pad_hor(s_fm_rds, UI_FM_RDS_PAD + 1, 0);
    lv_obj_set_size(s_fm_rds, LV_SIZE_CONTENT, frame_h);
    lv_obj_set_pos(s_fm_rds, rds_x, rds_row + baseline + UI_FM_RDS_PAD + 1 - frame_h);
    lv_obj_t *word = lv_label_create(s_fm_rds);
    lv_label_set_text(word, "RDS");
    ui_paint(word, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    // Its baseline on the frame's inner bottom edge, less the padding.
    const int32_t word_baseline = UI_FONT_BODY->line_height - UI_FONT_BODY->base_line;
    lv_obj_set_pos(word, 0, frame_h - 1 - UI_FM_RDS_PAD - word_baseline);
    lv_obj_add_flag(s_fm_rds, LV_OBJ_FLAG_HIDDEN);
}

/* Only what changed is touched: this runs every pass of the poll loop. */
static void ui_update_fm_marks(const player_snapshot_t *snapshot)
{
    const uint32_t now = ui_tick_get_ms();
    const int stereo = ui_min_steady(&s_fm_stereo_steady, snapshot->fm_stereo ? 1U : 0U,
                                     UI_FM_MARK_HOLD_MS, now);
    if (stereo != s_fm_marks_stereo) {
        s_fm_marks_stereo = stereo;
        lv_obj_invalidate(s_fm_stereo);
    }
    const int signal = ui_min_steady(&s_fm_signal_steady, (uint8_t)snapshot->fm_signal,
                                     UI_FM_MARK_HOLD_MS, now);
    if (signal != s_fm_marks_signal) {
        s_fm_marks_signal = signal;
        for (int step = 0; step < UI_FM_SIGNAL_STEPS; ++step) {
            lv_obj_set_style_bg_color(
                s_fm_signal[step],
                lv_color_hex(step < signal ? UI_COLOR_FM_STEREO : ui_hex(UI_ROLE_FM_UNLIT)), 0);
        }
    }
    const int rds = ui_min_steady(&s_fm_rds_steady, snapshot->fm_rds ? 1U : 0U,
                                  UI_FM_MARK_HOLD_MS, now);
    if (rds != s_fm_marks_rds) {
        s_fm_marks_rds = rds;
        ui_set_hidden(s_fm_rds, rds == 0);
    }
}

static void ui_update_fm_status(const player_snapshot_t *snapshot)
{
    fm_preset_t preset;
    const bool on_preset = snapshot->active_item_index != PLAYER_ITEM_NONE &&
                           player_control_fm_preset_at(snapshot->active_item_index, &preset) &&
                           preset.name[0] != '\0';
    char rds_name[RDS_PS_TEXT_MAX];
    char radiotext[RDS_RT_TEXT_MAX];
    player_control_fm_rds(rds_name, sizeof(rds_name), radiotext, sizeof(radiotext));
    ui_now_playing_t now;
    ui_now_playing_for_tuner(snapshot->context, on_preset ? preset.name : NULL, rds_name,
                             radiotext, &now);
    ui_note_now_playing(&now);
    const bool named = on_preset || rds_name[0] != '\0';
    /* The digits say the number alone: the unit is the one thing about it
     * nobody needs read out, and the face has no letters. The seek's
     * moving channel is in the context, so it is taken from there. */
    char digits[12];
    /* While tuning by hand the digits are the knob's, ahead of the tuner;
     * following a seek they are the chip's own, moving as it searches. */
    if (ui_fm_tune_is_active(&s_fm_tune) && s_fm_tune_following &&
        (snapshot->fm_khz != s_fm_tune_follow_from ||
         (uint32_t)(ui_tick_get_ms() - s_fm_tune_follow_ms) >= UI_FM_TUNE_FOLLOW_MS)) {
        ui_fm_tune_follow(&s_fm_tune, snapshot->fm_khz, ui_tick_get_ms());
        s_fm_tune_following = false;
    }
    if (ui_fm_tune_is_active(&s_fm_tune) && !s_fm_tune_following) {
        player_fm_frequency_text(ui_fm_tune_khz(&s_fm_tune), digits, sizeof(digits));
    } else {
        /* The screen turns to FM on the press, before the player has, and
         * until it does the context is the last source's - a station's name,
         * whose letters the seven-segment face does not have: LVGL drew a
         * white box for each of them where the frequency was about to come.
         * Only a word the face can draw is taken; until then the row is
         * blank. */
        size_t length = strcspn(snapshot->context, " ");
        if (length >= sizeof(digits) ||
            strspn(snapshot->context, "0123456789.") != length) {
            length = 0U;
        }
        memcpy(digits, snapshot->context, length);
        digits[length] = '\0';
    }
    ui_set_label_text_if_changed(s_source_fm_digits, digits);
    const char *state = ui_fm_tune_is_active(&s_fm_tune) ? ui_text(DEVICE_TEXT_FM_TUNING) : "";
    if (s_fm_saved_note != DEVICE_TEXT_COUNT) {
        if ((uint32_t)(ui_tick_get_ms() - s_fm_saved_note_ms) >= UI_FM_SAVED_NOTE_MS) {
            s_fm_saved_note = DEVICE_TEXT_COUNT;
        } else if (state[0] == '\0') {
            state = ui_text(s_fm_saved_note);
        }
    }
    if (snapshot->playback_state != PLAYER_PLAYBACK_PLAYING &&
        snapshot->playback_state != PLAYER_PLAYBACK_PAUSED) {
        state = ui_radio_state_text(snapshot->playback_state);
    }
    /* Rows that keep their places whatever the station sends: the digits,
     * the name under them - the preset's or the station's own, or an empty
     * row - the radiotext, travelling when long, or an empty row, and the
     * reception marks. */
    /* A scan has left the station that was on: its name and radiotext are
     * not what is heard now, and one word stands in their place. */
    ui_set_state_line_from(snapshot, state,
                           snapshot->fm_scanning ? ui_text(DEVICE_TEXT_FM_SCANNING)
                                                 : (named ? now.heading : ""));
#if UI_SRC_FM_TEXT_ROW
    ui_scroller_set_text(&s_fm_text, snapshot->fm_scanning ? "" : radiotext);
#endif
    ui_update_fm_marks(snapshot);
}

static void ui_update_radio_status(const player_snapshot_t *snapshot)
{
    if (snapshot == NULL) return;
    ui_update_playback_marks(snapshot);
    ui_show_fm_face(ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_FM);
    if (audio_source_is_files(ui_player_state_source(&s_player_ui))) {
        ui_update_files_status(snapshot);
        return;
    }
    if (ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_BLUETOOTH) {
        ui_update_bluetooth_status(snapshot);
        return;
    }
    if (ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_FM) {
        ui_update_fm_status(snapshot);
        return;
    }
    /* Both station sources render the same way: a name on top, a track under
     * it, and one line of state. Only where the name comes from differs - the
     * catalog file for the radio, the account's list for Yandex. */
    const audio_source_t source = ui_player_state_source(&s_player_ui);
    if (source == AUDIO_SOURCE_DLNA) {
        ui_update_dlna_status(snapshot);
        return;
    }
    if (!audio_source_is_stations(source)) return;

    // While a station switch is pending confirmation, snapshot->active_item_index
    // still reflects the previous station; keep showing the one the user just
    // picked instead of flipping back to the old one for the pending window.
    size_t pending_item_index;
    const bool pending =
        ui_player_state_pending_item(&s_player_ui, &pending_item_index);
    const size_t display_item_index =
        pending ? pending_item_index : snapshot->active_item_index;

    /* The stream's own name is only about the station the snapshot describes,
     * so while a switch is pending it names the previous one. The list is the
     * only source that can answer for the station just picked. */
    const char *stream_name = pending ? "" : ui_snapshot_context(snapshot);
    const char *list_name = NULL;
    bool name_from_list = true;
    if (source == AUDIO_SOURCE_YANDEX) {
        yandex_station_t station;
        if (yandex_catalog_station_at(display_item_index, &station)) {
            list_name = station.name;
        } else if (!pending && ui_snapshot_is_shown_source(snapshot)) {
            /* The list was refreshed under the playing station and the row is
             * gone. What the chain reports is still its name. */
            list_name = snapshot->context;
        }
    } else {
        const station_catalog_entry_t *entry =
            player_control_station_at(display_item_index);
        if (entry != NULL) {
            list_name = entry->name;
            name_from_list = entry->flag != 0;
        }
    }

    ui_now_playing_t now;
    ui_now_playing_for_station(name_from_list, list_name != NULL ? list_name : "",
                               stream_name, ui_snapshot_stream_title(snapshot), &now);
    ui_note_now_playing(&now);
    /* A station the list can no longer answer for keeps the name the previous
     * pass put there rather than having it blanked; what is playing is still
     * the stream's to tell, so the rows below it go on either way. */
    if (list_name != NULL) {
        ui_scroller_set_text(&s_source_title, now.heading);
    }
    ui_scroller_set_text(&s_source_detail, now.title);

    // Playing and paused both leave the row to the performer: one needs no
    // announcement, the other has the badge. Connecting, reconnecting and
    // failure are the states worth a line.
    const bool settled = snapshot->playback_state == PLAYER_PLAYBACK_PLAYING ||
                         snapshot->playback_state == PLAYER_PLAYBACK_PAUSED;
    ui_set_state_line_from(snapshot,
                           settled ? "" : ui_radio_state_text(snapshot->playback_state),
                           now.artist);

    ui_set_stream_readings(snapshot);
}

static uint32_t ui_tick_get_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static const char *ui_feed_item_title(ui_feed_item_t item)
{
    return ui_menu_item_label((ui_menu_item_t)item, s_device_settings.language);
}

/* Both home screens carry the same items, so a switch in Settings has to reach
 * both. Called wherever settings.csv is read or written, rather than asked for
 * at draw time: the models also move the cursor off a row that has just gone
 * away, which is a change, not a query. */
static void ui_apply_source_visibility(void)
{
    // The parts first: the wiring says which are on this board.
    ui_menu_set_source_visible(&s_menu, UI_MENU_ITEM_USB_FILES, board_has_usb());
    ui_feed_model_set_source_visible(&s_feed_model, UI_MENU_ITEM_USB_FILES, board_has_usb());
    ui_menu_set_source_visible(&s_menu, UI_MENU_ITEM_SD_CARD, board_has_sd_card());
    ui_feed_model_set_source_visible(&s_feed_model, UI_MENU_ITEM_SD_CARD, board_has_sd_card());
    ui_menu_set_source_visible(&s_menu, UI_MENU_ITEM_BLUETOOTH, board_has_bluetooth());
    ui_feed_model_set_source_visible(&s_feed_model, UI_MENU_ITEM_BLUETOOTH,
                                     board_has_bluetooth());
    ui_menu_set_source_visible(&s_menu, UI_MENU_ITEM_FM_RADIO, ui_fm_tuner_answered());
    ui_feed_model_set_source_visible(&s_feed_model, UI_MENU_ITEM_FM_RADIO, ui_fm_tuner_answered());
    ui_menu_set_source_visible(&s_menu, UI_MENU_ITEM_YANDEX_MUSIC,
                               s_device_settings.yandex_music);
    ui_feed_model_set_source_visible(&s_feed_model, UI_MENU_ITEM_YANDEX_MUSIC,
                                     s_device_settings.yandex_music);
    ui_menu_set_source_visible(&s_menu, UI_MENU_ITEM_DLNA, s_device_settings.dlna);
    ui_feed_model_set_source_visible(&s_feed_model, UI_MENU_ITEM_DLNA,
                                     s_device_settings.dlna);
}

/* Whether this device has a home screen at all. Asked each time rather than
 * settled once at boot: the switches in Settings can take away the last source
 * beyond the radio, which turns a device that had a home screen into one that
 * does not, without a reboot in between. */
static bool ui_home_screen_exists(void)
{
    return ui_menu_home_screen_needed(
        ui_menu_visible_count(ui_menu_visible_mask(&s_menu)));
}

/* The minimal feed, from the same model as the classic carousel, three slots
 * on every panel. */
static void ui_update_min_feed(void)
{
    if (!ui_min_feed_active()) return;
    const ui_menu_visible_mask_t shown = ui_feed_model_visible_mask(&s_feed_model);
    ui_min_feed_input_t input = {
        .title = ui_text(DEVICE_TEXT_MIN_MENU),
        .dots = ui_menu_visible_count(shown),
        .lit = ui_feed_model_lit_dot(&s_feed_model),
    };
    for (unsigned slot = 0; slot < UI_MIN_FEED_SLOTS; ++slot) {
        const ui_feed_item_t item =
            ui_feed_model_item_in_slot(&s_feed_model, slot, UI_MIN_FEED_SLOTS);
        input.items[slot] = item;
        input.enabled[slot] =
            ui_menu_item_is_enabled((ui_menu_item_t)item, shown, s_last_wifi_connected);
        input.names[slot] = ui_feed_item_title(item);
    }
    const audio_source_t source = ui_menu_item_source((ui_menu_item_t)input.items[1]);
    if (source != AUDIO_SOURCE_NONE && source == s_min_menu_playing) {
        input.playing = ui_text(DEVICE_TEXT_MIN_PLAYING);
    }
    // What plays, whichever tile is in the middle: the performer and the song.
    char now[sizeof(s_now_playing.artist) + sizeof(s_now_playing.title) + 8];
    now[0] = '\0';
    if (s_min_menu_playing != AUDIO_SOURCE_NONE) {
        const char *song = s_now_playing.title[0] != '\0' ? s_now_playing.title
                                                          : s_now_playing.heading;
        if (s_now_playing.artist[0] != '\0' && song[0] != '\0') {
            snprintf(now, sizeof(now), "%s \u2014 %s", s_now_playing.artist, song);
        } else {
            snprintf(now, sizeof(now), "%s", song);
        }
    }
    input.now = now;
    ui_min_feed_update(&input);
}

static void ui_update_feed_screen(void)
{
    const ui_feed_item_t selected = ui_feed_model_selected(&s_feed_model);
    /* One entry per slot in view, ordered left to right, with the selected
     * item in the middle; which item goes where is ui_feed_model's. Portrait
     * drops the outer pair rather than moving it inwards: at 240 px there is
     * no room for a fourth and fifth tile that is not either off the panel or
     * on top of its neighbour. */
#if UI_FEED_SLOTS == 3
    const int centers[UI_FEED_SLOTS] = {
        UI_FEED_CENTER_X - UI_FEED_INNER_DX, UI_FEED_CENTER_X,
        UI_FEED_CENTER_X + UI_FEED_INNER_DX,
    };
    const ui_feed_icon_size_t sizes[UI_FEED_SLOTS] = {
        UI_FEED_ICON_MEDIUM, UI_FEED_ICON_LARGE, UI_FEED_ICON_MEDIUM,
    };
    const int pixels[UI_FEED_SLOTS] = {
        UI_FEED_ICON_MEDIUM_PX, UI_FEED_ICON_LARGE_PX, UI_FEED_ICON_MEDIUM_PX,
    };
    const uint32_t colors[UI_FEED_SLOTS] = {
        ui_hex(UI_ROLE_FEED_NEAR), ui_hex(UI_ROLE_ACCENT), ui_hex(UI_ROLE_FEED_NEAR),
    };
#else
    const int centers[UI_FEED_SLOTS] = {
        UI_FEED_CENTER_X - UI_FEED_OUTER_DX, UI_FEED_CENTER_X - UI_FEED_INNER_DX,
        UI_FEED_CENTER_X,
        UI_FEED_CENTER_X + UI_FEED_INNER_DX, UI_FEED_CENTER_X + UI_FEED_OUTER_DX,
    };
    const ui_feed_icon_size_t sizes[UI_FEED_SLOTS] = {
        UI_FEED_ICON_SMALL, UI_FEED_ICON_MEDIUM, UI_FEED_ICON_LARGE,
        UI_FEED_ICON_MEDIUM, UI_FEED_ICON_SMALL,
    };
    const int pixels[UI_FEED_SLOTS] = {
        UI_FEED_ICON_SMALL_PX, UI_FEED_ICON_MEDIUM_PX, UI_FEED_ICON_LARGE_PX,
        UI_FEED_ICON_MEDIUM_PX, UI_FEED_ICON_SMALL_PX,
    };
    const uint32_t colors[UI_FEED_SLOTS] = {
        ui_hex(UI_ROLE_FEED_FAR), ui_hex(UI_ROLE_FEED_NEAR), ui_hex(UI_ROLE_ACCENT),
        ui_hex(UI_ROLE_FEED_NEAR), ui_hex(UI_ROLE_FEED_FAR),
    };
#endif
    const ui_menu_visible_mask_t shown = ui_feed_model_visible_mask(&s_feed_model);
    /* The carousel wraps over what is on screen, not over the enum: with an
     * item switched off, stepping past the last one has to land on the first
     * visible one, and the dot row has to lose a dot. */
    const int visible = (int)ui_menu_visible_count(shown);
    const int position = (int)ui_feed_model_lit_dot(&s_feed_model);
    for (size_t slot = 0; slot < (size_t)UI_FEED_SLOTS; ++slot) {
        const ui_feed_item_t item =
            ui_feed_model_item_in_slot(&s_feed_model, (unsigned)slot, UI_FEED_SLOTS);
        const bool center = slot == (size_t)UI_FEED_SLOTS / 2U;
        lv_image_set_src(s_feed_icons[slot], ui_feed_icon_image(item, sizes[slot]));
        /* The tile is bigger than the icon inside it, so the object is placed
         * by its own box and the image centred within it. Everything else is
         * exactly icon-sized. */
        const int box = center ? UI_FEED_TILE : pixels[slot];
        lv_obj_set_size(s_feed_icons[slot], box, box);
        lv_obj_set_pos(s_feed_icons[slot], centers[slot] - box / 2, UI_FEED_AXIS_Y - box / 2);
        /* An A8 bitmap has no colour of its own: LVGL blends it with the
         * recolour, which is what lets one image serve every slot. */
        const bool enabled =
            ui_menu_item_is_enabled((ui_menu_item_t)item, shown, s_last_wifi_connected);
        lv_obj_set_style_image_recolor(
            s_feed_icons[slot],
            lv_color_hex(enabled ? colors[slot] : ui_hex(UI_ROLE_DISABLED)), 0);
        lv_obj_set_style_image_recolor_opa(s_feed_icons[slot], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_feed_icons[slot], center ? 2 : 0, 0);
        lv_obj_set_style_border_color(s_feed_icons[slot], ui_color(UI_ROLE_ACCENT), 0);
        lv_obj_set_style_border_opa(s_feed_icons[slot], LV_OPA_COVER, 0);
        /* Only the tile is rounded: an lv_image clips its bitmap to the widget
         * radius, and 14 px on a 24 px neighbour would round the icon itself
         * into a circle. */
        lv_obj_set_style_radius(s_feed_icons[slot], center ? 14 : 0, 0);
        lv_obj_set_style_bg_color(s_feed_icons[slot], ui_color(UI_ROLE_SELECTED), 0);
        lv_obj_set_style_bg_opa(s_feed_icons[slot], center ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    /* Re-centred here rather than at creation: the row is one dot narrower
     * when an item is switched off, and an off-centre row reads as a bug. */
    const int dots_left = UI_FEED_CENTER_X - (visible * UI_FEED_DOT_PITCH - UI_FEED_DOT) / 2;
    for (int index = 0; index < UI_FEED_ITEM_COUNT; ++index) {
        if (index >= visible) {
            lv_obj_add_flag(s_feed_dots[index], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_feed_dots[index], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_x(s_feed_dots[index], dots_left + index * UI_FEED_DOT_PITCH);
        lv_obj_set_style_bg_color(s_feed_dots[index],
                                  lv_color_hex(index == position ? ui_hex(UI_ROLE_ACCENT)
                                                                 : ui_hex(UI_ROLE_FEED_DOT)), 0);
    }
    lv_label_set_text(s_feed_title, ui_feed_item_title(selected));
    ui_update_min_feed();
}

static void ui_create_feed_screen(void)
{
    s_feed_screen = lv_obj_create(NULL);
    ui_paint(s_feed_screen, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_border_width(s_feed_screen, 0, 0);
    lv_obj_set_style_pad_all(s_feed_screen, 0, 0);
    lv_obj_set_style_text_font(s_feed_screen, UI_FONT_BODY, 0);
    ui_status_strip_create(s_feed_screen, &s_feed_strip, "jRadio");

    s_feed_title = lv_label_create(s_feed_screen);
    lv_obj_set_pos(s_feed_title, 0, UI_STRIP_H + 8);
    /* As tall as the face's line: a fixed 28 fitted the 20 px face and cut
     * the bottom off the 26 px one on the large panels (2026-11-06). */
    lv_obj_set_size(s_feed_title, TFT_WIDTH, UI_FONT_TITLE_LINE_H);
    lv_obj_set_style_text_align(s_feed_title, LV_TEXT_ALIGN_CENTER, 0);
    /* A real 20 px face, not the 14 px one scaled up.
     *
     * The scale was a workaround from before this build had a large Cyrillic
     * font, and it was the only transform in the whole interface. LVGL renders
     * a transformed object through an intermediate layer, and on this screen
     * that composite wedged lv_timer_handler() in a loop it never came out of:
     * the UI task pinned a core until the task watchdog fired, which looked
     * like the display freezing on the way back to the home screen. A drawn
     * glyph is also sharper than a stretched one. */
    lv_obj_set_style_text_font(s_feed_title, UI_FONT_TITLE, 0);
    ui_paint(s_feed_title, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    s_feed_notice = lv_label_create(s_feed_screen);
    lv_obj_set_pos(s_feed_notice, 8, UI_FEED_NOTICE_Y);
    lv_obj_set_size(s_feed_notice, TFT_WIDTH - 16, UI_FONT_BODY_LINE_H);
    lv_obj_set_style_text_align(s_feed_notice, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_feed_notice, lv_color_hex(0xFFCC80), 0);
    lv_label_set_text(s_feed_notice, "");
    for (size_t index = 0; index < (size_t)UI_FEED_SLOTS; ++index) {
        s_feed_icons[index] = lv_image_create(s_feed_screen);
        lv_obj_set_style_pad_all(s_feed_icons[index], 0, 0);
        // Centres the bitmap inside the tile, which is larger than it.
        lv_image_set_inner_align(s_feed_icons[index], LV_IMAGE_ALIGN_CENTER);
    }
    /* Centred as a group: eight dots at a pitch of 10 span 74 px, the last one
     * being a dot rather than a gap. */
    const int dots_left = UI_FEED_CENTER_X -
                          (UI_FEED_ITEM_COUNT * UI_FEED_DOT_PITCH - UI_FEED_DOT) / 2;
    for (uint8_t index = 0; index < UI_FEED_ITEM_COUNT; ++index) {
        s_feed_dots[index] = lv_obj_create(s_feed_screen);
        lv_obj_remove_style_all(s_feed_dots[index]);
        lv_obj_set_size(s_feed_dots[index], UI_FEED_DOT, UI_FEED_DOT);
        lv_obj_set_pos(s_feed_dots[index], dots_left + index * UI_FEED_DOT_PITCH,
                       UI_FEED_DOT_Y);
        lv_obj_set_style_radius(s_feed_dots[index], UI_FEED_DOT / 2, 0);
        lv_obj_set_style_bg_opa(s_feed_dots[index], LV_OPA_COVER, 0);
    }
    ui_feed_model_init(&s_feed_model, 0U);
    ui_update_feed_screen();
}

static void ui_flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    const esp_err_t err = board_display_draw_rgb565(area->x1, area->y1, area->x2 + 1, area->y2 + 1,
                                                     (const uint16_t *)pixels);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "display flush failed: %s", esp_err_to_name(err));
    }
    if (lv_display_flush_is_last(display)) board_display_present();
    lv_display_flush_ready(display);
}

/* How many menu rows the screen holds: the minimal list's rows are taller, so
 * it holds fewer, and the window and the touch have to count the same. */
static uint8_t ui_menu_rows_fit(void)
{
    return ui_min_list_active(&s_min_menu) ? (uint8_t)UI_MIN_LIST_ROWS : (uint8_t)UI_MENU_ROWS_FIT;
}

/* The minimal menu, from the same model and window as the classic one; the
 * row of the source that is playing says so. */
static void ui_update_min_menu(void)
{
    if (!ui_min_list_active(&s_min_menu)) return;
    const uint8_t selected = ui_menu_selected_index(&s_menu);
    const ui_menu_visible_mask_t shown = ui_menu_visible_mask(&s_menu);
    const uint8_t visible = ui_menu_visible_count(shown);
    ui_min_list_set_title(&s_min_menu, ui_text(DEVICE_TEXT_MIN_MENU));
    for (uint8_t row = 0; row < UI_MIN_LIST_ROWS; ++row) {
        if (s_menu_window_top + row >= visible) {
            ui_min_list_set_row(&s_min_menu, row, &(ui_min_row_t){.state = UI_MIN_ROW_HIDDEN});
            continue;
        }
        const ui_menu_item_t item =
            ui_menu_visible_item_at((uint8_t)(s_menu_window_top + row), shown);
        const bool is_selected = (uint8_t)item == selected;
        const bool enabled = ui_menu_item_is_enabled(item, shown, s_last_wifi_connected);
        const audio_source_t source = ui_menu_item_source(item);
        const bool playing = source != AUDIO_SOURCE_NONE && source == s_min_menu_playing;
        const ui_min_row_t content = {
            .state = is_selected ? (enabled ? UI_MIN_ROW_SELECTED : UI_MIN_ROW_SELECTED_DISABLED)
                                 : (enabled ? UI_MIN_ROW_NORMAL : UI_MIN_ROW_DISABLED),
            .text = ui_menu_item_label(item, s_device_settings.language),
            .note = playing ? ui_text(DEVICE_TEXT_MIN_PLAYING) : NULL,
        };
        ui_min_list_set_row(&s_min_menu, row, &content);
    }
    ui_min_list_set_scroll(&s_min_menu, ui_menu_visible_position((ui_menu_item_t)selected, shown),
                           visible);
}

/* Rows, not items: a hidden item leaves no gap, so the row a name lands on
 * depends on what is switched off above it. The model does that arithmetic. */
static void ui_update_menu_highlight(void)
{
    const uint8_t selected = ui_menu_selected_index(&s_menu);
    const ui_menu_visible_mask_t shown = ui_menu_visible_mask(&s_menu);
    const uint8_t visible = ui_menu_visible_count(shown);
    s_menu_window_top = ui_menu_window_top(
        s_menu_window_top, ui_menu_visible_position((ui_menu_item_t)selected, shown), visible,
        ui_menu_rows_fit());
    bool on_screen[UI_MENU_ITEM_COUNT] = {false};
    size_t cursor_row = UI_MENU_ITEM_COUNT;
    for (uint8_t row = 0; row < UI_MENU_ITEM_COUNT; ++row) {
        on_screen[row] = row < ui_menu_rows_fit() && s_menu_window_top + row < visible;
        if (!on_screen[row]) {
            // Hidden rather than blanked: the row tile is opaque and would
            // otherwise leave a bar of background colour below the last name.
            lv_obj_add_flag(s_menu_rows[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_menu_icons[row], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_menu_rows[row], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_menu_icons[row], LV_OBJ_FLAG_HIDDEN);
        const ui_menu_item_t item =
            ui_menu_visible_item_at((uint8_t)(s_menu_window_top + row), shown);
        const bool is_selected = (uint8_t)item == selected;
        if (is_selected) cursor_row = row;
        const bool enabled = ui_menu_item_is_enabled(item, shown, s_last_wifi_connected);
        // Raised tile plus accent text, the way the player screen marks what
        // it is playing. The arrow the old highlight needed is gone: a filled
        // row says the same thing without spending a character on it.
        ui_set_bg_color_if_changed(s_menu_rows[row], is_selected ? ui_hex(UI_ROLE_SELECTED)
                                                                 : ui_hex(UI_ROLE_GROUND));
        if (lv_obj_get_style_bg_opa(s_menu_rows[row], 0) != LV_OPA_COVER) {
            lv_obj_set_style_bg_opa(s_menu_rows[row], LV_OPA_COVER, 0);
        }
        /* The cursor still lands on it - the row is real, it just cannot be
           started right now, and the press says why. */
        ui_set_text_color_if_changed(s_menu_rows[row], !enabled      ? ui_hex(UI_ROLE_DISABLED)
                                                       : is_selected ? ui_hex(UI_ROLE_ACCENT)
                                                                     : ui_hex(UI_ROLE_SECONDARY));
        ui_set_label_text_if_changed(s_menu_rows[row],
                                     ui_menu_item_label(item, s_device_settings.language));
        const void *icon = ui_feed_icon_image((ui_feed_item_t)item, UI_FEED_ICON_SMALL);
        if (lv_image_get_src(s_menu_icons[row]) != icon) lv_image_set_src(s_menu_icons[row], icon);
        // The icon follows the text rather than staying lit: a row that is not
        // under the cursor should read as one thing, not as a bright mark with
        // dim writing next to it.
        const lv_color_t recolor = lv_color_hex(!enabled      ? ui_hex(UI_ROLE_DISABLED)
                                                : is_selected ? ui_hex(UI_ROLE_ACCENT)
                                                              : ui_hex(UI_ROLE_DIM));
        if (!lv_color_eq(lv_obj_get_style_image_recolor(s_menu_icons[row], 0), recolor)) {
            lv_obj_set_style_image_recolor(s_menu_icons[row], recolor, 0);
        }
    }
    /* The stripe is drawn whether or not the row can be started: the cursor
     * is on it either way, and the disabled colour already says the rest. */
    if (s_menu_decor.mark != NULL) {
        ui_list_decor_update(&s_menu_decor, on_screen, cursor_row, UI_MENU_ROW_X);
    }
    ui_update_min_menu();
}

static void ui_create_menu_screen(void)
{
    s_menu_screen = lv_obj_create(NULL);
    ui_paint(s_menu_screen, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_border_width(s_menu_screen, 0, 0);
    lv_obj_set_style_pad_all(s_menu_screen, 0, 0);
    // Set once here rather than on each label: text_font is inherited in LVGL,
    // so this covers every label on the screen including any added later. The
    // default font has no Cyrillic and renders it as empty boxes, which is a
    // mistake that only shows up when a label first receives Russian text.
    lv_obj_set_style_text_font(s_menu_screen, UI_FONT_MENU, 0);
    /* The rows scroll by the window in ui_update_menu_highlight(); LVGL's own
     * scrolling would only add a bar beside a list that already follows the
     * cursor. */
    lv_obj_clear_flag(s_menu_screen, LV_OBJ_FLAG_SCROLLABLE);

    ui_status_strip_create(s_menu_screen, &s_menu_strip, "jRadio");

    for (uint8_t index = 0; index < UI_MENU_ITEM_COUNT; ++index) {
        s_menu_rows[index] = lv_label_create(s_menu_screen);
        lv_label_set_text(s_menu_rows[index],
                          ui_menu_item_label((ui_menu_item_t)index, s_device_settings.language));
        lv_obj_set_pos(s_menu_rows[index], UI_MENU_ROW_X,
                       UI_MENU_ROW_Y + index * UI_MENU_ROW_PITCH);
        lv_obj_set_size(s_menu_rows[index], UI_MENU_ROW_W, UI_MENU_ROW_H);
        // Left padding, not a second object: the text starts past the icon
        // column so a long name is shortened against the right edge only.
        lv_obj_set_style_pad_left(s_menu_rows[index], UI_MENU_TEXT_PAD, 0);
        lv_obj_set_style_pad_top(s_menu_rows[index], 1, 0);
        lv_obj_set_style_radius(s_menu_rows[index], 3, 0);
        lv_label_set_long_mode(s_menu_rows[index], LV_LABEL_LONG_DOT);
    }
    /* Created after every row so they sit above the highlighted background:
     * LVGL draws children in creation order and the row tile is opaque. */
    for (uint8_t index = 0; index < UI_MENU_ITEM_COUNT; ++index) {
        s_menu_icons[index] = lv_image_create(s_menu_screen);
        lv_obj_remove_style_all(s_menu_icons[index]);
        lv_image_set_src(s_menu_icons[index],
                         ui_feed_icon_image((ui_feed_item_t)index, UI_FEED_ICON_SMALL));
        lv_obj_set_size(s_menu_icons[index], UI_FEED_ICON_SMALL_PX, UI_FEED_ICON_SMALL_PX);
        lv_obj_set_pos(s_menu_icons[index], UI_MENU_ICON_X,
                       UI_MENU_ROW_Y + index * UI_MENU_ROW_PITCH +
                           (UI_MENU_ROW_H - UI_FEED_ICON_SMALL_PX) / 2);
        lv_obj_set_style_image_recolor_opa(s_menu_icons[index], LV_OPA_COVER, 0);
    }
    ui_list_decor_create(&s_menu_decor, s_menu_screen, UI_MENU_ITEM_COUNT, UI_MENU_ROW_Y,
                         UI_MENU_ROW_PITCH, UI_MENU_ROW_H, UI_MENU_ROW_X + 6,
                         UI_MENU_ROW_W - 12);

    // Not a key hint: the only thing this line ever says is why a source
    // refused to open, and it is empty the rest of the time.
    s_menu_notice = lv_label_create(s_menu_screen);
    lv_label_set_text(s_menu_notice, "");
    lv_obj_set_style_text_font(s_menu_notice, UI_FONT_BODY, 0);
    lv_obj_set_pos(s_menu_notice, 12, TFT_HEIGHT - UI_FONT_BODY_LINE_H);
    lv_obj_set_style_text_color(s_menu_notice, lv_color_hex(UI_COLOR_NOTICE), 0);
    ui_update_menu_highlight();
}

/* Fills `text` with what the row at `list_index` should read, reports whether
 * that row is the one currently playing, and gives the mark that goes in front
 * of it - the folder glyph, the playlist glyph, or none at all. */
/* Longest row either list can produce: a full-length USB name. Station rows
 * are far shorter - a three-digit ordinal, a space and a 96-byte name. */
#define UI_LIST_ROW_TEXT_MAX (FILE_BROWSER_NAME_MAX_LEN + 8U)

static bool ui_list_row_text(size_t list_index, char *text, size_t text_size,
                             bool *active, const char **mark)
{
    *active = false;
    *mark = NULL;
    if (ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_FM) {
        // A preset is its frequency, and its name after it when it has one.
        fm_preset_t preset;
        if (!player_control_fm_preset_at(list_index, &preset)) {
            text[0] = '\0';
            return false;
        }
        player_fm_list_label(preset.khz, preset.name, text, text_size);
        *active = list_index == station_list_active_index(&s_station_list);
        return true;
    }
    if (!ui_list_shows_files() && !ui_list_shows_dlna()) {
        const station_catalog_entry_t *entry = player_control_station_at(list_index);
        /* The name alone. The index used to be part of this string and
         * travelled with it when the row scrolled, which put the number
         * halfway across the screen and then off it - the one part of the row
         * that should never move. It is a label of its own now, drawn by the
         * caller beside the box. */
        snprintf(text, text_size, "%s", entry == NULL ? "" : entry->name);
        *active = list_index == station_list_active_index(&s_station_list);
        return true;
    }
    if (s_browser_has_parent_row && list_index == 0U) {
        snprintf(text, text_size, "..");
        return true;
    }
    if (ui_list_shows_dlna()) {
        dlna_entry_t entry;
        if (!dlna_source_entry_at(list_index - ui_browser_row_offset(), &entry)) {
            text[0] = '\0';
            return false;
        }
        /* Three kinds of row, and the mark is what tells them apart before the
         * encoder is pressed. A container opens; a track plays; and a row that
         * is neither - a video, or a codec this build has no decoder for - is
         * crossed out rather than hidden, because a listing that silently drops
         * what it cannot play looks exactly like a server with missing files. */
        if (entry.kind == DLNA_ENTRY_CONTAINER) {
            *mark = LV_SYMBOL_DIRECTORY;
        } else if (!entry.playable) {
            *mark = LV_SYMBOL_CLOSE;
        }
        snprintf(text, text_size, "%s", entry.title);
        *active = list_index == station_list_active_index(&s_station_list);
        return true;
    }
    file_browser_entry_t entry;
    if (!player_control_file_entry_at(list_index - ui_browser_row_offset(), &entry)) {
        text[0] = '\0';
        return false;
    }
    /* Directories are marked rather than merely sorted first, so the row tells
     * you what the encoder click will do before you press it. The mark itself
     * is drawn by the caller, from its own label - see s_station_list_icons.
     *
     * A playlist gets a mark of its own rather than the folder's. Both open
     * something, so both are marked, but a playlist is not a place on the
     * drive: it names tracks from anywhere on it, and the folder glyph would
     * promise a folder that is not there. */
    if (entry.kind == FILE_BROWSER_ENTRY_DIRECTORY) {
        *mark = LV_SYMBOL_DIRECTORY;
    } else if (entry.kind == FILE_BROWSER_ENTRY_PLAYLIST) {
        *mark = LV_SYMBOL_LIST;
    }
    // Inside a playlist the name is the path the file wrote; the row has room
    // for the track, not for the folders above it. A .cue row is named by
    // the sheet - its rows all share the one file's name.
    file_storage_entry_label(list_index - ui_browser_row_offset(), &entry, text, text_size);
    *active = list_index == station_list_active_index(&s_station_list);
    return true;
}

/* Last element of a path, for the strip's left slot.
 *
 * The slot is 116 px, so "/usb0/Music/Jazz" would arrive ellipsised from the
 * right - cutting off exactly the part that says where you are. The folder's
 * own name is both shorter and the more useful half. */
static const char *ui_path_leaf(const char *path)
{
    const char *fallback = ui_source_short_name(ui_player_state_source(&s_player_ui));
    if (path == NULL || path[0] == '\0') return fallback;
    const char *slash = strrchr(path, '/');
    const char *leaf = slash != NULL ? slash + 1 : path;
    // The mount point itself is not a folder anyone named; say what it is.
    return file_browser_path_is_root(path) || leaf[0] == '\0' ? fallback : leaf;
}

/* Whether the bar at the foot of the list is currently sweeping rather than
 * showing a position. Kept because the two are different bar modes, and
 * setting the mode on every pass would restart the widget's own bookkeeping
 * ten times a second. */
static bool s_list_progress_busy;

/* The line under the list is the position in it - and, while the device is
 * waiting on a server, the one thing on the screen that says it has not hung.
 *
 * That slot rather than a new widget, and a moving segment rather than a word:
 * it is where the player screen keeps the buffer, so it is where the eye
 * already goes to ask whether anything is happening, and a container being
 * opened has no percentage to show - there is no denominator, only a request
 * outstanding. */
static void ui_update_list_progress(void)
{
    if (s_station_list_progress == NULL) return;

    /* Searching for a server is a wait like any other, and the one the user
     * meets first. It is not a browse, so nothing posts it through
     * ui_note_browse_started() - the source is opening, not a row - and the
     * bar has to ask the source directly. */
    if (s_browse_waiting || (ui_list_shows_dlna() && dlna_source_is_searching())) {
        /* Shown even with no rows: opening the source itself is a wait, and
         * that is exactly the moment the list is empty. */
        lv_obj_clear_flag(s_station_list_progress, LV_OBJ_FLAG_HIDDEN);
        if (!s_list_progress_busy) {
            lv_bar_set_mode(s_station_list_progress, LV_BAR_MODE_RANGE);
            s_list_progress_busy = true;
        }
        const ui_busy_bar_span_t span =
            ui_busy_bar_span(ui_tick_get_ms(), s_browse_waiting_started_ms);
        lv_bar_set_start_value(s_station_list_progress, span.start, LV_ANIM_OFF);
        lv_bar_set_value(s_station_list_progress, span.end, LV_ANIM_OFF);
        return;
    }

    if (s_list_progress_busy) {
        lv_bar_set_mode(s_station_list_progress, LV_BAR_MODE_NORMAL);
        lv_bar_set_start_value(s_station_list_progress, 0, LV_ANIM_OFF);
        s_list_progress_busy = false;
    }
    // Hidden when there is nothing to scroll through at all - on the "no
    // drive" screen a full bar under an empty list would be nonsense.
    if (s_station_list.count == 0U) {
        lv_obj_add_flag(s_station_list_progress, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(s_station_list_progress, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(s_station_list_progress,
                         station_list_progress_percent(&s_station_list), LV_ANIM_OFF);
    }
}

// After the rows and their marks, so it is drawn over them.
static void ui_list_bar_create(ui_list_bar_t *bar, lv_obj_t *parent)
{
    if (!board_has_touch()) return;
    bar->track = lv_obj_create(parent);
    lv_obj_remove_style_all(bar->track);
    lv_obj_remove_flag(bar->track, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(bar->track, UI_LIST_BAR_X, UI_LIST_ROW_Y);
    lv_obj_set_size(bar->track, UI_LIST_BAR_W, UI_LIST_BAR_H);
    lv_obj_set_style_radius(bar->track, UI_LIST_BAR_W / 2, 0);
    ui_paint(bar->track, UI_PAINT_BG, UI_ROLE_TRACK, 0);
    lv_obj_set_style_bg_opa(bar->track, LV_OPA_COVER, 0);
    lv_obj_add_flag(bar->track, LV_OBJ_FLAG_HIDDEN);
    bar->thumb = lv_obj_create(bar->track);
    lv_obj_remove_style_all(bar->thumb);
    lv_obj_remove_flag(bar->thumb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(bar->thumb, UI_LIST_BAR_W);
    lv_obj_set_style_radius(bar->thumb, UI_LIST_BAR_W / 2, 0);
    ui_paint(bar->thumb, UI_PAINT_BG, UI_ROLE_ACCENT, 0);
    lv_obj_set_style_bg_opa(bar->thumb, LV_OPA_COVER, 0);
}

static void ui_list_bar_hide(ui_list_bar_t *bar)
{
    if (bar->track != NULL && !lv_obj_has_flag(bar->track, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(bar->track, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ui_list_bar_update(ui_list_bar_t *bar, const station_list_state_t *list)
{
    if (bar->track == NULL) return;
    const int count = (int)list->count;
    const int rows = (int)UI_STATION_LIST_MAX_ROWS;
    if (count <= rows) {
        ui_list_bar_hide(bar);
        return;
    }
    // The cursor, not the window: the window keeps the cursor mid-screen and
    // stops moving near either end, where the cursor still has rows to go.
    const int thumb = LV_MAX(UI_LIST_BAR_H * rows / count, UI_LIST_BAR_THUMB_MIN_H);
    const int index = (int)LV_MIN(list->selected_index, (size_t)(count - 1));
    lv_obj_set_height(bar->thumb, thumb);
    lv_obj_set_y(bar->thumb, (UI_LIST_BAR_H - thumb) * index / (count - 1));
    lv_obj_remove_flag(bar->track, LV_OBJ_FLAG_HIDDEN);
}

/* How many rows the station list shows: the minimal list's are taller. The
 * window, the touch and the drawing all have to count the same. */
static size_t ui_station_rows(void)
{
    return ui_min_list_active(&s_min_stations) ? (size_t)UI_MIN_LIST_ROWS
                                               : (size_t)UI_STATION_LIST_MAX_ROWS;
}

/* The minimal station list, from the same rows the classic one is drawn from:
 * a station's number, a folder's mark, the playing row's dot. */
static void ui_update_min_stations(int window_top, size_t cursor_row)
{
    if (!ui_min_list_active(&s_min_stations)) return;
    const int count = (int)s_station_list.count;
    const bool numbered = !ui_list_shows_files() && !ui_list_shows_dlna();

    /* The source in the style's capitals, then what the classic heading says
     * about where in it the list is - the folder, the server's container -
     * or, for a numbered list, how long it is. */
    /* What the classic screen says in place of a list - no drive, no server -
     * takes the rows' place here too, under the source it is about. */
    const char *notice = lv_label_get_text(s_station_list_notice);
    const bool noticed = notice != NULL && notice[0] != '\0';
    ui_min_list_set_message(&s_min_stations, noticed ? notice : NULL);
    char title[96];
    ui_min_source_label(title, sizeof(title),
                        s_files_unavailable ? s_files_unavailable_source
                                            : ui_player_state_source(&s_player_ui),
                        NULL, UI_MIN_SOURCE_SHORT, s_device_settings.language);
    const size_t used = strlen(title);
    if (noticed || s_files_unavailable) {
        // The source alone: a count or a folder of nothing says nothing.
    } else if (numbered) {
        snprintf(title + used, sizeof(title) - used, "  ·  %u", (unsigned)count);
    } else {
        const char *heading = lv_label_get_text(s_station_list_title);
        if (heading != NULL && heading[0] != '\0' && strcmp(heading, "DLNA") != 0) {
            snprintf(title + used, sizeof(title) - used, "  ·  %s", heading);
        }
    }
    ui_min_list_set_title(&s_min_stations, title);

    for (size_t row = 0; row < UI_MIN_LIST_ROWS; ++row) {
        const int entry_index = window_top + (int)row;
        if (entry_index < 0 || entry_index >= count) {
            ui_min_list_set_row(&s_min_stations, row,
                                &(ui_min_row_t){.state = UI_MIN_ROW_HIDDEN});
            continue;
        }
        char text[UI_LIST_ROW_TEXT_MAX];
        bool active = false;
        const char *mark = NULL;
        (void)ui_list_row_text((size_t)entry_index, text, sizeof(text), &active, &mark);
        char number[12];
        snprintf(number, sizeof(number), "%02u", (unsigned)(entry_index + 1));
        const ui_min_row_t content = {
            .state = row == cursor_row ? UI_MIN_ROW_SELECTED : UI_MIN_ROW_NORMAL,
            .text = text,
            .number = numbered ? number : NULL,
            .mark = numbered ? NULL : mark,
            .dot = active,
        };
        ui_min_list_set_row(&s_min_stations, row, &content);
    }
    ui_min_list_set_scroll(&s_min_stations, s_station_list.selected_index, (size_t)count);
}

static void ui_update_station_list(void)
{
    size_t cursor_row = 0U;
    const int count = (int)s_station_list.count;
    const int window_top = station_list_window_top(&s_station_list, ui_station_rows(),
                                                   &cursor_row);
    bool shown[UI_STATION_LIST_MAX_ROWS] = {false};
    for (size_t row = 0; row < UI_STATION_LIST_MAX_ROWS; ++row) {
        const int entry_index = window_top + (int)row;
        shown[row] = entry_index >= 0 && entry_index < count;
        if (!shown[row]) {
            // Padding: the cursor stays on the middle row, so the rows beyond
            // either end of the catalogue are simply blank.
            lv_obj_add_flag(s_station_list_rows[row].box, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_station_list_icons[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_station_list_numbers[row], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_station_list_rows[row].box, LV_OBJ_FLAG_HIDDEN);
        char text[UI_LIST_ROW_TEXT_MAX];
        bool active = false;
        const char *mark = NULL;
        (void)ui_list_row_text((size_t)entry_index, text, sizeof(text), &active, &mark);
        // The name starts after the mark on a row that has one and at the edge
        // everywhere else, so the two never overlap and a file's name is not
        // indented for a mark it does not have.
        const bool marked = mark != NULL;
        if (marked) {
            ui_set_label_text_if_changed(s_station_list_icons[row], mark);
            lv_obj_clear_flag(s_station_list_icons[row], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_station_list_icons[row], LV_OBJ_FLAG_HIDDEN);
        }
        /* Stations are numbered, files are not: a browser row can be ".." or a
         * directory, and neither is an nth of anything. A station row is never
         * marked, so the number and the folder mark never share a row and the
         * two indents never add up. */
        const bool numbered = !ui_list_shows_files() && !ui_list_shows_dlna();
        if (numbered) {
            /* Two digits for any catalogue this list can scroll, and room for
             * what an unsigned can actually print - the compiler checks the
             * latter and does not know about the former. */
            char number[12];
            snprintf(number, sizeof(number), "%02u", (unsigned)(entry_index + 1));
            ui_set_label_text_if_changed(s_station_list_numbers[row], number);
            lv_obj_clear_flag(s_station_list_numbers[row], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_station_list_numbers[row], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_set_style_pad_left(s_station_list_rows[row].box,
                                  numbered ? 8 + UI_LIST_NUMBER_W
                                  : marked ? 8 + UI_LIST_ICON_W
                                           : 8,
                                  0);
        const bool selected = row == cursor_row;
        lv_obj_set_style_bg_color(s_station_list_rows[row].box,
                                  lv_color_hex(selected ? ui_hex(UI_ROLE_SELECTED)
                                                        : ui_hex(UI_ROLE_GROUND)), 0);
        lv_obj_set_style_bg_opa(s_station_list_rows[row].box, LV_OPA_COVER, 0);
        /* Three states, and each one is a brightness rather than a shape. The
         * cursor takes the accent, the row that is playing is the brightest of
         * the rest, everything else stays muted.
         *
         * The playing row used to be ringed with an outline instead. Two marks
         * of different kinds competed for the same glance - a rectangle and a
         * lit row - and the rectangle was the one that had to be decoded. */
        const uint32_t row_colour = selected ? ui_hex(UI_ROLE_ACCENT)
                                    : active ? ui_hex(UI_ROLE_TEXT)
                                             : ui_hex(UI_ROLE_SECONDARY);
        lv_obj_set_style_text_color(s_station_list_rows[row].box, lv_color_hex(row_colour), 0);
        // The index takes the row's colour: it is part of the row, not a
        // fixture beside it, and a number that stayed muted under the cursor
        // would read as a different row from the name next to it.
        lv_obj_set_style_text_color(s_station_list_numbers[row], lv_color_hex(row_colour), 0);
        // And the patch it sits on takes the row's background, or the column
        // would stay dark under a lit row.
        lv_obj_set_style_bg_color(s_station_list_numbers[row],
                                  lv_color_hex(selected ? ui_hex(UI_ROLE_SELECTED) : ui_hex(UI_ROLE_GROUND)), 0);
        // Only the row under the cursor scrolls: a screen of six marquees at
        // once is unreadable, and the row being pointed at is the one whose
        // full name the user is actually after. The others keep the ellipsis.
        //
        // Set before the text: both restart the animation, and doing it in
        // this order means a row that was already scrolling the same text
        // carries on rather than jumping back to the start.
        ui_scroller_set_scrolling(&s_station_list_rows[row], selected);
        ui_scroller_set_text(&s_station_list_rows[row], text);
    }
    ui_list_decor_update(&s_station_list_decor, shown, cursor_row, UI_CONTENT_X);
    ui_update_list_progress();
    ui_list_bar_update(&s_station_list_bar, &s_station_list);
    ui_update_min_stations(window_top, cursor_row);
}

/* Whether there is a player screen worth returning to. The idle timers on the
 * list screens exist to put it back; with nothing playing there is nothing
 * behind them, so browsing is allowed to take as long as the user wants. */
static bool ui_playback_running(const player_snapshot_t *snapshot)
{
    return snapshot->playback_state == PLAYER_PLAYBACK_PLAYING ||
           snapshot->playback_state == PLAYER_PLAYBACK_PAUSED ||
           snapshot->playback_state == PLAYER_PLAYBACK_CONNECTING ||
           snapshot->playback_state == PLAYER_PLAYBACK_RECONNECTING;
}

/* Repaints whichever home screen is on show, and nothing when neither is.
 *
 * The active screen decides, not the setting: the setting says which one this
 * device uses, while what has to be redrawn is what the panel is displaying
 * right now - and most of the time that is the player or a list, where these
 * two have nothing to say. */
static void ui_refresh_home_screen(void)
{
    lv_obj_t *active = lv_screen_active();
    if (active == s_feed_screen && s_feed_screen != NULL) {
        ui_update_feed_screen();
    } else if (active == s_menu_screen && s_menu_screen != NULL) {
        ui_update_menu_highlight();
    }
}

static void ui_load_menu_screen(void);
/* Defined with the rest of the player plumbing, further down; the Yandex
 * screen needs them before that - to post its commands, to open the list the
 * active source owns, and to put back the screen it was opened over. */
static bool ui_submit_player_command(const player_command_t *command);
static void ui_show_station_list(void);
static void ui_render_player_state(void);

/* Defined below, beside the overlay's own helpers rather than up here among
 * the screen's. */
static void ui_create_about_overlay(void);

static void ui_create_settings_screen(void)
{
    s_settings_screen = lv_obj_create(NULL);
    ui_paint(s_settings_screen, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_border_width(s_settings_screen, 0, 0);
    lv_obj_set_style_pad_all(s_settings_screen, 0, 0);
    // Set once here rather than on each label: text_font is inherited in LVGL,
    // so this covers every label on the screen including any added later. The
    // default font has no Cyrillic and renders it as empty boxes, which is a
    // mistake that only shows up when a label first receives Russian text.
    lv_obj_set_style_text_font(s_settings_screen, UI_FONT_BODY, 0);

    lv_obj_t *title = lv_label_create(s_settings_screen);
    /* Kept, because this screen is built once at startup and the language is
     * changed from a row on it: written only here, the heading stayed in
     * whatever language the device booted in. */
    s_settings_title = title;
    lv_label_set_text(title, ui_text(DEVICE_TEXT_SETTINGS));
    lv_obj_set_pos(title, 12, 8);
    // Matches the group headings under it: a heading smaller than the rows it
    // introduces reads as a mistake.
    lv_obj_set_style_text_font(title, UI_FONT_TITLE, 0);
    ui_paint(title, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);

    for (size_t row = 0; row < UI_SETTINGS_MAX_ROWS; ++row) {
        s_settings_rows[row] = lv_label_create(s_settings_screen);
        lv_obj_set_pos(s_settings_rows[row], 10, UI_SET_ROW_Y + (int)row * UI_SET_ROW_PITCH);
        lv_obj_set_width(s_settings_rows[row], UI_SET_ROW_RIGHT - UI_CONTENT_X);
        lv_obj_set_height(s_settings_rows[row], UI_SET_ROW_H);
        lv_obj_set_style_pad_left(s_settings_rows[row], 6, 0);
        lv_obj_set_style_pad_top(s_settings_rows[row], 2, 0);
        lv_label_set_long_mode(s_settings_rows[row], LV_LABEL_LONG_DOT);
        ui_paint(s_settings_rows[row], UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
        lv_obj_set_style_bg_opa(s_settings_rows[row], LV_OPA_COVER, 0);
        ui_paint(s_settings_rows[row], UI_PAINT_BG, UI_ROLE_GROUND, 0);
        lv_label_set_text(s_settings_rows[row], "");
    }
    for (size_t row = 0; row < UI_SETTINGS_MAX_ROWS; ++row) {
        s_settings_group_marks[row] = lv_label_create(s_settings_screen);
        lv_obj_set_style_text_font(s_settings_group_marks[row], UI_SET_GROUP_MARK_FONT, 0);
        const lv_font_t *mark_font = UI_SET_GROUP_MARK_FONT;
        lv_obj_set_pos(s_settings_group_marks[row], UI_SET_ROW_RIGHT - UI_SET_GROUP_MARK_PX - 6,
                       UI_SET_ROW_Y + (int)row * UI_SET_ROW_PITCH +
                           (UI_SET_ROW_H - (int)lv_font_get_line_height(mark_font)) / 2);
        lv_label_set_text(s_settings_group_marks[row], "");
        lv_obj_add_flag(s_settings_group_marks[row], LV_OBJ_FLAG_HIDDEN);
    }
    /* The rows are a pixel apart, so the line is that pixel - lighter than
     * the field tiles on either side of it. Before the overlays below, which
     * have to cover it. */
    ui_list_decor_create(&s_settings_decor, s_settings_screen, UI_SETTINGS_MAX_ROWS,
                         UI_SET_ROW_Y, UI_SET_ROW_PITCH, UI_SET_ROW_H, UI_CONTENT_X + 6,
                         UI_SET_ROW_RIGHT - UI_CONTENT_X - 12);
    /* In the right margin, clear of the rows: the text column ends at 300 and
     * a row with a switch starts at 58, so nothing here overlaps either. */
    /* The icon face, explicitly, because what these two carry is LV_SYMBOL_UP
     * and LV_SYMBOL_DOWN. Without it they inherit the screen's body face,
     * which is the generated Cyrillic one: it holds no symbol block and has no
     * fallback, so LVGL walks the chain to NULL and draws its placeholder box
     * (LV_USE_FONT_PLACEHOLDER is on). Two hollow rectangles where the arrows
     * should be, on every panel, for as long as this screen has existed. */
    /* Level with the first row and with the last, rather than fifteen pixels
     * above the list and a whole pitch below it. There is no room outside the
     * rows for a glyph this size: ten pixels separate the strip from the first
     * row, and the notice line and the address band take everything under the
     * last one - so the arrow that was meant to sit above the list was landing
     * inside the status strip, and the one below it was being cut in half by
     * the band. The right margin they stand in is theirs either way, which is
     * what the rows with switches already stop short for. */
    s_settings_more_above = lv_label_create(s_settings_screen);
    lv_obj_set_pos(s_settings_more_above, UI_SET_CHEVRON_X, UI_SET_ROW_Y);
    lv_obj_set_style_text_font(s_settings_more_above, UI_FONT_ICON, 0);
    ui_paint(s_settings_more_above, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_settings_more_above, "");

    s_settings_more_below = lv_label_create(s_settings_screen);
    lv_obj_set_pos(s_settings_more_below, UI_SET_CHEVRON_X,
                   UI_SET_ROW_Y + (int)(UI_SETTINGS_MAX_ROWS - 1U) * UI_SET_ROW_PITCH);
    lv_obj_set_style_text_font(s_settings_more_below, UI_FONT_ICON, 0);
    ui_paint(s_settings_more_below, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_settings_more_below, "");

    for (size_t index = 0; index < UI_SETTINGS_SWITCH_COUNT; ++index) {
        s_settings_switches[index] = lv_switch_create(s_settings_screen);
        lv_obj_set_size(s_settings_switches[index], 42, 20);
        lv_obj_set_style_bg_color(s_settings_switches[index], lv_color_hex(0x546E7A), LV_PART_MAIN);
        // On is the accent, the same colour the selected icon and the playing
        // row use. The teal it replaced was the only colour on the device that
        // meant nothing anywhere else.
        ui_paint(s_settings_switches[index], UI_PAINT_BG, UI_ROLE_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(s_settings_switches[index], lv_color_hex(0xECEFF1), LV_PART_KNOB);
        ui_paint(s_settings_switches[index], UI_PAINT_BG, UI_ROLE_TEXT, LV_PART_KNOB | LV_STATE_CHECKED);
        lv_obj_add_flag(s_settings_switches[index], LV_OBJ_FLAG_HIDDEN);
    }
    s_settings_notice = lv_label_create(s_settings_screen);
    /* Its own height above the band, rather than the 24 that was that height
     * on the first panel: the line is one of the body face, and the body face
     * is the shape's now. */
    lv_obj_set_pos(s_settings_notice, 10, UI_SET_BAND_Y - UI_SET_NOTICE_H);
    // Stops short of the chevron column, which shares this line.
    lv_obj_set_width(s_settings_notice, TFT_WIDTH - 34);
    lv_label_set_long_mode(s_settings_notice, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_color(s_settings_notice, lv_color_hex(0xFFCC80), 0);
    lv_obj_set_style_bg_opa(s_settings_notice, LV_OPA_COVER, 0);
    ui_paint(s_settings_notice, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_label_set_text(s_settings_notice, "");

    /* Its own band rather than another row: the address is not a setting, and
     * a row would scroll with the groups and could be covered by the notice. */
    s_settings_web_band = lv_obj_create(s_settings_screen);
    lv_obj_remove_style_all(s_settings_web_band);
    lv_obj_set_pos(s_settings_web_band, 0, UI_SET_BAND_Y);
    lv_obj_set_size(s_settings_web_band, TFT_WIDTH, UI_SET_BAND_H);
    ui_paint(s_settings_web_band, UI_PAINT_BG, UI_ROLE_STRIP, 0);
    lv_obj_set_style_bg_opa(s_settings_web_band, LV_OPA_COVER, 0);

    /* The "web" tag that used to sit here is gone: the address starts with
     * http:// and says what it is, and the room it took is what the right-hand
     * half of the band needs to say the click leads somewhere. */
    s_settings_web_address = lv_label_create(s_settings_web_band);
    lv_obj_set_pos(s_settings_web_address, UI_SET_BAND_PAD, (UI_SET_BAND_H - 19) / 2);
    /* One line high: a long name ends in dots instead of wrapping into a
     * second line the band cuts through. */
    lv_obj_set_size(s_settings_web_address, UI_SET_BAND_ADDRESS_W, UI_FONT_BODY_LINE_H);
    lv_label_set_long_mode(s_settings_web_address, LV_LABEL_LONG_DOT);
    ui_paint(s_settings_web_address, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(s_settings_web_address, "");

    s_settings_web_hint = lv_label_create(s_settings_web_band);
    lv_obj_align(s_settings_web_hint, LV_ALIGN_RIGHT_MID, -UI_SET_BAND_PAD, 0);
    ui_paint(s_settings_web_hint, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_settings_web_hint, "");

    /* A cover over this screen rather than a screen of its own: the code is a
     * detail of the band, and the settings loop already runs - a second screen
     * would mean a second copy of everything that keeps it up to date. */
    s_qr_overlay = lv_obj_create(s_settings_screen);
    lv_obj_remove_style_all(s_qr_overlay);
    lv_obj_set_pos(s_qr_overlay, 0, 0);
    lv_obj_set_size(s_qr_overlay, TFT_WIDTH, TFT_HEIGHT);
    ui_paint(s_qr_overlay, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_bg_opa(s_qr_overlay, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_qr_overlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *card = lv_obj_create(s_qr_overlay);
    lv_obj_remove_style_all(card);
    lv_obj_set_pos(card, UI_QR_CARD_X, UI_QR_CARD_Y);
    lv_obj_set_size(card, UI_QR_CARD, UI_QR_CARD);
    lv_obj_set_style_bg_color(card, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 4, 0);

    s_qr_code = lv_qrcode_create(card);
    lv_qrcode_set_size(s_qr_code, UI_QR_SIZE);
    lv_qrcode_set_dark_color(s_qr_code, lv_color_black());
    lv_qrcode_set_light_color(s_qr_code, lv_color_white());
    lv_obj_set_pos(s_qr_code, (UI_QR_CARD - UI_QR_SIZE) / 2, (UI_QR_CARD - UI_QR_SIZE) / 2);

    /* Under the card on most panels, in the column beside it on the short
     * one - where an address is wider than the column and wraps rather than
     * being dotted, because a dotted address is no address at all. */
    s_qr_caption = lv_label_create(s_qr_overlay);
    lv_obj_set_pos(s_qr_caption, UI_QR_CAPTION_X, UI_QR_CAPTION_Y);
    lv_obj_set_width(s_qr_caption, UI_QR_CAPTION_W);
    lv_obj_set_style_text_align(s_qr_caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_qr_caption, UI_QR_TEXT_BESIDE ? LV_LABEL_LONG_WRAP
                                                           : LV_LABEL_LONG_DOT);
    ui_paint(s_qr_caption, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(s_qr_caption, "");

    s_qr_back = lv_label_create(s_qr_overlay);
    lv_obj_set_pos(s_qr_back, UI_QR_CAPTION_X, UI_QR_BACK_Y);
    lv_obj_set_width(s_qr_back, UI_QR_CAPTION_W);
    lv_obj_set_style_text_align(s_qr_back, LV_TEXT_ALIGN_CENTER, 0);
    ui_paint(s_qr_back, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_qr_back, "");

    ui_create_about_overlay();
}

/* The About overlay: what the device is, and who to write to about it.
 *
 * Built once with the screen rather than on demand. LVGL's heap is 192 KB in
 * PSRAM since the pool moved there, and seven labels are nothing against it -
 * building and tearing down on every press would trade that for a chance of
 * failing at the moment somebody asked, and a failed lv_obj_create is a hang
 * in the refresh rather than an error anybody sees. */
static void ui_create_about_overlay(void)
{
    s_about_overlay = lv_obj_create(s_settings_screen);
    lv_obj_remove_style_all(s_about_overlay);
    lv_obj_set_pos(s_about_overlay, 0, 0);
    lv_obj_set_size(s_about_overlay, TFT_WIDTH, TFT_HEIGHT);
    ui_paint(s_about_overlay, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_bg_opa(s_about_overlay, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_about_overlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *title = lv_label_create(s_about_overlay);
    lv_obj_set_pos(title, UI_CONTENT_X, UI_ABOUT_TITLE_Y);
    lv_obj_set_width(title, UI_CONTENT_W);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, UI_FONT_TITLE, 0);
    ui_paint(title, UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);
    /* Not translated, and not "О устройстве": it is the name of the thing. */
    lv_label_set_text(title, "jRadio");

    for (size_t row = 0U; row < UI_ABOUT_ROWS; ++row) {
        s_about_rows[row] = lv_label_create(s_about_overlay);
        lv_obj_set_pos(s_about_rows[row], UI_CONTENT_X,
                       UI_ABOUT_ROW_Y + (int)row * UI_ABOUT_ROW_PITCH);
        lv_obj_set_width(s_about_rows[row], UI_CONTENT_W);
        /* One line each, dotted rather than wrapped: a version that did not
         * fit would otherwise push every row below it down. */
        lv_obj_set_height(s_about_rows[row], UI_SRC_LINE_H);
        lv_label_set_long_mode(s_about_rows[row], LV_LABEL_LONG_DOT);
        ui_paint(s_about_rows[row], UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
        lv_label_set_text(s_about_rows[row], "");
    }
    /* The last row is the notice, which is the only one that is ever a
     * problem - so it is the only one that is not the ordinary text colour. */
    ui_paint(s_about_rows[UI_ABOUT_ROWS - 1U], UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);

    s_about_author = lv_label_create(s_about_overlay);
    lv_obj_set_pos(s_about_author, UI_CONTENT_X, UI_ABOUT_AUTHOR_Y);
    lv_obj_set_width(s_about_author, UI_CONTENT_W);
    lv_obj_set_style_text_align(s_about_author, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_about_author, LV_LABEL_LONG_DOT);
    ui_paint(s_about_author, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    lv_label_set_text(s_about_author, VERSION_INFO_AUTHOR);

    lv_obj_t *hint = lv_label_create(s_about_overlay);
    lv_obj_set_pos(hint, UI_CONTENT_X, UI_ABOUT_HINT_Y);
    lv_obj_set_width(hint, UI_CONTENT_W);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    ui_paint(hint, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    /* Filled when the screen opens, because the language can change between
     * the overlay being built and anybody looking at it. */
    lv_label_set_text(hint, "");
    s_about_hint = hint;
}

/* About in the minimal style: the same labels in the style's faces, the
 * name white rather than in the accent, which is kept for the notice row. */
static void ui_about_paint_minimal(void)
{
    lv_obj_set_style_bg_color(s_about_overlay, lv_color_hex(UI_MIN_COLOR_GROUND), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(s_about_overlay, 0),
                                lv_color_hex(UI_MIN_COLOR_TEXT), 0);
    for (size_t row = 0U; row < UI_ABOUT_ROWS; ++row) {
        lv_obj_set_style_text_color(s_about_rows[row],
                                    lv_color_hex(row + 1U == UI_ABOUT_ROWS
                                                     ? UI_MIN_COLOR_ACCENT
                                                     : UI_MIN_COLOR_ROW_TEXT),
                                    0);
    }
    lv_obj_set_style_text_color(s_about_author, lv_color_hex(UI_MIN_COLOR_CAPTION), 0);
    lv_obj_set_style_text_color(s_about_hint, lv_color_hex(UI_MIN_COLOR_LEAD), 0);
}

static void ui_about_restyle_minimal(void)
{
    lv_obj_t *title = lv_obj_get_child(s_about_overlay, 0);
    lv_obj_set_style_text_font(title, UI_MIN_FONT_EMPH, 0);
    lv_obj_set_style_text_letter_space(title, 2, 0);
    for (size_t row = 0U; row < UI_ABOUT_ROWS; ++row) {
        lv_obj_set_style_text_font(s_about_rows[row], UI_MIN_FONT_BODY, 0);
        lv_obj_set_height(s_about_rows[row], UI_MIN_BODY_LINE_H);
    }
    lv_obj_set_style_text_font(s_about_author, UI_MIN_FONT_SMALL, 0);
    lv_obj_set_style_text_font(s_about_hint, UI_MIN_FONT_CAPTION, 0);
    ui_about_paint_minimal();
}

static const char *ui_settings_group_text(ui_settings_group_t group)
{
    switch (group) {
    case UI_SETTINGS_GROUP_LANGUAGE: return ui_text(DEVICE_TEXT_GROUP_LANGUAGE);
    case UI_SETTINGS_GROUP_GENERAL: return ui_text(DEVICE_TEXT_GROUP_GENERAL);
    case UI_SETTINGS_GROUP_SOUND: return ui_text(DEVICE_TEXT_GROUP_SOUND);
    case UI_SETTINGS_GROUP_DISPLAY: return ui_text(DEVICE_TEXT_GROUP_DISPLAY);
    default: return "";
    }
}

/* One row: "  Label: value". The two halves are looked up separately because
 * a value is a word in its own right - "Feed", "Graph" - and several rows
 * share one. */
static void ui_settings_field(char *text, size_t text_size, device_text_id_t label,
                              device_text_id_t value)
{
    snprintf(text, text_size, "  %s: %s", ui_text(label), ui_text(value));
}

static void ui_settings_switch_field(char *text, size_t text_size, device_text_id_t label,
                                     bool on)
{
    ui_settings_field(text, text_size, label, on ? DEVICE_TEXT_ON : DEVICE_TEXT_OFF);
}

static void ui_settings_row_text(const ui_settings_row_t *row, char *text, size_t text_size)
{
    if (row->kind == UI_SETTINGS_ROW_GROUP) {
        snprintf(text, text_size, "%s", ui_settings_group_text(row->group));
        return;
    }
    switch (row->id) {
    case UI_SETTINGS_ROW_LANGUAGE_FIELD:
        /* The value names itself in its own language whichever is in force, so
         * that somebody who cannot read the current setting can still find the
         * way back out of it. */
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_LANGUAGE,
                          s_device_settings.language == DEVICE_LANGUAGE_EN
                              ? DEVICE_TEXT_LANGUAGE_ENGLISH
                              : DEVICE_TEXT_LANGUAGE_RUSSIAN);
        break;
    case UI_SETTINGS_ROW_HOME_SCREEN_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_HOME_SCREEN,
                          s_device_settings.home_screen == DEVICE_HOME_SCREEN_FEED
                              ? DEVICE_TEXT_HOME_SCREEN_FEED
                              : DEVICE_TEXT_HOME_SCREEN_LIST);
        break;
    case UI_SETTINGS_ROW_SCROLL_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_SCROLL,
                          s_device_settings.scroll == DEVICE_SCROLL_LEFT
                              ? DEVICE_TEXT_SCROLL_LEFT
                              : DEVICE_TEXT_SCROLL_BOUNCE);
        break;
    case UI_SETTINGS_ROW_BUFFER_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_BUFFER_VIEW,
                          s_device_settings.buffer_view == DEVICE_BUFFER_VIEW_GRAPH
                              ? DEVICE_TEXT_BUFFER_VIEW_GRAPH
                              : DEVICE_TEXT_BUFFER_VIEW_TEXT);
        break;
    case UI_SETTINGS_ROW_AUTOPLAY_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_AUTOPLAY,
                                 s_device_settings.autoplay);
        break;
    case UI_SETTINGS_ROW_FILES_END_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_FILES_END,
                          s_device_settings.files_end == DEVICE_FILES_END_REPEAT
                              ? DEVICE_TEXT_FILES_END_REPEAT
                          : s_device_settings.files_end == DEVICE_FILES_END_NEXT_FOLDER
                              ? DEVICE_TEXT_FILES_END_NEXT_FOLDER
                              : DEVICE_TEXT_FILES_END_STOP);
        break;
    case UI_SETTINGS_ROW_WEATHER_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_WEATHER,
                                 s_device_settings.weather_provider != DEVICE_WEATHER_OFF);
        break;
    case UI_SETTINGS_ROW_YANDEX_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_YANDEX,
                                 s_device_settings.yandex_music);
        break;
    case UI_SETTINGS_ROW_DLNA_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_DLNA,
                                 s_device_settings.dlna);
        break;
    case UI_SETTINGS_ROW_BT_OUTPUT_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_BT_OUTPUT,
                                 s_device_settings.bt_output);
        break;
    case UI_SETTINGS_ROW_VOLUME_STEP_FIELD:
        snprintf(text, text_size,
                 ui_settings_model_is_editing(&s_settings_model) ? "  %s: <%d%%>" : "  %s: %d%%",
                 ui_text(DEVICE_TEXT_ROW_VOLUME_STEP), ui_encoder_volume_step());
        break;
    case UI_SETTINGS_ROW_TONE_BASS_FIELD:
    case UI_SETTINGS_ROW_TONE_TREBLE_FIELD: {
        const bool bass = row->id == UI_SETTINGS_ROW_TONE_BASS_FIELD;
        const bool editing = ui_settings_model_is_editing(&s_settings_model) &&
                             ui_settings_model_selected(&s_settings_model) == row->id;
        snprintf(text, text_size, editing ? "  %s: <%+d>" : "  %s: %+d",
                 ui_text(bass ? DEVICE_TEXT_ROW_TONE_BASS : DEVICE_TEXT_ROW_TONE_TREBLE),
                 bass ? (int)s_device_settings.tone_bass : (int)s_device_settings.tone_treble);
        break;
    }
    case UI_SETTINGS_ROW_BALANCE_FIELD: {
        const bool editing = ui_settings_model_is_editing(&s_settings_model) &&
                             ui_settings_model_selected(&s_settings_model) == row->id;
        // The side and how far, "Л3" or "П3", rather than a sign to decode.
        const int balance = (int)s_device_settings.balance;
        char value[8];
        if (balance == 0) {
            snprintf(value, sizeof(value), "0");
        } else {
            snprintf(value, sizeof(value), "%s%d",
                     ui_text(balance < 0 ? DEVICE_TEXT_BALANCE_LEFT : DEVICE_TEXT_BALANCE_RIGHT),
                     balance < 0 ? -balance : balance);
        }
        snprintf(text, text_size, editing ? "  %s: <%s>" : "  %s: %s",
                 ui_text(DEVICE_TEXT_ROW_BALANCE), value);
        break;
    }
    case UI_SETTINGS_ROW_LOUDNESS_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_LOUDNESS,
                          s_device_settings.loudness == DEVICE_LOUDNESS_WEAK
                              ? DEVICE_TEXT_LOUDNESS_WEAK
                          : s_device_settings.loudness == DEVICE_LOUDNESS_MEDIUM
                              ? DEVICE_TEXT_LOUDNESS_MEDIUM
                          : s_device_settings.loudness == DEVICE_LOUDNESS_STRONG
                              ? DEVICE_TEXT_LOUDNESS_STRONG
                              : DEVICE_TEXT_OFF);
        break;
    case UI_SETTINGS_ROW_LOUDNESS_TREBLE_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_LOUDNESS_TREBLE,
                                 s_device_settings.loudness_treble);
        break;
    case UI_SETTINGS_ROW_LEVEL_NORMALIZE_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_LEVEL_NORMALIZE,
                                 s_device_settings.level_normalize);
        break;
    case UI_SETTINGS_ROW_SOFT_START_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_SOFT_START,
                                 s_device_settings.soft_start);
        break;
    case UI_SETTINGS_ROW_SPDIF_OUTPUT_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_SPDIF_OUTPUT,
                                 s_device_settings.spdif_output);
        break;
    case UI_SETTINGS_ROW_FM_GAIN_FIELD: {
        const bool editing = ui_settings_model_is_editing(&s_settings_model) &&
                             ui_settings_model_selected(&s_settings_model) == row->id;
        snprintf(text, text_size, editing ? "  %s: <%+d>" : "  %s: %+d",
                 ui_text(DEVICE_TEXT_ROW_FM_GAIN), (int)s_device_settings.fm_gain);
        break;
    }
    case UI_SETTINGS_ROW_BRIGHTNESS_FIELD:
        /* Angle brackets while the knob owns the value: the cursor already
         * says which row, and this is the only thing that says the next click
         * of the encoder changes a number instead of moving on. */
        /* The sensor's level, said to be the sensor's, and never in brackets:
         * the knob has nothing to change while it leads. */
        if (ui_auto_backlight_leads()) {
            snprintf(text, text_size, "  %s: %d %s", ui_text(DEVICE_TEXT_ROW_BRIGHTNESS),
                     (int)s_device_settings.brightness, ui_text(DEVICE_TEXT_AUTO_SHORT));
            break;
        }
        snprintf(text, text_size,
                 ui_settings_model_is_editing(&s_settings_model) ? "  %s: <%d>" : "  %s: %d",
                 ui_text(DEVICE_TEXT_ROW_BRIGHTNESS), (int)s_device_settings.brightness);
        break;
    case UI_SETTINGS_ROW_SCREENSAVER_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_SCREENSAVER,
                          s_device_settings.screensaver == DEVICE_SCREENSAVER_DIM
                              ? DEVICE_TEXT_SCREENSAVER_DIM
                          : s_device_settings.screensaver == DEVICE_SCREENSAVER_BLANK
                              ? DEVICE_TEXT_SCREENSAVER_BLANK
                          : s_device_settings.screensaver == DEVICE_SCREENSAVER_CLOCK
                              ? DEVICE_TEXT_SCREENSAVER_CLOCK
                          : s_device_settings.screensaver == DEVICE_SCREENSAVER_CLOCK_STILL
                              ? DEVICE_TEXT_SCREENSAVER_CLOCK_STILL
                          : s_device_settings.screensaver == DEVICE_SCREENSAVER_WEATHER
                              ? DEVICE_TEXT_SCREENSAVER_WEATHER
                              : DEVICE_TEXT_SCREENSAVER_OFF);
        break;
    case UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_FLIP_VERTICAL,
                                 s_device_settings.flip_vertical);
        break;
    case UI_SETTINGS_ROW_FLIP_HORIZONTAL_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_FLIP_HORIZONTAL,
                                 s_device_settings.flip_horizontal);
        break;
    case UI_SETTINGS_ROW_INVERT_COLORS_FIELD:
        ui_settings_switch_field(text, text_size, DEVICE_TEXT_ROW_INVERT_COLORS,
                                 s_device_settings.invert_colors);
        break;
    case UI_SETTINGS_ROW_STYLE_FIELD:
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_STYLE,
                          s_device_settings.style == DEVICE_STYLE_MINIMAL
                              ? DEVICE_TEXT_STYLE_MINIMAL
                              : DEVICE_TEXT_STYLE_STANDARD);
        break;
    case UI_SETTINGS_ROW_THEME_FIELD:
        if (s_built_style == DEVICE_STYLE_MINIMAL) {
            ui_settings_field(text, text_size, DEVICE_TEXT_ROW_THEME,
                              s_device_settings.min_theme == DEVICE_THEME_CUSTOM
                                  ? DEVICE_TEXT_THEME_CUSTOM
                                  : DEVICE_TEXT_THEME_STANDARD);
            break;
        }
        ui_settings_field(text, text_size, DEVICE_TEXT_ROW_THEME,
                          s_device_settings.theme == DEVICE_THEME_CONTRAST
                              ? DEVICE_TEXT_THEME_CONTRAST
                          : s_device_settings.theme == DEVICE_THEME_CUSTOM
                              ? DEVICE_TEXT_THEME_CUSTOM
                              : DEVICE_TEXT_THEME_STANDARD);
        break;
    case UI_SETTINGS_ROW_ABOUT:
        /* No indent and no value: it is not a field inside a group, and there
         * is nothing beside it to show - a press opens something instead. */
        snprintf(text, text_size, "%s", ui_text(DEVICE_TEXT_ROW_ABOUT));
        break;
    default:
        text[0] = '\0';
        break;
    }
}

/* Maps a row to its switch, or answers false for rows that have none. Kept as
 * one lookup rather than a chain of ternaries: every boolean setting needs the
 * index, the current value and the "has a switch" test to agree, and three
 * separate expressions is how they stop agreeing. */
static bool ui_settings_row_switch(ui_settings_row_id_t id, size_t *index, bool *value)
{
    switch (id) {
    case UI_SETTINGS_ROW_AUTOPLAY_FIELD:
        *index = 0U;
        *value = s_device_settings.autoplay;
        return true;
    case UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD:
        *index = 1U;
        *value = s_device_settings.flip_vertical;
        return true;
    case UI_SETTINGS_ROW_FLIP_HORIZONTAL_FIELD:
        *index = 2U;
        *value = s_device_settings.flip_horizontal;
        return true;
    case UI_SETTINGS_ROW_YANDEX_FIELD:
        *index = 3U;
        *value = s_device_settings.yandex_music;
        return true;
    case UI_SETTINGS_ROW_DLNA_FIELD:
        *index = 4U;
        *value = s_device_settings.dlna;
        return true;
    case UI_SETTINGS_ROW_WEATHER_FIELD:
        *index = 5U;
        *value = s_device_settings.weather_provider != DEVICE_WEATHER_OFF;
        return true;
    case UI_SETTINGS_ROW_BT_OUTPUT_FIELD:
        *index = 6U;
        *value = s_device_settings.bt_output;
        return true;
    case UI_SETTINGS_ROW_INVERT_COLORS_FIELD:
        *index = 7U;
        *value = s_device_settings.invert_colors;
        return true;
    case UI_SETTINGS_ROW_LOUDNESS_TREBLE_FIELD:
        *index = 8U;
        *value = s_device_settings.loudness_treble;
        return true;
    case UI_SETTINGS_ROW_LEVEL_NORMALIZE_FIELD:
        *index = 9U;
        *value = s_device_settings.level_normalize;
        return true;
    case UI_SETTINGS_ROW_SPDIF_OUTPUT_FIELD:
        *index = 10U;
        *value = s_device_settings.spdif_output;
        return true;
    case UI_SETTINGS_ROW_SOFT_START_FIELD:
        *index = 11U;
        *value = s_device_settings.soft_start;
        return true;
    default:
        return false;
    }
}

/* Fills the overlay and puts it up.
 *
 * The versions are read here rather than kept: the web half means opening a
 * file, and that belongs to the moment somebody asks rather than to a poll
 * loop that runs every 10 ms. Neither figure can change while the device is
 * running, so once per press is once too often already. */
static void ui_show_about(void)
{
    if (s_about_open || s_about_overlay == NULL) return;
    s_about_open = true;
    s_about_opened_ms = ui_tick_get_ms();

    version_info_t info;
    version_info_read(&info);
    ui_about_lines_t lines;
    ui_about_build(&info, s_device_settings.language, &lines);

    const char *const text[UI_ABOUT_ROWS] = {
        lines.firmware, lines.built, lines.web, lines.idf, lines.notice,
    };
    for (size_t row = 0U; row < UI_ABOUT_ROWS; ++row) {
        lv_label_set_text(s_about_rows[row], text[row]);
    }
    lv_label_set_text(s_about_hint, ui_text(DEVICE_TEXT_PRESS_TO_RETURN));
    lv_obj_clear_flag(s_about_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void ui_hide_about(void)
{
    s_about_open = false;
    if (s_about_overlay != NULL) lv_obj_add_flag(s_about_overlay, LV_OBJ_FLAG_HIDDEN);
}

static void ui_hide_qr(void)
{
    s_qr_open = false;
    s_qr_shown[0] = '\0';
    lv_obj_add_flag(s_qr_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* Brings the code on screen in line with the address the band is showing.
 *
 * The address can change while the code is up - saving a network from the web
 * moves the box off its own access point - and a QR still offering the old one
 * is worse than none: the phone reports a failure that looks like its own. */
static void ui_apply_qr(const char *payload, bool available, const char *caption)
{
    if (!s_qr_open) return;
    if (!available) {
        ui_hide_qr();
        return;
    }
    ui_set_label_text_if_changed(s_qr_caption, caption);
    ui_set_label_text_if_changed(s_qr_back,
                                 ui_text(DEVICE_TEXT_PRESS_TO_RETURN));
    if (strcmp(payload, s_qr_shown) == 0) return;
    if (lv_qrcode_update(s_qr_code, payload, (uint32_t)strlen(payload)) != LV_RESULT_OK) {
        /* Nothing to show and nothing to say about it: a blank white card
         * would read as a code the phone is failing to scan. */
        ui_hide_qr();
        return;
    }
    snprintf(s_qr_shown, sizeof(s_qr_shown), "%s", payload);
}

#define UI_SET_MIN_COLOR_BAND_SELECTED UI_MIN_COLOR_ROW_SELECTED
#define UI_SET_MIN_COLOR_ADDRESS UI_MIN_COLOR_ROW_TEXT
#define UI_SET_MIN_COLOR_HINT UI_MIN_COLOR_LEAD

/* The colours of the parts below that keep them; the band's own follow the
 * cursor and are set by its update. */
static void ui_settings_paint_minimal(void)
{
    lv_obj_set_style_text_color(s_settings_notice, lv_color_hex(UI_MIN_COLOR_ACCENT), 0);
    lv_obj_set_style_bg_color(s_settings_notice, lv_color_hex(UI_MIN_COLOR_GROUND), 0);
    lv_obj_set_style_border_color(s_settings_web_band, lv_color_hex(UI_MIN_COLOR_RULE), 0);
    lv_obj_set_style_bg_color(s_settings_band_stripe, lv_color_hex(UI_MIN_COLOR_ACCENT), 0);
    lv_obj_set_style_bg_color(s_qr_overlay, lv_color_hex(UI_MIN_COLOR_GROUND), 0);
    lv_obj_set_style_text_color(s_qr_caption, lv_color_hex(UI_MIN_COLOR_TEXT), 0);
    lv_obj_set_style_text_color(s_qr_back, lv_color_hex(UI_SET_MIN_COLOR_HINT), 0);
}

/* The address band, the notice over it and the QR cover in the minimal style:
 * the same objects, the band ruled off from the list above instead of a strip
 * of its own colour, and its cursor the lists' - a darker ground and the
 * accent stripe. The code's card stays white: a phone reads dark on light. */
static void ui_settings_restyle_minimal(void)
{
    lv_obj_set_style_text_font(s_settings_notice, UI_MIN_FONT_BODY, 0);
    lv_obj_set_x(s_settings_notice, UI_MIN_PAD_X);
    lv_obj_set_width(s_settings_notice, UI_MIN_W);

    lv_obj_set_style_bg_color(s_settings_web_band, lv_color_hex(UI_MIN_COLOR_GROUND), 0);
    lv_obj_set_style_border_side(s_settings_web_band, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(s_settings_web_band, 1, 0);
    lv_obj_set_style_border_opa(s_settings_web_band, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(s_settings_web_address, UI_MIN_FONT_BODY, 0);
    lv_obj_set_pos(s_settings_web_address, UI_MIN_PAD_X,
                   (UI_SET_BAND_H - UI_MIN_BODY_LINE_H) / 2);
    lv_obj_set_height(s_settings_web_address, UI_MIN_BODY_LINE_H);
    lv_obj_set_style_text_font(s_settings_web_hint, UI_MIN_FONT_CAPTION, 0);
    lv_obj_set_style_text_letter_space(s_settings_web_hint, 1, 0);
    lv_obj_align(s_settings_web_hint, LV_ALIGN_RIGHT_MID, -UI_MIN_PAD_X, 0);
    // The cursor's stripe, as on the rows above; shown only when the band has it.
    s_settings_band_stripe = lv_obj_create(s_settings_web_band);
    lv_obj_remove_style_all(s_settings_band_stripe);
    lv_obj_set_pos(s_settings_band_stripe, 0, UI_SET_BAND_H / 5);
    lv_obj_set_size(s_settings_band_stripe, 3, UI_SET_BAND_H - 2 * (UI_SET_BAND_H / 5));
    lv_obj_set_style_bg_opa(s_settings_band_stripe, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_settings_band_stripe, LV_OBJ_FLAG_HIDDEN);

    lv_obj_set_style_text_font(s_qr_caption, UI_MIN_FONT_BODY, 0);
    lv_obj_set_style_text_font(s_qr_back, UI_MIN_FONT_CAPTION, 0);
    ui_settings_paint_minimal();
}

static void ui_update_settings_web_band(void)
{
    const wifi_provisioning_status_t status = wifi_provisioning_status();
    /* A partition that never mounted is the one thing this band cannot wait
     * out: Wi-Fi did not start, so the status below is empty for good, and
     * "connecting..." would stand there until someone flashed the data. Say
     * that instead, across the whole band - the hint on the right is empty
     * here anyway - and in the notice's amber, because it is one. */
    const bool mounted = wifi_settings_storage_mounted();
    char text[64];
    ui_web_address_text(status.mode, status.ipv4, status.active_ssid,
                        s_device_settings.language, UI_SET_BAND_SHOW_SCHEME, mounted, text,
                        sizeof(text));
    ui_set_label_text_if_changed(s_settings_web_address, text);
    /* The setup network's line - "join jradio-XXXX" - is wider than the slot
     * beside the hint on a 320 px panel, and wrapped into a second line the
     * band cut in half: the network's name was the half that went (seen on
     * the 320x170 module 2026-10-31). The name is the one thing a visitor
     * cannot learn anywhere else, so the line takes the whole band and the
     * hint gives way; the press still brings the code up. */
    const bool minimal = s_settings_band_stripe != NULL;
    lv_point_t text_size;
    lv_text_get_size(&text_size, text, minimal ? UI_MIN_FONT_BODY : UI_FONT_BODY, 0, 0,
                     LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const bool whole_band = !mounted || text_size.x > UI_SET_BAND_ADDRESS_W;
    lv_obj_set_width(s_settings_web_address,
                     whole_band ? TFT_WIDTH - 2 * UI_SET_BAND_PAD : UI_SET_BAND_ADDRESS_W);

    char payload[sizeof(s_qr_shown)];
    const bool available = mounted && ui_web_address_qr(status.mode, status.ipv4,
                                                        status.active_ssid, payload,
                                                        sizeof(payload));
    /* The offer only appears when there is something behind it. While the box
     * is still joining a network there is no address to encode, and a line
     * that says "press for QR" and then does nothing is a fault report.
     *
     * In the language the rest of the screen is in: this line was the one
     * string on it that ignored the switch, and on a Russian device it read as
     * the only English on the panel. */
    ui_set_label_text_if_changed(s_settings_web_hint,
                                 available && !whole_band ? ui_text(DEVICE_TEXT_ROW_WEB_ADDRESS)
                                                          : "");

    /* The band is the last cursor stop, so it highlights like a row: the same
     * tile colour and the same accent, or the screen has a selection nobody
     * can see. */
    const bool selected =
        ui_settings_model_selected(&s_settings_model) == UI_SETTINGS_ROW_ADDRESS_BAND;
    if (minimal) {
        ui_set_bg_color_if_changed(s_settings_web_band, selected ? UI_SET_MIN_COLOR_BAND_SELECTED
                                                                 : UI_MIN_COLOR_GROUND);
        ui_min_set_hidden(s_settings_band_stripe, !selected);
        ui_set_text_color_if_changed(s_settings_web_address,
                                     selected  ? UI_MIN_COLOR_TEXT
                                     : mounted ? UI_SET_MIN_COLOR_ADDRESS
                                               : UI_MIN_COLOR_ACCENT);
        ui_set_text_color_if_changed(s_settings_web_hint,
                                     selected ? UI_MIN_COLOR_ACCENT : UI_SET_MIN_COLOR_HINT);
        ui_apply_qr(payload, available, text);
        return;
    }
    ui_set_bg_color_if_changed(s_settings_web_band,
                               selected ? ui_hex(UI_ROLE_CURSOR) : ui_hex(UI_ROLE_STRIP));
    ui_set_text_color_if_changed(s_settings_web_address,
                                 selected  ? ui_hex(UI_ROLE_ACCENT)
                                 : mounted ? ui_hex(UI_ROLE_TEXT)
                                           : UI_COLOR_NOTICE);
    ui_set_text_color_if_changed(s_settings_web_hint,
                                 selected ? ui_hex(UI_ROLE_ACCENT) : ui_hex(UI_ROLE_DIM));
    ui_apply_qr(payload, available, text);
}

static void ui_show_qr(void)
{
    if (s_qr_open) return;
    s_qr_open = true;
    s_qr_opened_ms = ui_tick_get_ms();
    /* Empty, so the next band update builds the code rather than deciding it
     * is already the one on screen. */
    s_qr_shown[0] = '\0';
    lv_obj_clear_flag(s_qr_overlay, LV_OBJ_FLAG_HIDDEN);
    /* Which also takes the overlay straight back down if the address went away
     * between the band being drawn and the button being pressed. */
    ui_update_settings_web_band();
}

/* How many rows the settings show: the window, the touch and the drawing all
 * have to count the same. */
static size_t ui_settings_rows(void)
{
    return ui_min_list_active(&s_min_settings) ? ui_min_list_rows(&s_min_settings)
                                               : (size_t)UI_SETTINGS_MAX_ROWS;
}

/* The minimal settings row, from the classic row's text: "  Label: value"
 * splits into the name and the value, and the value the knob owns - "<+4>" -
 * gets the style's single guillemets. A heading carries its open/closed mark
 * in the lead column, and the fields stand in that column's place, so the
 * names under a heading line up with it. */
static void ui_update_min_settings(size_t window_top, ui_settings_row_id_t selected,
                                   size_t row_count)
{
    if (!ui_min_list_active(&s_min_settings)) return;
    ui_min_list_set_title(&s_min_settings, ui_text(DEVICE_TEXT_SETTINGS));
    const size_t rows = ui_min_list_rows(&s_min_settings);
    for (size_t row = 0; row < rows; ++row) {
        const size_t model_row = window_top + row;
        if (model_row >= row_count) {
            ui_min_list_set_row(&s_min_settings, row, &(ui_min_row_t){.state = UI_MIN_ROW_HIDDEN});
            continue;
        }
        const ui_settings_row_t item = ui_settings_model_row_at(&s_settings_model, model_row);
        char text[96];
        ui_settings_row_text(&item, text, sizeof(text));
        const char *label = text;
        while (*label == ' ') ++label;
        char value[48];
        bool has_value = false;
        char *colon = strstr(text, ": ");
        if (colon != NULL && item.kind != UI_SETTINGS_ROW_GROUP) {
            *colon = '\0';
            const char *shown = colon + 2;
            const size_t length = strlen(shown);
            if (length >= 2U && shown[0] == '<' && shown[length - 1U] == '>') {
                snprintf(value, sizeof(value), "\u2039 %.*s \u203a", (int)(length - 2U),
                         shown + 1);
            } else {
                snprintf(value, sizeof(value), "%s", shown);
            }
            has_value = true;
        }
        const bool is_group = item.kind == UI_SETTINGS_ROW_GROUP;
        const ui_min_row_t content = {
            .state = item.id == selected ? UI_MIN_ROW_SELECTED : UI_MIN_ROW_NORMAL,
            .text = label,
            .value = has_value ? value : NULL,
            .number = is_group ? NULL : "",
            .mark = is_group ? (ui_settings_model_is_expanded(&s_settings_model, item.group)
                                    ? LV_SYMBOL_DOWN
                                    : LV_SYMBOL_RIGHT)
                             : NULL,
        };
        ui_min_list_set_row(&s_min_settings, row, &content);
    }
    ui_min_list_set_scroll(&s_min_settings, s_settings_model.cursor,
                           row_count);
}

static void ui_update_settings(void)
{
    if (!s_settings_open) return;
    /* Rewritten every pass, not only when the screen is built: the language
     * row is on this very screen, so the heading above it has to follow the
     * change the user just made under it. */
    ui_set_label_text_if_changed(s_settings_title, ui_text(DEVICE_TEXT_SETTINGS));
    ui_update_settings_web_band();
    const size_t row_count = ui_settings_model_row_count(&s_settings_model);
    const ui_settings_row_id_t selected = ui_settings_model_selected(&s_settings_model);
    const size_t window_top = ui_settings_model_window_top(&s_settings_model,
                                                           ui_settings_rows());
    bool switch_used[UI_SETTINGS_SWITCH_COUNT] = {false};
    /* Arrows rather than a scroll bar: the rows already reach both edges, and
     * the one thing the user needs to know is that the list continues. */
    ui_set_label_text_if_changed(s_settings_more_above,
                                 ui_settings_model_has_rows_above(&s_settings_model) ? LV_SYMBOL_UP
                                                                                     : "");
    ui_set_label_text_if_changed(s_settings_more_below,
                                 ui_settings_model_has_rows_below(&s_settings_model,
                                                                  ui_settings_rows())
                                     ? LV_SYMBOL_DOWN
                                     : "");
    bool shown[UI_SETTINGS_MAX_ROWS] = {false};
    bool heading[UI_SETTINGS_MAX_ROWS] = {false};
    size_t cursor_row = UI_SETTINGS_MAX_ROWS;
    int32_t cursor_left = UI_CONTENT_X;
    for (size_t row = 0; row < UI_SETTINGS_MAX_ROWS; ++row) {
        const size_t model_row = window_top + row;
        shown[row] = model_row < row_count;
        if (model_row >= row_count) {
            /* Hidden, not merely blanked: a row's background is opaque, and
             * with the taller pitch an unused row reaches into the web band. */
            ui_set_label_text_if_changed(s_settings_rows[row], "");
            lv_obj_add_flag(s_settings_rows[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_settings_group_marks[row], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_settings_rows[row], LV_OBJ_FLAG_HIDDEN);
        const ui_settings_row_t item = ui_settings_model_row_at(&s_settings_model, model_row);
        char text[96];
        ui_settings_row_text(&item, text, sizeof(text));
        ui_set_label_text_if_changed(s_settings_rows[row], text);
        const bool is_group = item.kind == UI_SETTINGS_ROW_GROUP;
        heading[row] = is_group;
        /* The title face for the headings and for About, the body face for the
         * fields under them. About is not a heading, but it stands where they
         * stand - at the top level of the list rather than inside a group -
         * and the two sizes on this screen say exactly that: this is the
         * structure, that is a setting within it. Drawn small, it read as a
         * field of the group above it, which it is not.
         *
         * Set per row rather than at creation: which row is a heading changes
         * as groups open and close. */
        const bool top_level = is_group || item.kind == UI_SETTINGS_ROW_ACTION;
        const lv_font_t *font = top_level ? UI_FONT_TITLE : UI_FONT_BODY;
        if (lv_obj_get_style_text_font(s_settings_rows[row], 0) != font) {
            lv_obj_set_style_text_font(s_settings_rows[row], font, 0);
        }
        const int32_t pad_top = top_level ? 1 : 4;
        if (lv_obj_get_style_pad_top(s_settings_rows[row], 0) != pad_top) {
            lv_obj_set_style_pad_top(s_settings_rows[row], pad_top, 0);
        }
        const bool selected_row = item.id == selected;
        /* Field tiles darker than they were, for the same reason: the gap to
         * the cursor is what makes it visible, and both ends of it moved. */
        const uint32_t background = selected_row ? ui_hex(UI_ROLE_CURSOR) :
            item.kind == UI_SETTINGS_ROW_FIELD ? ui_hex(UI_ROLE_FIELD_ROW) : ui_hex(UI_ROLE_GROUND);
        // Accent on the cursor, the way every other screen marks its
        // selection: the tile alone reads as a highlight only once you have
        // found it.
        /* A heading is the structure, not a setting: quieter than the
         * fields under it, with a mark saying whether it is open. Under the
         * cursor it takes the accent like anything else. */
        const uint32_t text_colour = selected_row ? ui_hex(UI_ROLE_ACCENT)
                                     : is_group   ? ui_hex(UI_ROLE_SECONDARY)
                                                  : ui_hex(UI_ROLE_TEXT);
        ui_set_text_color_if_changed(s_settings_rows[row], text_colour);
        if (is_group) {
            ui_set_label_text_if_changed(
                s_settings_group_marks[row],
                ui_settings_model_is_expanded(&s_settings_model, item.group) ? LV_SYMBOL_DOWN
                                                                              : LV_SYMBOL_RIGHT);
            ui_set_text_color_if_changed(s_settings_group_marks[row], text_colour);
            lv_obj_remove_flag(s_settings_group_marks[row], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_settings_group_marks[row], LV_OBJ_FLAG_HIDDEN);
        }
        size_t switch_index = 0U;
        bool enabled = false;
        const bool has_switch = ui_settings_row_switch(item.id, &switch_index, &enabled);
        /* Both kinds of row end at the same edge; only where they start
         * differs. A ragged right side was what made the arrows look like two
         * unrelated marks rather than one column. */
        const int row_left = has_switch ? UI_SET_SWITCH_TEXT_X : UI_CONTENT_X;
        if (selected_row) {
            // At the tile's own left edge: on a switch row that is past the
            // switch, which the stripe must not sit on.
            cursor_row = row;
            cursor_left = row_left;
        }
        lv_obj_set_x(s_settings_rows[row], row_left);
        lv_obj_set_width(s_settings_rows[row], UI_SET_ROW_RIGHT - row_left);
        ui_set_bg_color_if_changed(s_settings_rows[row], background);
        if (has_switch) {
            lv_obj_t *toggle = s_settings_switches[switch_index];
            switch_used[switch_index] = true;
            if (enabled) lv_obj_add_state(toggle, LV_STATE_CHECKED);
            else lv_obj_clear_state(toggle, LV_STATE_CHECKED);
            lv_obj_set_pos(toggle, 10,
                           UI_SET_ROW_Y + (int)row * UI_SET_ROW_PITCH + (UI_SET_ROW_H - 20) / 2);
            lv_obj_clear_flag(toggle, LV_OBJ_FLAG_HIDDEN);
        }
    }
    /* Afterwards, and only the ones no row took: hidden first and shown again,
     * every switch on the screen redrew on every pass. */
    for (size_t index = 0; index < UI_SETTINGS_SWITCH_COUNT; ++index) {
        if (!switch_used[index]) lv_obj_add_flag(s_settings_switches[index], LV_OBJ_FLAG_HIDDEN);
    }
    ui_list_decor_update(&s_settings_decor, shown, cursor_row, cursor_left);
    /* The line under a heading is a rule, not a divider: it closes the
     * heading off from what it opens. Local, and set again on every pass, so
     * a theme change reaches it through this update. */
    for (size_t row = 0; row + 1U < UI_SETTINGS_MAX_ROWS; ++row) {
        const bool under_heading = shown[row] && heading[row];
        const uint32_t colour = ui_hex(under_heading ? UI_ROLE_RULE : UI_ROLE_DIVIDER);
        if (s_settings_divider_colour[row] == colour) continue;
        s_settings_divider_colour[row] = colour;
        lv_obj_set_style_bg_color(s_settings_decor.dividers[row], lv_color_hex(colour), 0);
    }
    ui_update_min_settings(window_top, selected, row_count);
}

/* Applies the two flip settings and repaints everything.
 *
 * The repaint is the point. esp_lcd_panel_mirror() changes where the
 * controller puts incoming pixels, and LVGL has no idea it happened: every
 * pixel already on the glass was written under the old mapping and stays
 * exactly where it was, so the screen keeps fragments of the previous
 * orientation until something else happens to invalidate them. On the settings
 * screen that is most of it - only the row under the cursor redraws by itself,
 * and the rest of the list sits there mirrored. */
static void ui_apply_display_rotation(void)
{
    (void)board_display_set_rotation(s_device_settings.flip_vertical,
                                     s_device_settings.flip_horizontal);
    /* The inversion rides along: it is the third switch for a module that is
     * not the author's, and every caller here is re-applying "how the panel
     * is set up" after the settings were read or rewritten. */
    (void)board_display_set_invert(s_device_settings.invert_colors);
    lv_obj_t *screen = lv_screen_active();
    if (screen != NULL) lv_obj_invalidate(screen);
}

static void ui_show_settings(void)
{
    s_settings_open = true;
    ui_hide_qr();
    ui_settings_model_init(&s_settings_model, ui_home_screen_exists());
    if (!device_settings_init(&s_device_settings)) {
        lv_label_set_text(s_settings_notice, ui_text(DEVICE_TEXT_SETTINGS_READ_FAILED));
    } else {
        // A style chosen earlier, here or on the page, and not yet restarted into.
        lv_label_set_text(s_settings_notice, s_device_settings.style != s_built_style
                                                 ? ui_text(DEVICE_TEXT_STYLE_AFTER_RESTART)
                                                 : "");
        ui_apply_display_rotation();
        ui_auto_backlight_hold();
        ui_backlight_apply(s_device_settings.brightness);
    }
    ui_apply_source_visibility();
    device_settings_publish(&s_device_settings);
    ui_update_settings();
    lv_screen_load(s_settings_screen);
}

static void ui_close_settings(void)
{
    if (!s_settings_open) return;
    s_settings_open = false;
    ui_hide_qr();
    /* Both overlays, or the screen would come back with one still up over a
     * list nobody asked to hide. */
    ui_hide_about();
    /* Disarmed on the way out: coming back to a screen whose knob still edits
     * the row it was left on is the sort of thing nobody expects. */
    s_settings_model.editing = false;
    /* Whatever the view says, not the menu unconditionally. This screen is
     * only ever opened over the home screen, so the view says "menu" and this
     * loads it - except when the player was started from the web while the
     * screen was up, and then it says "player" and that is where this has to
     * land. */
    ui_render_player_state();
}

/* Picks up a settings change made somewhere other than this task - today the
 * web interface, which writes settings.csv through the same setters and then
 * raises the flag this reads.
 *
 * Re-reading the file is the easy half. The rest is what a stored value alone
 * does not do: the backlight, the panel rotation, the output volume and the
 * Yandex row in both home screens all have to be told, and this task is the
 * only one allowed to tell them. */
/* The module as an output, as the settings say. Told here on every change
 * and at start: the link keeps it so from then on, whatever the player is
 * doing, unless the player takes the module for a phone. */
static void ui_apply_bt_output(void)
{
    (void)bt_link_set_output(s_device_settings.bt_output, s_device_settings.bt_speaker);
}

/* The name the module answers to, from the settings just published: the
 * link sends it only when it changed. After the publish, since that is
 * where the resolved name comes from. The network's <host>.local follows. */
static void ui_apply_device_name(void)
{
    char name[DEVICE_NAME_MAX];
    device_settings_device_name(name, sizeof(name));
    (void)bt_link_set_name(name);
    wifi_provisioning_rename();
}

static void ui_adopt_speaker(void)
{
    char address[18];
    char name[DEVICE_BT_SPEAKER_NAME_MAX];
    if (!bt_link_output_peer(address, sizeof(address), name, sizeof(name))) return;
    const bool other = strcmp(address, s_device_settings.bt_speaker) != 0;
    /* The name arrives a moment after the connection; a stored one is
     * completed when it comes, never overwritten with nothing. */
    const bool named = name[0] != '\0' && strcmp(name, s_device_settings.bt_speaker_name) != 0;
    if (!other && !named) return;
    if (!device_settings_set_bt_speaker(&s_device_settings, address,
                                        name[0] != '\0' ? name : (other ? "" : s_device_settings.bt_speaker_name))) {
        return;
    }
    ESP_LOGI(TAG, "speaker is now %s \"%s\"", address, s_device_settings.bt_speaker_name);
    device_settings_publish(&s_device_settings);
    ui_apply_bt_output();
}

/* The player owns what happens at the end of a folder; the setting is ours,
 * so it is handed over whenever it may have moved. */
static void ui_apply_files_end(void)
{
    player_control_set_files_end(
        s_device_settings.files_end == DEVICE_FILES_END_REPEAT        ? PLAYER_FILES_END_REPEAT
        : s_device_settings.files_end == DEVICE_FILES_END_NEXT_FOLDER ? PLAYER_FILES_END_NEXT_FOLDER
                                                                      : PLAYER_FILES_END_STOP);
}

/* The tone controls, loudness and levelling, as the settings say. The board
 * keeps them and slopes towards them a block at a time, so this is safe to
 * call on every settings change. */
static void ui_apply_tone(void)
{
    const audio_tone_settings_t tone = {
        .bass_db = (int8_t)s_device_settings.tone_bass,
        .treble_db = (int8_t)s_device_settings.tone_treble,
        .loudness = s_device_settings.loudness,
        .loudness_treble = s_device_settings.loudness_treble,
    };
    board_audio_set_tone(&tone);
    board_audio_set_levelling(s_device_settings.level_normalize);
    board_audio_set_swell(s_device_settings.soft_start);
    board_audio_set_balance((int)s_device_settings.balance);
    player_control_set_fm_gain((int)s_device_settings.fm_gain);
}

/* The output, as the settings say - on a board without the S/PDIF pin the
 * setting can be on from another board's card and still means the DAC. */
static void ui_apply_audio_output(void)
{
    board_audio_set_spdif(s_device_settings.spdif_output && board_has_spdif());
}

/* The remote's S/PDIF key: the settings' switch, saved and shown the same
 * way - the mark on the player says which output is on. A board without the
 * pin has nothing to switch to, and the key does nothing. */
static void ui_toggle_spdif_output(void)
{
    if (!board_has_spdif()) {
        ESP_LOGI(TAG, "remote: S/PDIF key, but this board has no S/PDIF output");
        return;
    }
    if (!device_settings_set_spdif_output(&s_device_settings, !s_device_settings.spdif_output)) {
        ESP_LOGW(TAG, "remote: S/PDIF key, but the setting could not be saved");
        return;
    }
    ui_apply_audio_output();
    device_settings_publish(&s_device_settings);
    ui_update_settings();
    ESP_LOGI(TAG, "remote: sound to %s", s_device_settings.spdif_output ? "S/PDIF" : "the DAC");
}

static void ui_reload_settings(void)
{
    /* A knob being turned right now has not reached the file yet - the write
     * waits for the turn to settle - so the value on the card is the one from
     * before it, and re-reading would undo the turn under the user's hand. */
    const bool volume_pending = s_volume_save_pending;
    const bool brightness_pending = s_brightness_save_pending;
    const unsigned char turning_volume = board_audio_volume();
    const unsigned char turning_brightness = s_device_settings.brightness;
    const bool tone_pending = s_tone_save_pending;
    const signed char turning_bass = s_device_settings.tone_bass;
    const signed char turning_treble = s_device_settings.tone_treble;

    if (!device_settings_init(&s_device_settings)) {
        lv_label_set_text(s_settings_notice, ui_text(DEVICE_TEXT_SETTINGS_READ_FAILED));
        return;
    }
    if (volume_pending) s_device_settings.volume = turning_volume;
    if (brightness_pending) s_device_settings.brightness = turning_brightness;
    if (tone_pending) {
        s_device_settings.tone_bass = turning_bass;
        s_device_settings.tone_treble = turning_treble;
    }

    ui_apply_display_rotation();
    ui_apply_theme();
    ui_auto_backlight_hold();
    ui_backlight_apply(s_device_settings.brightness);
    if (!volume_pending) board_audio_set_volume(s_device_settings.volume);
    ui_apply_tone();
    ui_apply_audio_output();
    /* The zone applies to the next reading of the clock and the server only
     * costs SNTP a restart if it actually changed - so this is cheap enough to
     * call on every settings change rather than working out which one it
     * was. */
    device_clock_apply(s_device_settings.ntp_server, s_device_settings.timezone);
    /* Same shape: the task compares and does nothing unless the service or
     * the place moved. */
    weather_apply(&s_device_settings);
    ui_apply_bt_output();
    ui_apply_source_visibility();
    ui_apply_files_end();
    /* The model is left alone while the settings screen is open: re-initialising
     * it moves the cursor back to the top, and someone standing at the device
     * has not asked for that. Its idea of whether a home screen exists can then
     * be one Yandex switch out of date until the screen is left and reopened,
     * which is the narrower of the two problems. */
    device_settings_publish(&s_device_settings);
    ui_apply_device_name();
    if (s_settings_open) {
        ui_update_settings();
    } else {
        ui_settings_model_init(&s_settings_model, ui_home_screen_exists());
    }
}

/* The pairing code in the minimal style, over the minimal list's cleared
 * rows: the code in the style's large face and the accent, the address and
 * the countdown under it, no tile behind them. And the hint line, which also
 * carries a press's passing answer on the list. */
static void ui_yandex_paint_minimal(void)
{
    lv_obj_set_style_text_color(s_yandex_status, lv_color_hex(UI_MIN_COLOR_CAPTION), 0);
    lv_obj_set_style_text_color(s_yandex_code, lv_color_hex(UI_MIN_COLOR_ACCENT), 0);
    lv_obj_set_style_text_color(s_yandex_url, lv_color_hex(UI_MIN_COLOR_TEXT), 0);
    lv_obj_set_style_text_color(s_yandex_countdown, lv_color_hex(UI_MIN_COLOR_LEAD), 0);
    lv_obj_set_style_text_color(s_yandex_hint, lv_color_hex(UI_MIN_COLOR_LEAD), 0);
}

static void ui_yandex_restyle_minimal(void)
{
    lv_obj_set_style_text_font(s_yandex_status, UI_MIN_FONT_SMALL, 0);
    lv_obj_set_style_bg_opa(s_yandex_code_panel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_font(s_yandex_code, UI_MIN_FONT_TITLE, 0);
    lv_obj_set_style_text_letter_space(s_yandex_code, 4, 0);
    lv_obj_set_style_text_font(s_yandex_url, UI_MIN_FONT_EMPH, 0);
    lv_obj_set_style_text_font(s_yandex_countdown, UI_MIN_FONT_CAPTION, 0);
    lv_obj_set_style_text_font(s_yandex_hint, UI_MIN_FONT_CAPTION, 0);
    ui_yandex_paint_minimal();
    lv_obj_move_foreground(s_yandex_status);
    lv_obj_move_foreground(s_yandex_code_panel);
    lv_obj_move_foreground(s_yandex_hint);
}

/* Yandex Music pairing screen. It exists because the device flow needs a place
 * to print the code and the address the user types it into: the code is
 * useless in the serial log, which nobody has open while linking a phone. */
static void ui_create_yandex_screen(void)
{
    s_yandex_screen = lv_obj_create(NULL);
    ui_paint(s_yandex_screen, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_border_width(s_yandex_screen, 0, 0);
    lv_obj_set_style_pad_all(s_yandex_screen, 0, 0);
    lv_obj_set_style_text_font(s_yandex_screen, UI_FONT_BODY, 0);

    /* The same strip the other lists carry, rather than a bare heading: the
     * clock and the signal belong on every screen the user can sit on, and
     * this one is sat on for as long as a pairing code lasts. */
    ui_status_strip_create(s_yandex_screen, &s_yandex_strip, ui_text(DEVICE_TEXT_SOURCE_YANDEX));

    s_yandex_status = lv_label_create(s_yandex_screen);
    lv_obj_set_pos(s_yandex_status, 12, UI_YANDEX_STATUS_Y);
    lv_obj_set_width(s_yandex_status, TFT_WIDTH - 24);
    lv_label_set_long_mode(s_yandex_status, LV_LABEL_LONG_DOT);
    ui_paint(s_yandex_status, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    lv_label_set_text(s_yandex_status, "");

    /* A panel rather than three loose labels: the block appears and disappears
     * as a unit, and hiding one parent is both cheaper and impossible to get
     * half right. */
    s_yandex_code_panel = lv_obj_create(s_yandex_screen);
    lv_obj_remove_style_all(s_yandex_code_panel);
    lv_obj_set_pos(s_yandex_code_panel, 12, UI_YANDEX_PANEL_Y);
    lv_obj_set_size(s_yandex_code_panel, TFT_WIDTH - 24, UI_YANDEX_PANEL_H);
    ui_paint(s_yandex_code_panel, UI_PAINT_BG, UI_ROLE_STRIP, 0);
    lv_obj_set_style_bg_opa(s_yandex_code_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_yandex_code_panel, 8, 0);
    lv_obj_add_flag(s_yandex_code_panel, LV_OBJ_FLAG_HIDDEN);

    /* Montserrat rather than the Cyrillic face the rest of the screen uses:
     * the pairing code is always ASCII, and this is the largest font already
     * linked into the image (the player's placeholder art uses it), so reading
     * it from across the room costs no extra flash. Truncates rather than
     * spills if a code is ever longer than the eight characters Yandex
     * issues. */
    s_yandex_code = lv_label_create(s_yandex_code_panel);
    lv_obj_set_pos(s_yandex_code, 0, UI_YANDEX_CODE_Y);
    lv_obj_set_width(s_yandex_code, TFT_WIDTH - 24);
    lv_label_set_long_mode(s_yandex_code, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_yandex_code, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_yandex_code, UI_FONT_DISPLAY, 0);
    ui_paint(s_yandex_code, UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);
    lv_label_set_text(s_yandex_code, "");

    /* Bigger than the body text, smaller than the code. The address is ASCII
     * too, so it takes the same Montserrat family - and both sizes are already
     * linked, so neither costs flash. */
    s_yandex_url = lv_label_create(s_yandex_code_panel);
    lv_obj_set_pos(s_yandex_url, 0, UI_YANDEX_URL_Y);
    lv_obj_set_width(s_yandex_url, TFT_WIDTH - 24);
    lv_label_set_long_mode(s_yandex_url, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_yandex_url, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_yandex_url, UI_FONT_ICON, 0);
    ui_paint(s_yandex_url, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(s_yandex_url, "");

    s_yandex_countdown = lv_label_create(s_yandex_code_panel);
    lv_obj_set_pos(s_yandex_countdown, 0, UI_YANDEX_COUNTDOWN_Y);
    lv_obj_set_style_text_font(s_yandex_countdown, UI_FONT_BODY, 0);
    lv_obj_set_width(s_yandex_countdown, TFT_WIDTH - 24);
    lv_obj_set_style_text_align(s_yandex_countdown, LV_TEXT_ALIGN_CENTER, 0);
    ui_paint(s_yandex_countdown, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_yandex_countdown, "");

    s_yandex_rule = lv_obj_create(s_yandex_screen);
    lv_obj_set_pos(s_yandex_rule, 10, UI_LIST_RULE_Y);
    lv_obj_set_size(s_yandex_rule, UI_CONTENT_W, 1);
    ui_paint(s_yandex_rule, UI_PAINT_BG, UI_ROLE_RULE, 0);
    lv_obj_set_style_border_width(s_yandex_rule, 0, 0);
    lv_obj_set_style_pad_all(s_yandex_rule, 0, 0);
    lv_obj_clear_flag(s_yandex_rule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_yandex_rule, LV_OBJ_FLAG_HIDDEN);

    s_yandex_progress = lv_bar_create(s_yandex_screen);
    lv_obj_set_pos(s_yandex_progress, 10, UI_LIST_PROGRESS_Y);
    lv_obj_set_size(s_yandex_progress, UI_CONTENT_W, 4);
    lv_bar_set_range(s_yandex_progress, 0, 100);
    lv_obj_set_style_radius(s_yandex_progress, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(s_yandex_progress, 2, LV_PART_INDICATOR);
    ui_paint(s_yandex_progress, UI_PAINT_BG, UI_ROLE_TRACK, LV_PART_MAIN);
    ui_paint(s_yandex_progress, UI_PAINT_BG, UI_ROLE_ACCENT, LV_PART_INDICATOR);
    lv_obj_add_flag(s_yandex_progress, LV_OBJ_FLAG_HIDDEN);

    for (size_t row = 0; row < UI_YANDEX_LIST_ROWS; ++row) {
        s_yandex_rows[row] = ui_scroller_create(
            s_yandex_screen, UI_CONTENT_X, UI_LIST_ROW_Y + (int)row * UI_LIST_ROW_PITCH,
            UI_CONTENT_W, UI_LIST_ROW_H);
        lv_obj_set_style_text_font(s_yandex_rows[row].box, UI_FONT_TITLE, 0);
        lv_obj_set_style_pad_left(s_yandex_rows[row].box, 8, 0);
        lv_obj_set_style_pad_top(s_yandex_rows[row].box, 3, 0);
        lv_obj_set_style_radius(s_yandex_rows[row].box, 3, 0);
        lv_obj_set_style_bg_opa(s_yandex_rows[row].box, LV_OPA_COVER, 0);
        ui_paint(s_yandex_rows[row].box, UI_PAINT_BG, UI_ROLE_GROUND, 0);
        lv_obj_add_flag(s_yandex_rows[row].box, LV_OBJ_FLAG_HIDDEN);
    }
    ui_list_decor_create(&s_yandex_decor, s_yandex_screen, UI_YANDEX_LIST_ROWS, UI_LIST_ROW_Y,
                         UI_LIST_ROW_PITCH, UI_LIST_ROW_H, UI_CONTENT_X + 8, UI_CONTENT_W - 16);
    ui_list_bar_create(&s_yandex_bar, s_yandex_screen);

    /* After the rows, for the reason the file browser's notice is: the rows
     * are opaque and LVGL paints children in creation order, so a message
     * created first is painted underneath a screen of blank rows. */
    s_yandex_message_icon = lv_image_create(s_yandex_screen);
    lv_obj_remove_style_all(s_yandex_message_icon);
    lv_image_set_src(s_yandex_message_icon,
                     ui_feed_icon_image(UI_FEED_YANDEX, UI_FEED_ICON_LARGE));
    lv_obj_set_size(s_yandex_message_icon, UI_LIST_NOTICE_ICON, UI_LIST_NOTICE_ICON);
    lv_image_set_inner_align(s_yandex_message_icon, LV_IMAGE_ALIGN_CENTER);
    lv_obj_set_pos(s_yandex_message_icon, (TFT_WIDTH - UI_LIST_NOTICE_ICON) / 2,
                   UI_LIST_NOTICE_ICON_Y);
    lv_obj_set_style_image_recolor(s_yandex_message_icon, lv_color_hex(UI_COLOR_NOTICE), 0);
    lv_obj_set_style_image_recolor_opa(s_yandex_message_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_yandex_message_icon, LV_OBJ_FLAG_HIDDEN);

    s_yandex_message = lv_label_create(s_yandex_screen);
    lv_label_set_text(s_yandex_message, "");
    lv_obj_set_pos(s_yandex_message, 10, UI_LIST_NOTICE_TEXT_Y);
    lv_obj_set_width(s_yandex_message, UI_CONTENT_W);
    lv_obj_set_style_text_align(s_yandex_message, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_yandex_message, UI_FONT_TITLE, 0);
    lv_obj_set_style_text_color(s_yandex_message, lv_color_hex(UI_COLOR_NOTICE), 0);

    /* Only the screens with room for it keep a hint line: in list mode the
     * rule and the bar have that space, and the two lists it now matches
     * name no keys either. It still carries the passing notice, which is why
     * it is created after the rows rather than beside the status line. */
    s_yandex_hint = lv_label_create(s_yandex_screen);
    lv_obj_set_pos(s_yandex_hint, 12, TFT_HEIGHT - 28);
    lv_obj_set_width(s_yandex_hint, TFT_WIDTH - 24);
    lv_label_set_long_mode(s_yandex_hint, LV_LABEL_LONG_DOT);
    ui_paint(s_yandex_hint, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
    lv_label_set_text(s_yandex_hint, "");
}

/* Draws the station rows. Separate from the update below because setting a
 * label's text restarts its scroll animation: called every pass of the poll
 * loop, the selected row would never finish scrolling its name. */
// The minimal list of waves, from the same window and names as the classic rows.
static void ui_update_min_yandex(int window_top, size_t cursor_row)
{
    if (!ui_min_list_active(&s_min_yandex)) return;
    const int count = (int)s_yandex_list.count;
    char title[64];
    ui_min_source_label(title, sizeof(title), AUDIO_SOURCE_YANDEX, NULL, UI_MIN_SOURCE_SHORT,
                        s_device_settings.language);
    const size_t used = strlen(title);
    snprintf(title + used, sizeof(title) - used, "  ·  %u", (unsigned)count);
    ui_min_list_set_title(&s_min_yandex, title);
    for (size_t row = 0; row < UI_MIN_LIST_ROWS; ++row) {
        const int entry_index = window_top + (int)row;
        yandex_station_t station;
        if (entry_index < 0 || entry_index >= count ||
            !yandex_catalog_station_at((size_t)entry_index, &station)) {
            ui_min_list_set_row(&s_min_yandex, row, &(ui_min_row_t){.state = UI_MIN_ROW_HIDDEN});
            continue;
        }
        char text[YANDEX_STATION_NAME_MAX + 32];
        if (yandex_station_is_artist_wave(station.id)) {
            snprintf(text, sizeof(text), "%s \u00b7 %s", station.name,
                     ui_text(DEVICE_TEXT_ARTIST_WAVE_NOTE));
        } else {
            snprintf(text, sizeof(text), "%s", station.name);
        }
        const ui_min_row_t content = {
            .state = row == cursor_row ? UI_MIN_ROW_SELECTED : UI_MIN_ROW_NORMAL,
            .text = text,
            .dot = (size_t)entry_index == station_list_active_index(&s_yandex_list),
        };
        ui_min_list_set_row(&s_min_yandex, row, &content);
    }
    ui_min_list_set_scroll(&s_min_yandex, s_yandex_list.selected_index, (size_t)count);
}

static void ui_update_yandex_rows(void)
{
    size_t cursor_row = 0U;
    const int count = (int)s_yandex_list.count;
    const int window_top = station_list_window_top(
        &s_yandex_list,
        ui_min_list_active(&s_min_yandex) ? (size_t)UI_MIN_LIST_ROWS : UI_YANDEX_LIST_ROWS,
        &cursor_row);
    bool shown[UI_YANDEX_LIST_ROWS] = {false};
    for (size_t row = 0; row < UI_YANDEX_LIST_ROWS; ++row) {
        const int entry_index = window_top + (int)row;
        yandex_station_t station;
        if (entry_index < 0 || entry_index >= count ||
            !yandex_catalog_station_at((size_t)entry_index, &station)) {
            lv_obj_add_flag(s_yandex_rows[row].box, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        shown[row] = true;
        lv_obj_remove_flag(s_yandex_rows[row].box, LV_OBJ_FLAG_HIDDEN);
        const bool selected = row == cursor_row;
        const bool active = (size_t)entry_index == station_list_active_index(&s_yandex_list);
        lv_obj_set_style_bg_color(s_yandex_rows[row].box,
                                  lv_color_hex(selected ? ui_hex(UI_ROLE_SELECTED)
                                                        : ui_hex(UI_ROLE_GROUND)), 0);
        // The station list's three brightnesses, for the same reason: the
        // cursor takes the accent, the station that is playing is the
        // brightest of the rest, everything else stays muted.
        lv_obj_set_style_text_color(s_yandex_rows[row].box,
                                    lv_color_hex(selected ? ui_hex(UI_ROLE_ACCENT)
                                                 : active ? ui_hex(UI_ROLE_TEXT)
                                                          : ui_hex(UI_ROLE_SECONDARY)), 0);
        // Only the row being pointed at scrolls its full name; a screen of
        // marquees is unreadable, which is the same call the station list made.
        ui_scroller_set_scrolling(&s_yandex_rows[row], selected);
        if (yandex_station_is_artist_wave(station.id)) {
            /* The wheel names such a wave after the artist alone, which reads
             * as the artist's own records. Short, so the name keeps the row. */
            char text[YANDEX_STATION_NAME_MAX + 32];
            snprintf(text, sizeof(text), "%s \u00b7 %s", station.name,
                     ui_text(DEVICE_TEXT_ARTIST_WAVE_NOTE));
            ui_scroller_set_text(&s_yandex_rows[row], text);
        } else {
            ui_scroller_set_text(&s_yandex_rows[row], station.name);
        }
    }
    ui_list_decor_update(&s_yandex_decor, shown, cursor_row, UI_CONTENT_X);
    lv_bar_set_value(s_yandex_progress, station_list_progress_percent(&s_yandex_list),
                     LV_ANIM_OFF);
    ui_list_bar_update(&s_yandex_bar, &s_yandex_list);
    ui_update_min_yandex(window_top, cursor_row);
}

/* Which row is playing, or `count` for none. Asked of the player's own view
 * state rather than remembered here, so the mark follows a station started
 * from the web UI as readily as one started from this screen. */
static size_t ui_yandex_active_index(size_t count)
{
    if (ui_player_state_source(&s_player_ui) != AUDIO_SOURCE_YANDEX) return count;
    const size_t active = ui_player_state_active_item(&s_player_ui);
    return active < count ? active : count;
}

/* The rule and the position bar, which belong to the rows rather than to the
 * screen: under a message saying there are no stations they would be pointing
 * at nothing, and they also step aside for the few seconds a passing notice
 * needs, because the notice is drawn on the line they occupy. */
static void ui_yandex_show_frame(bool shown)
{
    if (shown) {
        lv_obj_remove_flag(s_yandex_rule, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_yandex_progress, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_yandex_rule, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_yandex_progress, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ui_hide_yandex_rows(void)
{
    for (size_t row = 0; row < UI_YANDEX_LIST_ROWS; ++row) {
        lv_obj_add_flag(s_yandex_rows[row].box, LV_OBJ_FLAG_HIDDEN);
    }
    // And their lines and stripe, or the code screen would show a ruled pad.
    const bool none[UI_YANDEX_LIST_ROWS] = {false};
    ui_list_decor_update(&s_yandex_decor, none, UI_YANDEX_LIST_ROWS, UI_CONTENT_X);
    ui_list_bar_hide(&s_yandex_bar);
    ui_yandex_show_frame(false);
    s_yandex_rows_drawn = false;
}

static void ui_yandex_show_notice(const char *text)
{
    s_yandex_notice = text;
    s_yandex_notice_until_ms = ui_tick_get_ms() + UI_YANDEX_NOTICE_MS;
}

static void ui_update_yandex(void)
{
    if (!s_yandex_open) return;
    // Same reason the settings heading is: written once when the screen was
    // built, it kept the language the device started in.
    ui_set_label_text_if_changed(s_yandex_strip.context, ui_text(DEVICE_TEXT_SOURCE_YANDEX));
    const yandex_auth_status_t status = yandex_auth_get_status();
    const yandex_catalog_state_t catalog_state = yandex_catalog_get_state();
    const size_t count = yandex_catalog_count();
    ui_yandex_view_t view;
    ui_yandex_view_build(&status, catalog_state, count, s_device_settings.language, &view);

    s_yandex_mode = view.mode;

    /* A transient answer to a press - "that button does nothing yet" - takes
     * the hint line for a few seconds, because there is nowhere else on this
     * screen that a message belongs while the rows fill it. */
    const uint32_t now_ms = ui_tick_get_ms();
    const bool notice_live = s_yandex_notice != NULL &&
                             (int32_t)(s_yandex_notice_until_ms - now_ms) > 0;
    if (!notice_live) s_yandex_notice = NULL;

    const bool message = view.mode == UI_YANDEX_MODE_MESSAGE;
    /* Two places one sentence can go. While the account is being linked it is
     * a caption above the code; with nothing to list it is the whole point of
     * the screen, and takes the shape the file browser gives that case. */
    ui_set_label_text_if_changed(s_yandex_status, message ? "" : view.status);
    ui_set_label_text_if_changed(s_yandex_message, message ? view.status : "");
    if (message) {
        lv_obj_remove_flag(s_yandex_message_icon, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_yandex_message_icon, LV_OBJ_FLAG_HIDDEN);
    }
    /* The keys are named only where there is room to name them. In list mode
     * the line belongs to the rule and the bar, the way it does on the other
     * two lists - so nothing is said there unless something went wrong. */
    const bool list = view.mode == UI_YANDEX_MODE_LIST;
    /* A sentence with nothing to list under it - loading, no network - takes
     * the rows' place; while the account is being linked the place is
     * cleared, and the code, its caption and the address stand over it. */
    if (ui_min_list_active(&s_min_yandex)) {
        char title[64];
        ui_min_source_label(title, sizeof(title), AUDIO_SOURCE_YANDEX, NULL, UI_MIN_SOURCE_SHORT,
                            s_device_settings.language);
        ui_min_list_set_title(&s_min_yandex, title);
        ui_min_list_set_message(&s_min_yandex, message ? view.status
                                               : view.mode == UI_YANDEX_MODE_PAIRING ? ""
                                                                                     : NULL);
        // The caption is only the code's: over the rows it would cover one.
        ui_min_set_hidden(s_yandex_status, view.mode != UI_YANDEX_MODE_PAIRING);
    }
    ui_set_label_text_if_changed(s_yandex_hint, notice_live ? s_yandex_notice
                                                : list      ? ""
                                                            : view.hint);

    if (view.show_code) {
        ui_set_label_text_if_changed(s_yandex_code, view.code);
        ui_set_label_text_if_changed(s_yandex_url, view.url);
        ui_set_label_text_if_changed(s_yandex_countdown, view.countdown);
        lv_obj_remove_flag(s_yandex_code_panel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_yandex_code_panel, LV_OBJ_FLAG_HIDDEN);
    }

    if (!list) {
        if (s_yandex_rows_drawn) ui_hide_yandex_rows();
        return;
    }
    ui_yandex_show_frame(!notice_live);
    /* The station that is playing, not "none". Passing the count here - which
     * is what this call used to do - overwrote the active row the moment the
     * screen was opened, so the mark ui_show_yandex sets survived exactly one
     * pass of the poll loop and the playing station looked like any other. */
    (void)station_list_sync_counts(&s_yandex_list, count, ui_yandex_active_index(count));
    const unsigned int revision = yandex_catalog_revision();
    const size_t selected = station_list_selected_index(&s_yandex_list);
    const size_t drawn_active = station_list_active_index(&s_yandex_list);
    if (s_yandex_rows_drawn && revision == s_yandex_drawn_revision &&
        selected == s_yandex_drawn_selected && count == s_yandex_drawn_count &&
        drawn_active == s_yandex_drawn_active) {
        return;
    }
    s_yandex_drawn_revision = revision;
    s_yandex_drawn_selected = selected;
    s_yandex_drawn_count = count;
    s_yandex_drawn_active = drawn_active;
    s_yandex_rows_drawn = true;
    ui_update_yandex_rows();
}

static void ui_show_yandex(void)
{
    ws_mode(WS_GREEN);
    s_yandex_open = true;
    s_yandex_notice = NULL;
    ui_hide_yandex_rows();
    /* Opening the screen with no account starts the exchange straight away:
     * the alternative is a screen that says "not linked" and needs a second
     * press to do the only thing it offers. */
    if (!yandex_auth_is_authorized()) {
        (void)yandex_auth_begin();
    } else {
        /* Fetched on every visit rather than cached for the session: the
         * dashboard is personalised and the device may have been sitting on
         * this screen's stale copy for days. It costs one request, and an
         * answer that changed nothing does not disturb the rows. */
        const size_t count = yandex_catalog_count();
        /* Opened over a playing station - the double click from the player -
         * the cursor starts on it and the row is marked, the same thing the
         * radio list does. Opened from the home screen there is nothing here
         * to point at yet. */
        const size_t active = ui_yandex_active_index(count);
        station_list_init(&s_yandex_list, count, active < count ? active : 0U, active);
        (void)yandex_catalog_request_refresh();
    }
    /* Starts the return timer, and starts it here rather than only on the
     * first turn of the knob: a screen opened by accident has to find its own
     * way back too. */
    station_list_note_activity(&s_yandex_list, ui_tick_get_ms());
    ui_update_yandex();
    lv_screen_load(s_yandex_screen);
}

static void ui_close_yandex(void)
{
    ws_mode(WS_BASE);
    if (!s_yandex_open) return;
    /* Leaving the screen abandons an unfinished attempt rather than leaving a
     * task polling for a code nobody can see any more. */
    (void)yandex_auth_cancel();
    s_yandex_start_row = PLAYER_ITEM_NONE;
    s_yandex_open = false;
    /* Back to whatever this screen was opened over. Opened from the home
     * screen the view is still MENU and this loads it; opened with a double
     * click from a playing station it is SOURCE, and dropping to the menu
     * there would throw away the player screen the user was on - and leave the
     * view state saying "player" while the menu is drawn, which binds every
     * button to the wrong screen. */
    ui_render_player_state();
}

/* The list belonging to `source`. Yandex has a screen of its own - its rows
 * are fetched from the account rather than read from the catalog file - so
 * the double click that opens a list has to pick between the two. */
static void ui_open_source_list(audio_source_t source)
{
    ws_mode(WS_GREEN);
    if (source == AUDIO_SOURCE_YANDEX) {
        ui_show_yandex();
        return;
    }
    ui_show_station_list();
}

/* The like key's two gestures, resolved against the mark the track carries.
 *
 * A double press asks for the rejection. A single one normally asks for the
 * like - but on a track already rejected it takes that back instead, because
 * this is the only key on the box that can and turning a rejection straight
 * into a like is not a gesture anybody made. Which is why this reads the
 * snapshot rather than sending a fixed command: the same press means two
 * different things depending on what the track is already marked with. */
static void ui_submit_like_press(bool double_press)
{
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    player_command_t command = {
        .kind = PLAYER_COMMAND_TOGGLE_LIKE,
        .source = AUDIO_SOURCE_YANDEX,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (double_press || snapshot.track_disliked) {
        command.kind = PLAYER_COMMAND_TOGGLE_DISLIKE;
    }
    (void)ui_submit_player_command(&command);
}

/* The touch strip's buttons, one per mark and sent as named: the key's single
 * press has to read the track's mark to know which it means, a button does
 * not. */
static void ui_submit_rating(player_command_kind_t kind)
{
    const player_command_t command = {
        .kind = kind,
        .source = AUDIO_SOURCE_YANDEX,
        .item_index = PLAYER_ITEM_NONE,
    };
    (void)ui_submit_player_command(&command);
}

static void ui_settings_change_selected(void)
{
    const ui_settings_row_id_t selected = ui_settings_model_selected(&s_settings_model);
    bool changed = false;
    switch (selected) {
    case UI_SETTINGS_ROW_LANGUAGE_FIELD:
        changed = device_settings_set_language(
            &s_device_settings,
            s_device_settings.language == DEVICE_LANGUAGE_EN ? DEVICE_LANGUAGE_RU : DEVICE_LANGUAGE_EN);
        break;
    case UI_SETTINGS_ROW_HOME_SCREEN_FIELD:
        changed = device_settings_set_home_screen(
            &s_device_settings,
            s_device_settings.home_screen == DEVICE_HOME_SCREEN_FEED ?
                DEVICE_HOME_SCREEN_TEXT : DEVICE_HOME_SCREEN_FEED);
        break;
    case UI_SETTINGS_ROW_SCROLL_FIELD:
        changed = device_settings_set_scroll(&s_device_settings,
                                             s_device_settings.scroll == DEVICE_SCROLL_LEFT
                                                 ? DEVICE_SCROLL_BOUNCE
                                                 : DEVICE_SCROLL_LEFT);
        break;
    case UI_SETTINGS_ROW_BUFFER_FIELD:
        changed = device_settings_set_buffer_view(
            &s_device_settings,
            s_device_settings.buffer_view == DEVICE_BUFFER_VIEW_GRAPH
                ? DEVICE_BUFFER_VIEW_TEXT
                : DEVICE_BUFFER_VIEW_GRAPH);
        /* The strip starts empty whichever way the switch went: coming back to
         * one holding a station that stopped being watched minutes ago says
         * nothing about the one playing now. */
        if (changed) ui_buffer_graph_reset(&s_buffer_graph, ui_tick_get_ms());
        break;
    case UI_SETTINGS_ROW_AUTOPLAY_FIELD:
        changed = device_settings_set_autoplay(&s_device_settings,
                                               !s_device_settings.autoplay);
        break;
    case UI_SETTINGS_ROW_FILES_END_FIELD:
        // Stop, start over, next folder, and round again.
        changed = device_settings_set_files_end(
            &s_device_settings,
            s_device_settings.files_end == DEVICE_FILES_END_STOP     ? DEVICE_FILES_END_REPEAT
            : s_device_settings.files_end == DEVICE_FILES_END_REPEAT ? DEVICE_FILES_END_NEXT_FOLDER
                                                                     : DEVICE_FILES_END_STOP);
        if (changed) ui_apply_files_end();
        break;
    case UI_SETTINGS_ROW_YANDEX_FIELD:
        changed = device_settings_set_yandex_music(&s_device_settings,
                                                   !s_device_settings.yandex_music);
        if (changed) ui_apply_source_visibility();
        break;
    case UI_SETTINGS_ROW_DLNA_FIELD:
        changed = device_settings_set_dlna(&s_device_settings, !s_device_settings.dlna);
        if (changed) ui_apply_source_visibility();
        break;
    case UI_SETTINGS_ROW_BT_OUTPUT_FIELD:
        changed = device_settings_set_bt_output(&s_device_settings, !s_device_settings.bt_output);
        if (changed) ui_apply_bt_output();
        break;
    case UI_SETTINGS_ROW_WEATHER_FIELD:
        /* Off, or back to the service the page chose. The task is told the
         * way the page's changes tell it, so the strip follows within
         * seconds rather than at the next quarter hour. */
        changed = device_settings_set_weather_enabled(
            &s_device_settings, s_device_settings.weather_provider == DEVICE_WEATHER_OFF);
        if (changed) weather_apply(&s_device_settings);
        break;
    case UI_SETTINGS_ROW_SCREENSAVER_FIELD:
        /* Six in a ring, the way a click cycles every other choice - five
         * while the weather is off. Its wait and its idle level are on the
         * page. */
        changed = device_settings_set_screensaver(
            &s_device_settings, device_settings_next_screensaver(&s_device_settings));
        break;
    case UI_SETTINGS_ROW_FLIP_VERTICAL_FIELD:
        changed = device_settings_set_flip_vertical(&s_device_settings,
                                                    !s_device_settings.flip_vertical);
        if (changed) ui_apply_display_rotation();
        break;
    case UI_SETTINGS_ROW_FLIP_HORIZONTAL_FIELD:
        changed = device_settings_set_flip_horizontal(&s_device_settings,
                                                      !s_device_settings.flip_horizontal);
        if (changed) ui_apply_display_rotation();
        break;
    case UI_SETTINGS_ROW_INVERT_COLORS_FIELD:
        changed = device_settings_set_invert_colors(&s_device_settings,
                                                    !s_device_settings.invert_colors);
        /* Unlike a mirror this reaches the glass whole and at once: nothing
         * to invalidate. */
        if (changed) (void)board_display_set_invert(s_device_settings.invert_colors);
        break;
    case UI_SETTINGS_ROW_LOUDNESS_FIELD:
        // Round the four, off included: one click from strong is off again.
        changed = device_settings_set_loudness(
            &s_device_settings, (s_device_settings.loudness + 1U) % (DEVICE_LOUDNESS_STRONG + 1U));
        if (changed) ui_apply_tone();
        break;
    case UI_SETTINGS_ROW_LOUDNESS_TREBLE_FIELD:
        changed = device_settings_set_loudness_treble(&s_device_settings,
                                                      !s_device_settings.loudness_treble);
        if (changed) ui_apply_tone();
        break;
    case UI_SETTINGS_ROW_LEVEL_NORMALIZE_FIELD:
        changed = device_settings_set_level_normalize(&s_device_settings,
                                                      !s_device_settings.level_normalize);
        if (changed) ui_apply_tone();
        break;
    case UI_SETTINGS_ROW_SOFT_START_FIELD:
        changed = device_settings_set_soft_start(&s_device_settings,
                                                 !s_device_settings.soft_start);
        if (changed) ui_apply_tone();
        break;
    case UI_SETTINGS_ROW_SPDIF_OUTPUT_FIELD:
        changed = device_settings_set_spdif_output(&s_device_settings,
                                                   !s_device_settings.spdif_output);
        if (changed) ui_apply_audio_output();
        break;
    case UI_SETTINGS_ROW_THEME_FIELD:
        /* Round the three. Custom is on the ring even before anyone has set
         * its colours: they start as the standard ones, so it is never a
         * stop that shows nothing. And it is the one way back from a custom
         * theme that cannot be read - the presets do not depend on it. */
        if (s_built_style == DEVICE_STYLE_MINIMAL) {
            // The minimal style's own two, and no contrast among them.
            changed = device_settings_set_min_theme(
                &s_device_settings, s_device_settings.min_theme == DEVICE_THEME_CUSTOM
                                        ? DEVICE_THEME_STANDARD
                                        : DEVICE_THEME_CUSTOM);
        } else {
            changed = device_settings_set_theme(
                &s_device_settings,
                (device_theme_t)((s_device_settings.theme + 1) % (DEVICE_THEME_CUSTOM + 1)));
        }
        if (changed) ui_apply_theme();
        break;
    case UI_SETTINGS_ROW_STYLE_FIELD:
        changed = device_settings_set_style(&s_device_settings,
                                            s_device_settings.style == DEVICE_STYLE_MINIMAL
                                                ? DEVICE_STYLE_STANDARD
                                                : DEVICE_STYLE_MINIMAL);
        break;
    default:
        return;
    }
    /* Back to the style the screens are in, the note goes again: there is
     * nothing left for a restart to change. */
    lv_label_set_text(s_settings_notice,
                      !changed ? ui_text(DEVICE_TEXT_SETTINGS_WRITE_FAILED)
                      : s_device_settings.style != s_built_style
                          ? ui_text(DEVICE_TEXT_STYLE_AFTER_RESTART)
                          : "");
    // Whatever the card said, this task's copy is what the web has to show.
    if (changed) device_settings_publish(&s_device_settings);
}

/* One detent of brightness, wherever the detent came from: the settings row
 * below and the quick panel both end up here, because the deferred save is the
 * part that must not be written twice. */
static void ui_brightness_step(int direction)
{
    if (ui_auto_backlight_leads()) return;
    const int next = ui_settings_brightness_step((int)s_device_settings.brightness, direction);
    if (next == (int)s_device_settings.brightness) return;
    /* Straight to the panel, saved later. Writing settings.csv per detent is
     * the same read-modify-write that made the volume knob queue up clicks,
     * and here the lag would be visible as well as felt. */
    s_device_settings.brightness = (unsigned char)next;
    ui_backlight_apply(s_device_settings.brightness);
    s_brightness_save_pending = true;
    s_brightness_changed_ms = ui_tick_get_ms();
    device_settings_publish(&s_device_settings);
}

/* Written per detent, unlike the brightness: nothing on the screen follows
 * this value while it is turned, so there is no lag to hide, and a step of
 * twenty is twenty writes at most. */
static void ui_volume_step_setting_step(int direction)
{
    const int next = ui_settings_volume_step_step(ui_encoder_volume_step(), direction);
    if (next == ui_encoder_volume_step()) return;
    const bool changed = device_settings_set_volume_step(&s_device_settings, (unsigned char)next);
    lv_label_set_text(s_settings_notice,
                      changed ? "" : ui_text(DEVICE_TEXT_SETTINGS_WRITE_FAILED));
    if (changed) device_settings_publish(&s_device_settings);
}

/* A tone control, a decibel a detent: to the board at once so the turn is
 * heard as it is made, to the card once it settles. */
static void ui_tone_setting_step(bool bass, int direction)
{
    signed char *const field = bass ? &s_device_settings.tone_bass : &s_device_settings.tone_treble;
    const int next = ui_settings_tone_step((int)*field, direction);
    if (next == (int)*field) return;
    *field = (signed char)next;
    ui_apply_tone();
    s_tone_save_pending = true;
    s_tone_changed_ms = ui_tick_get_ms();
    device_settings_publish(&s_device_settings);
}

/* The FM level, a decibel a detent. Written per detent like the volume step:
 * at most eighteen writes, and the player hears it from its next block. */
static void ui_fm_gain_setting_step(int direction)
{
    const int now = (int)s_device_settings.fm_gain;
    const int next = ui_settings_fm_gain_step(now, direction);
    if (next == now) return;
    const bool changed = device_settings_set_fm_gain(&s_device_settings, next);
    lv_label_set_text(s_settings_notice,
                      changed ? "" : ui_text(DEVICE_TEXT_SETTINGS_WRITE_FAILED));
    if (!changed) return;
    ui_apply_tone();
    device_settings_publish(&s_device_settings);
}

/* The balance, a step a detent, written per detent like the FM level. */
static void ui_balance_setting_step(int direction)
{
    const int now = (int)s_device_settings.balance;
    const int next = ui_settings_balance_step(now, direction);
    if (next == now) return;
    const bool changed = device_settings_set_balance(&s_device_settings, next);
    lv_label_set_text(s_settings_notice,
                      changed ? "" : ui_text(DEVICE_TEXT_SETTINGS_WRITE_FAILED));
    if (!changed) return;
    ui_apply_tone();
    device_settings_publish(&s_device_settings);
}

/* The number fields. Separate from ui_settings_change_selected() because a
 * click and a detent mean different things here: the click only decides who
 * the knob belongs to, and this is the turn that moves the value. */
static void ui_settings_change_number(int direction)
{
    const ui_settings_row_id_t selected = ui_settings_model_selected(&s_settings_model);
    if (selected == UI_SETTINGS_ROW_VOLUME_STEP_FIELD) {
        ui_volume_step_setting_step(direction);
        return;
    }
    if (selected == UI_SETTINGS_ROW_TONE_BASS_FIELD ||
        selected == UI_SETTINGS_ROW_TONE_TREBLE_FIELD) {
        ui_tone_setting_step(selected == UI_SETTINGS_ROW_TONE_BASS_FIELD, direction);
        return;
    }
    if (selected == UI_SETTINGS_ROW_FM_GAIN_FIELD) {
        ui_fm_gain_setting_step(direction);
        return;
    }
    if (selected == UI_SETTINGS_ROW_BALANCE_FIELD) {
        ui_balance_setting_step(direction);
        return;
    }
    if (selected != UI_SETTINGS_ROW_BRIGHTNESS_FIELD) {
        return;
    }
    ui_brightness_step(direction);
}

static void ui_create_station_list_screen(void)
{
    s_station_list_screen = lv_obj_create(NULL);
    ui_paint(s_station_list_screen, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_border_width(s_station_list_screen, 0, 0);
    lv_obj_set_style_pad_all(s_station_list_screen, 0, 0);
    // Set once here rather than on each label: text_font is inherited in LVGL,
    // so this covers every label on the screen including any added later. The
    // default font has no Cyrillic and renders it as empty boxes, which is a
    // mistake that only shows up when a label first receives Russian text.
    lv_obj_set_style_text_font(s_station_list_screen, UI_FONT_BODY, 0);
    ui_status_strip_create(s_station_list_screen, &s_list_strip, "");
    /* The heading moves into the strip's left slot instead of taking a line of
     * its own - which is where the room for the rule and the position bar came
     * from, without giving up a row of the list. */
    s_station_list_title = s_list_strip.context;

    s_station_list_rule = lv_obj_create(s_station_list_screen);
    lv_obj_set_pos(s_station_list_rule, 10, UI_LIST_RULE_Y);
    lv_obj_set_size(s_station_list_rule, UI_CONTENT_W, 1);
    ui_paint(s_station_list_rule, UI_PAINT_BG, UI_ROLE_RULE, 0);
    lv_obj_set_style_border_width(s_station_list_rule, 0, 0);
    lv_obj_set_style_pad_all(s_station_list_rule, 0, 0);
    lv_obj_clear_flag(s_station_list_rule, LV_OBJ_FLAG_SCROLLABLE);

    // Same shape and colours as the track bar on the player screen: a thin
    // full-width line whose filled part is the accent.
    s_station_list_progress = lv_bar_create(s_station_list_screen);
    lv_obj_set_pos(s_station_list_progress, 10, UI_LIST_PROGRESS_Y);
    lv_obj_set_size(s_station_list_progress, UI_CONTENT_W, 4);
    lv_bar_set_range(s_station_list_progress, 0, 100);
    lv_obj_set_style_radius(s_station_list_progress, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(s_station_list_progress, 2, LV_PART_INDICATOR);
    ui_paint(s_station_list_progress, UI_PAINT_BG, UI_ROLE_TRACK, LV_PART_MAIN);
    ui_paint(s_station_list_progress, UI_PAINT_BG, UI_ROLE_ACCENT, LV_PART_INDICATOR);
    for (size_t row = 0; row < UI_STATION_LIST_MAX_ROWS; ++row) {
        /* The box is the row, and its width is the panel's - not a 300 typed
         * when there was only one panel. It is what the marquee measures
         * itself against: too wide, and a name that overflows the screen is
         * calculated to fit and never travels, while one that does travel
         * stops with its tail still off the edge. */
        s_station_list_rows[row] = ui_scroller_create(s_station_list_screen, UI_CONTENT_X,
                                                     UI_LIST_ROW_Y + (int)row * UI_LIST_ROW_PITCH,
                                                     UI_CONTENT_W, UI_LIST_ROW_H);
        // Bigger than the rest of the screen on purpose: this is the text the
        // user reads from a distance while turning the encoder. The 23 px line
        // it needs is what set the row height and the pitch above.
        lv_obj_set_style_text_font(s_station_list_rows[row].box, UI_FONT_TITLE, 0);
        lv_obj_set_style_pad_left(s_station_list_rows[row].box, 8, 0);
        lv_obj_set_style_pad_top(s_station_list_rows[row].box, 3, 0);
        lv_obj_set_style_radius(s_station_list_rows[row].box, 3, 0);
    }
    /* Created after every row, so each mark is drawn over the row background
     * rather than under it - LVGL paints children in creation order, and the
     * rows are opaque. */
    for (size_t row = 0; row < UI_STATION_LIST_MAX_ROWS; ++row) {
        s_station_list_icons[row] = lv_label_create(s_station_list_screen);
        // 2 px down from the row: the glyph sits 4 px below the top of its own
        // line box and is 18 px tall, which centres it in the 30 px row.
        // x lines the mark up with where a file's name starts, so the two
        // kinds of row share a left edge instead of stepping in and out.
        lv_obj_set_pos(s_station_list_icons[row], 18,
                       UI_LIST_ROW_Y + (int)row * UI_LIST_ROW_PITCH + 2);
        lv_obj_set_style_text_font(s_station_list_icons[row], UI_FONT_ICON, 0);
        lv_obj_set_style_text_color(s_station_list_icons[row],
                                    lv_color_hex(UI_COLOR_FOLDER), 0);
        // Which glyph a row carries is decided as the row is drawn - a folder
        // and a playlist do not get the same one - so the label starts empty.
        lv_label_set_text(s_station_list_icons[row], "");
        lv_obj_add_flag(s_station_list_icons[row], LV_OBJ_FLAG_HIDDEN);
    }
    /* Same reason as the marks above: created after the rows so it draws over
     * the opaque row background, and at the same left edge and baseline the
     * name would have had without it. */
    for (size_t row = 0; row < UI_STATION_LIST_MAX_ROWS; ++row) {
        s_station_list_numbers[row] = lv_label_create(s_station_list_screen);
        /* The whole column, not just the digits, and opaque in the row's own
         * colour. A scrolling name travels left out of the box's padding and
         * LVGL clips it at the box edge, not at the padding - so without
         * something solid over the column the text slides across the number
         * and the two are read together. This is that something: same left
         * edge and same corner radius as the row, so it disappears into it. */
        lv_obj_set_pos(s_station_list_numbers[row], UI_CONTENT_X,
                       UI_LIST_ROW_Y + (int)row * UI_LIST_ROW_PITCH);
        lv_obj_set_size(s_station_list_numbers[row], 8 + UI_LIST_NUMBER_W, UI_LIST_ROW_H);
        lv_obj_set_style_pad_left(s_station_list_numbers[row], 8, 0);
        lv_obj_set_style_pad_top(s_station_list_numbers[row], 3, 0);
        lv_obj_set_style_radius(s_station_list_numbers[row], 3, 0);
        lv_obj_set_style_bg_opa(s_station_list_numbers[row], LV_OPA_COVER, 0);
        lv_obj_set_style_text_font(s_station_list_numbers[row], UI_FONT_TITLE, 0);
        lv_label_set_text(s_station_list_numbers[row], "");
        lv_obj_add_flag(s_station_list_numbers[row], LV_OBJ_FLAG_HIDDEN);
    }

    ui_list_decor_create(&s_station_list_decor, s_station_list_screen, UI_STATION_LIST_MAX_ROWS,
                         UI_LIST_ROW_Y, UI_LIST_ROW_PITCH, UI_LIST_ROW_H, UI_CONTENT_X + 8,
                         UI_CONTENT_W - 16);

    ui_list_bar_create(&s_station_list_bar, s_station_list_screen);

    /* Created last, after every row, for the same reason the folder marks are:
     * the rows are opaque, and LVGL paints children in creation order. The
     * notice used to be created first and was drawn underneath them - which is
     * how "insert a drive" ended up invisible behind a screen of blank rows. */
    s_station_list_notice_icon = lv_image_create(s_station_list_screen);
    lv_obj_remove_style_all(s_station_list_notice_icon);
    lv_image_set_src(s_station_list_notice_icon, &ui_feed_icon_usb_stick_48);
    lv_obj_set_size(s_station_list_notice_icon, UI_LIST_NOTICE_ICON, UI_LIST_NOTICE_ICON);
    lv_image_set_inner_align(s_station_list_notice_icon, LV_IMAGE_ALIGN_CENTER);
    lv_obj_set_pos(s_station_list_notice_icon, (TFT_WIDTH - UI_LIST_NOTICE_ICON) / 2,
                   UI_LIST_NOTICE_ICON_Y);
    lv_obj_set_style_image_recolor(s_station_list_notice_icon,
                                   lv_color_hex(UI_COLOR_NOTICE), 0);
    lv_obj_set_style_image_recolor_opa(s_station_list_notice_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_station_list_notice_icon, LV_OBJ_FLAG_HIDDEN);

    s_station_list_refused = lv_label_create(s_station_list_screen);
    lv_obj_set_pos(s_station_list_refused, UI_CONTENT_X, UI_LIST_RULE_Y - UI_FONT_BODY_LINE_H - 10);
    lv_obj_set_size(s_station_list_refused, UI_CONTENT_W, UI_FONT_BODY_LINE_H + 8);
    lv_obj_set_style_pad_top(s_station_list_refused, 4, 0);
    lv_obj_set_style_text_align(s_station_list_refused, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_station_list_refused, UI_FONT_BODY, 0);
    lv_obj_set_style_text_color(s_station_list_refused, lv_color_hex(UI_COLOR_NOTICE), 0);
    ui_paint(s_station_list_refused, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_bg_opa(s_station_list_refused, LV_OPA_COVER, 0);
    lv_label_set_text(s_station_list_refused, "");
    lv_obj_add_flag(s_station_list_refused, LV_OBJ_FLAG_HIDDEN);

    s_station_list_notice = lv_label_create(s_station_list_screen);
    lv_label_set_text(s_station_list_notice, "");
    lv_obj_set_pos(s_station_list_notice, 10, UI_LIST_NOTICE_TEXT_Y);
    lv_obj_set_width(s_station_list_notice, UI_CONTENT_W);
    // Centred under the drive, and wrapped rather than ellipsised: the
    // unreadable-drive line is two lines wide and its second half - the format
    // to use - is the half worth reading.
    lv_obj_set_style_text_align(s_station_list_notice, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_station_list_notice, UI_FONT_TITLE, 0);
    lv_obj_set_style_text_color(s_station_list_notice, lv_color_hex(UI_COLOR_NOTICE), 0);
}

static void ui_show_station_list(void);
// Defined with the rest of the scrubbing mode, below the command helpers it
// needs; every way off the player screen has to close the mode first.
static void ui_end_seek(void);
static void ui_end_fm_tune(bool keep);


/* Picks up whatever cover album_art has published.
 *
 * Runs on the poll loop but costs one comparison until the generation moves,
 * which happens once per track at most. The pixels are copied rather than
 * pointed at: LVGL redraws the image whenever the area is invalidated, long
 * after this returns, and the playback task owns the other copy. */
static void ui_update_cover(void)
{
    if (s_source_cover == NULL || s_source_cover_pixels == NULL) return;
    const album_art_status_t status = album_art_status();
    if (status.generation == s_source_cover_generation) return;

    uint16_t width = 0U;
    uint16_t height = 0U;
    const bool shown =
        status.present && album_art_copy(s_source_cover_pixels, ALBUM_ART_PIXELS, &width, &height);
    s_source_cover_generation = status.generation;
    if (!shown) {
        // Back to the placeholder, which is what the tile shows for a file
        // with no cover and for the radio.
        lv_obj_add_flag(s_source_cover, LV_OBJ_FLAG_HIDDEN);
        if (s_source_art_note != NULL) {
            lv_obj_clear_flag(s_source_art_note, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    if (s_source_art_note != NULL) {
        lv_obj_add_flag(s_source_art_note, LV_OBJ_FLAG_HIDDEN);
    }

    s_source_cover_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_source_cover_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_source_cover_dsc.header.w = width;
    s_source_cover_dsc.header.h = height;
    s_source_cover_dsc.header.stride = (uint32_t)width * sizeof(uint16_t);
    s_source_cover_dsc.data_size = (uint32_t)width * height * sizeof(uint16_t);
    s_source_cover_dsc.data = (const uint8_t *)s_source_cover_pixels;
    // Re-set even when the pointer has not changed: this is what makes LVGL
    // re-read the header, and the size in it changes with the picture.
    lv_image_set_src(s_source_cover, &s_source_cover_dsc);
    /* Centred on the tile. A picture that is not square is fitted inside the
     * square rather than stretched to it, so the margins are uneven. */
    lv_obj_set_pos(s_source_cover, UI_SRC_ART_X + (int)(UI_SRC_ART_SIZE - width) / 2,
                   UI_SRC_ART_Y + (int)(UI_SRC_ART_SIZE - height) / 2);
    lv_obj_clear_flag(s_source_cover, LV_OBJ_FLAG_HIDDEN);
}

static void ui_create_source_screen(void)
{
    s_source_screen = lv_obj_create(NULL);
    ui_paint(s_source_screen, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_border_width(s_source_screen, 0, 0);
    lv_obj_set_style_pad_all(s_source_screen, 0, 0);
    // Set once here rather than on each label: text_font is inherited in LVGL,
    // so this covers every label on the screen including any added later. The
    // default font has no Cyrillic and renders it as empty boxes, which is a
    // mistake that only shows up when a label first receives Russian text.
    lv_obj_set_style_text_font(s_source_screen, UI_FONT_BODY, 0);

    ui_status_strip_create(s_source_screen, &s_source_strip, "");

    // Stands in for a cover the track does not carry. A note on a tile keeps
    // the composition; an empty square would read as a fault.
    s_source_art = lv_obj_create(s_source_screen);
    lv_obj_set_pos(s_source_art, UI_SRC_ART_X, UI_SRC_ART_Y);
    lv_obj_set_size(s_source_art, UI_SRC_ART_SIZE, UI_SRC_ART_SIZE);
    ui_paint(s_source_art, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_source_art, LV_OPA_COVER, 0);
    ui_paint(s_source_art, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_source_art, 1, 0);
    lv_obj_set_style_radius(s_source_art, 3, 0);
    lv_obj_set_style_pad_all(s_source_art, 0, 0);
    lv_obj_clear_flag(s_source_art, LV_OBJ_FLAG_SCROLLABLE);

    /* An A8 bitmap and not a glyph in the display face. The face stops at
     * Montserrat 48, which LVGL ships nothing larger than, so on the 480x320
     * panel the note stayed the size it had been drawn at for a 96 px tile
     * while the tile around it grew to 160. The size is the shape file's now,
     * and the colour is the recolour LVGL blends an alpha-only image with -
     * the same mechanism the carousel dims its neighbours through. */
    s_source_art_note = lv_image_create(s_source_art);
    lv_image_set_src(s_source_art_note, &UI_SRC_ART_NOTE(UI_SRC_ART_NOTE_PX));
    ui_paint(s_source_art_note, UI_PAINT_RECOLOR, UI_ROLE_ART_NOTE, 0);
    lv_obj_set_style_image_recolor_opa(s_source_art_note, LV_OPA_COVER, 0);
    lv_obj_center(s_source_art_note);

    // Created here and left empty: it is given a source the first time a file
    // with a cover is opened, and hidden again whenever there is none.
    s_source_cover = lv_image_create(s_source_screen);
    lv_obj_add_flag(s_source_cover, LV_OBJ_FLAG_HIDDEN);

    // Every one of these gets an explicit height of exactly one line. Without
    // it LV_LABEL_LONG_DOT wraps to a second line before it considers
    // shortening, and a long station name grew downwards over the codec row.
    s_source_title = ui_scroller_create(s_source_screen, UI_SRC_TEXT_X, UI_SRC_ROW_TITLE,
                                        UI_SRC_TITLE_W, UI_SRC_LINE_H);
    ui_paint(s_source_title.box, UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);
    ui_scroller_set_scrolling(&s_source_title, true);

    s_source_detail = ui_scroller_create(s_source_screen, UI_SRC_TEXT_X, UI_SRC_ROW_TRACK,
                                        UI_SRC_TEXT_W, UI_SRC_TRACK_H);
    lv_obj_set_style_text_font(s_source_detail.box, UI_FONT_TITLE, 0);
    ui_paint(s_source_detail.box, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    /* The track name always travels when it is too long - unlike a list row,
     * there is nothing else on this screen competing for the eye. */
    ui_scroller_set_scrolling(&s_source_detail, true);

    s_source_fm_digits = lv_label_create(s_source_screen);
    lv_obj_set_pos(s_source_fm_digits, UI_SRC_TEXT_X, UI_SRC_ROW_TITLE);
    lv_obj_set_size(s_source_fm_digits, UI_SRC_TEXT_W, UI_SRC_FM_DIGITS_PX);
    lv_obj_set_style_text_font(s_source_fm_digits, UI_FONT_FM_DIGITS, 0);
    // Not LVGL's "Text": the face has no letters, and each would be a box.
    lv_label_set_text(s_source_fm_digits, "");
    ui_paint(s_source_fm_digits, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_long_mode(s_source_fm_digits, LV_LABEL_LONG_CLIP);
    lv_obj_add_flag(s_source_fm_digits, LV_OBJ_FLAG_HIDDEN);
#if UI_SRC_TEXT_CENTRED
    lv_obj_set_style_text_align(s_source_fm_digits, LV_TEXT_ALIGN_CENTER, 0);
#endif

    s_source_artist = lv_label_create(s_source_screen);
    lv_obj_set_pos(s_source_artist, UI_SRC_TEXT_X, UI_SRC_ROW_ARTIST);
    lv_obj_set_size(s_source_artist, UI_SRC_TEXT_W, UI_SRC_LINE_H);
    lv_label_set_long_mode(s_source_artist, LV_LABEL_LONG_DOT);
    ui_paint(s_source_artist, UI_PAINT_TEXT, UI_ROLE_ARTIST, 0);

    // Shares the performer row rather than getting one of its own: the two are
    // never both set, and a separate row would have to come out of the codec
    // line - which is where it used to land, on top of it.
    s_source_status = lv_label_create(s_source_screen);
    lv_obj_set_pos(s_source_status, UI_SRC_TEXT_X, UI_SRC_ROW_ARTIST);
    lv_obj_set_size(s_source_status, UI_SRC_TEXT_W, UI_SRC_LINE_H);
    lv_label_set_long_mode(s_source_status, LV_LABEL_LONG_DOT);
    ui_paint(s_source_status, UI_PAINT_TEXT, UI_ROLE_DIM, 0);

#if UI_SRC_TEXT_CENTRED
    /* Centred as a column under a centred cover. A layout that reads the three
     * rows down their left edge beside the tile sets nothing. */
    s_source_title.centred = true;
    lv_obj_set_style_text_align(s_source_artist, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_align(s_source_status, LV_TEXT_ALIGN_CENTER, 0);
    s_source_detail.centred = true;
#endif

    /* Not centred with the three rows below, on either panel: here it is a
     * column of readings against the left margin, there a line under the
     * performer that starts where the performer does. */
    s_source_stream = lv_label_create(s_source_screen);
    lv_obj_set_pos(s_source_stream, UI_SRC_STREAM_X, UI_SRC_STREAM_Y);
    lv_obj_set_size(s_source_stream, UI_SRC_STREAM_W, UI_SRC_STREAM_H);
    lv_label_set_long_mode(s_source_stream, LV_LABEL_LONG_DOT);
    ui_paint(s_source_stream, UI_PAINT_TEXT, UI_ROLE_DIM, 0);

#if UI_SRC_SOURCE_ROW
    /* Grey frames and marks, the lit one's frame and mark in its own colour with
     * nothing filled in between. The colour is the state's, so lighting a
     * frame swaps no style. Filled in, and shown, by ui_update_source_row(). */
    for (unsigned slot = 0U; slot < UI_SRC_SOURCE_MAX; ++slot) {
        lv_obj_t *box = lv_obj_create(s_source_screen);
        lv_obj_set_pos(box, UI_SRC_SOURCE_X + (int32_t)slot * UI_SRC_SOURCE_PITCH,
                       UI_SRC_SOURCE_Y);
        lv_obj_set_size(box, UI_SRC_SOURCE_W, UI_SRC_SOURCE_H);
        lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(box, UI_SRC_SOURCE_QUIET ? 0 : 1, 0);
        lv_obj_set_style_border_width(box, 1, LV_STATE_CHECKED);
        lv_obj_set_style_radius(box, 3, 0);
        lv_obj_set_style_pad_all(box, 0, 0);
        ui_paint(box, UI_PAINT_BORDER, UI_ROLE_DIM, 0);
        ui_paint(box, UI_PAINT_BORDER, UI_ROLE_SOURCE, LV_STATE_CHECKED);
        lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_t *mark = lv_image_create(box);
        ui_paint(mark, UI_PAINT_RECOLOR, UI_SRC_SOURCE_QUIET ? UI_ROLE_FEED_FAR : UI_ROLE_DIM, 0);
        ui_paint(mark, UI_PAINT_RECOLOR, UI_ROLE_SOURCE, LV_STATE_CHECKED);
        lv_obj_set_style_image_recolor_opa(mark, LV_OPA_COVER, 0);
        lv_obj_center(mark);
        s_source_row_box[slot] = box;
        s_source_row_mark[slot] = mark;
        s_source_row_source[slot] = AUDIO_SOURCE_NONE;
    }
#endif

    ui_create_fm_marks();

    /* Brighter than the meter's own unlit blocks, which looks backwards for a
     * divider until you remember it is one pixel tall: a hairline loses far
     * more perceived contrast than a solid block of the same colour, and at
     * the track colour these were there in principle and invisible in
     * practice. */
    lv_obj_t *rule_top = lv_obj_create(s_source_screen);
    lv_obj_set_pos(rule_top, UI_SRC_BODY_X, UI_SRC_RULE_TOP);
    lv_obj_set_size(rule_top, UI_SRC_BODY_W, 1);
    ui_paint(rule_top, UI_PAINT_BG, UI_ROLE_RULE, 0);
    lv_obj_set_style_border_width(rule_top, 0, 0);
    lv_obj_set_style_pad_all(rule_top, 0, 0);
    lv_obj_clear_flag(rule_top, LV_OBJ_FLAG_SCROLLABLE);

    for (size_t channel = 0; channel < 2U; ++channel) {
        for (size_t segment = 0; segment < UI_VU_SEGMENTS; ++segment) {
            lv_obj_t *block = lv_obj_create(s_source_screen);
            lv_obj_set_size(block, UI_VU_SEGMENT_W, UI_SRC_VU_BLOCK_H);
            lv_obj_set_pos(block,
                           UI_SRC_VU_X + (int)segment * (UI_VU_SEGMENT_W + UI_VU_SEGMENT_GAP),
                           UI_SRC_VU_Y + (int)channel * UI_SRC_VU_PITCH);
            lv_obj_set_style_border_width(block, 0, 0);
            lv_obj_set_style_radius(block, 1, 0);
            lv_obj_set_style_pad_all(block, 0, 0);
            // Scrolling is on by default for lv_obj and would let these tiny
            // blocks take the encoder's input away from the screen.
            lv_obj_clear_flag(block, LV_OBJ_FLAG_SCROLLABLE);
            s_source_vu[channel][segment] = block;
        }
        lv_obj_t *mark = lv_label_create(s_source_screen);
        lv_label_set_text(mark, channel == 0U ? "L" : "R");
#if UI_SRC_VU_MARK_SMALL
        lv_obj_set_style_text_font(mark, &ui_font_vu_marks_9, 0);
#endif
        lv_obj_set_pos(mark, UI_SRC_BODY_X + 2,
                       UI_SRC_VU_Y + (channel == 0U ? UI_SRC_VU_MARK_L_DY : UI_SRC_VU_MARK_R_DY));
        ui_paint(mark, UI_PAINT_TEXT, UI_ROLE_DIM, 0);
#if UI_SRC_SOURCE_FM_MOVES
        s_source_vu_mark[channel] = mark;
#endif
    }

    lv_obj_t *rule_bottom = lv_obj_create(s_source_screen);
    lv_obj_set_pos(rule_bottom, UI_SRC_BODY_X, UI_SRC_RULE_BOTTOM);
    lv_obj_set_size(rule_bottom, UI_SRC_BODY_W, 1);
    ui_paint(rule_bottom, UI_PAINT_BG, UI_ROLE_RULE, 0);
    lv_obj_set_style_border_width(rule_bottom, 0, 0);
    lv_obj_set_style_pad_all(rule_bottom, 0, 0);
    lv_obj_clear_flag(rule_bottom, LV_OBJ_FLAG_SCROLLABLE);
#if UI_SRC_SOURCE_FM_MOVES
    s_source_rule_top = rule_top;
    s_source_rule_bottom = rule_bottom;
#endif

    /* Track position. Sits under the bottom rule rather than in the footer
     * row: it belongs to what is playing, not to the system readouts beside
     * it, and a full-width line reads as a distance travelled in a way a short
     * one squeezed between two labels does not. Hidden for radio, which has no
     * end to be a fraction of. */
    s_source_progress = lv_obj_create(s_source_screen);
    lv_obj_set_pos(s_source_progress, UI_SRC_BODY_X, UI_SRC_PROGRESS_Y);
    lv_obj_set_size(s_source_progress, UI_SRC_BODY_W, UI_SRC_PROGRESS_H);
    ui_paint(s_source_progress, UI_PAINT_BG, UI_ROLE_TRACK, 0);
    lv_obj_set_style_border_width(s_source_progress, 0, 0);
    lv_obj_set_style_radius(s_source_progress, 2, 0);
    lv_obj_set_style_pad_all(s_source_progress, 0, 0);
    lv_obj_clear_flag(s_source_progress, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *played = lv_obj_create(s_source_progress);
    lv_obj_set_pos(played, 0, 0);
    lv_obj_set_size(played, 1, UI_SRC_PROGRESS_H);
    ui_paint(played, UI_PAINT_BG, UI_ROLE_ACCENT, 0);
    lv_obj_set_style_border_width(played, 0, 0);
    lv_obj_set_style_radius(played, 2, 0);
    lv_obj_set_style_pad_all(played, 0, 0);
    lv_obj_clear_flag(played, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_source_progress, LV_OBJ_FLAG_HIDDEN);

    s_source_buffer = lv_label_create(s_source_screen);
    lv_obj_set_pos(s_source_buffer, UI_SRC_BUFFER_X, UI_SRC_BUFFER_Y);
    ui_paint(s_source_buffer, UI_PAINT_TEXT, UI_ROLE_DIM, 0);

    /* The same reading as a strip, in the same place and about the same size,
     * on a ground a shade lighter than the screen so the empty part of it is
     * still a shape rather than a hole. Hidden until the setting asks for it,
     * and until the footer's left slot is the buffer's to use. */
    s_source_buffer_graph = lv_obj_create(s_source_screen);
    lv_obj_set_pos(s_source_buffer_graph, UI_SRC_BUFFER_X, UI_SRC_BUFFER_GRAPH_Y);
    lv_obj_set_size(s_source_buffer_graph, UI_BUFFER_GRAPH_W, UI_SRC_BUFFER_GRAPH_H);
    ui_paint(s_source_buffer_graph, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_border_width(s_source_buffer_graph, 0, 0);
    lv_obj_set_style_radius(s_source_buffer_graph, 2, 0);
    lv_obj_set_style_pad_all(s_source_buffer_graph, 0, 0);
    lv_obj_clear_flag(s_source_buffer_graph, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_source_buffer_graph, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_source_buffer_graph, ui_buffer_graph_draw,
                        LV_EVENT_DRAW_MAIN_END, NULL);
    /* Armed against the clock rather than left at zero: a strip whose deadline
     * is in the past takes its first bar on the very first poll, which is the
     * device still booting and no station open. */
    ui_buffer_graph_reset(&s_buffer_graph, ui_tick_get_ms());

    /* Between the two readings, in the gap the buffer line does not reach: the
     * footer is where the things you can do to what is playing live, and the
     * volume moved right to make room rather than the mark being pushed out to
     * an edge on its own. */
    s_source_like = lv_image_create(s_source_screen);
    lv_obj_remove_style_all(s_source_like);
    lv_image_set_src(s_source_like, &ui_feed_icon_heart_16);
    lv_obj_set_size(s_source_like, 16, 16);
    lv_obj_set_pos(s_source_like, UI_SRC_LIKE_X, UI_SRC_FOOT_Y + 1);
    lv_obj_set_style_image_recolor_opa(s_source_like, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_source_like, LV_OBJ_FLAG_HIDDEN);

    /* Names the bar next to it. Without it the strip was just a rectangle in
     * the footer, indistinguishable from the progress bar above. Centred on
     * the bar's own middle line rather than on the footer row. */
    s_source_volume_icon = lv_image_create(s_source_screen);
    lv_obj_remove_style_all(s_source_volume_icon);
    lv_image_set_src(s_source_volume_icon, &ui_feed_icon_volume_16);
    lv_obj_set_size(s_source_volume_icon, 16, 16);
    lv_obj_set_pos(s_source_volume_icon, UI_SRC_VOLUME_ICON_X, UI_SRC_FOOT_Y + 1);
    ui_paint(s_source_volume_icon, UI_PAINT_RECOLOR, UI_ROLE_SECONDARY, 0);
    lv_obj_set_style_image_recolor_opa(s_source_volume_icon, LV_OPA_COVER, 0);
#ifdef UI_SRC_BT_ICON_X
    /* Says where the sound is going while it goes to a Bluetooth speaker or
     * out over S/PDIF: the rune in its colour, and the speaker beside it in
     * the same, so the pair reads as one mark. Hidden otherwise. */
    s_source_bt_icon = lv_image_create(s_source_screen);
    lv_obj_remove_style_all(s_source_bt_icon);
    lv_image_set_src(s_source_bt_icon, &ui_feed_icon_bluetooth_16);
    lv_obj_set_size(s_source_bt_icon, 16, 16);
    lv_obj_set_pos(s_source_bt_icon, UI_SRC_BT_ICON_X, UI_SRC_FOOT_Y + 1);
    lv_obj_set_style_image_recolor(s_source_bt_icon, lv_color_hex(UI_COLOR_BLUETOOTH), 0);
    lv_obj_set_style_image_recolor_opa(s_source_bt_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_source_bt_icon, LV_OBJ_FLAG_HIDDEN);
#endif

    s_source_volume_bar = lv_obj_create(s_source_screen);
    lv_obj_set_pos(s_source_volume_bar, UI_SRC_VOLUME_BAR_X, UI_SRC_FOOT_Y + 5);
    lv_obj_set_size(s_source_volume_bar, UI_SRC_VOLUME_BAR_W, 8);
    ui_paint(s_source_volume_bar, UI_PAINT_BG, UI_ROLE_TRACK, 0);
    lv_obj_set_style_border_width(s_source_volume_bar, 0, 0);
    lv_obj_set_style_radius(s_source_volume_bar, 2, 0);
    lv_obj_set_style_pad_all(s_source_volume_bar, 0, 0);
    lv_obj_clear_flag(s_source_volume_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *fill = lv_obj_create(s_source_volume_bar);
    lv_obj_set_pos(fill, 0, 0);
    lv_obj_set_size(fill, UI_SRC_VOLUME_BAR_W, 8);
    ui_paint(fill, UI_PAINT_BG, UI_ROLE_SECONDARY, 0);
    lv_obj_set_style_border_width(fill, 0, 0);
    lv_obj_set_style_radius(fill, 2, 0);
    lv_obj_set_style_pad_all(fill, 0, 0);
    lv_obj_clear_flag(fill, LV_OBJ_FLAG_SCROLLABLE);

    s_source_volume = lv_label_create(s_source_screen);
    lv_obj_set_pos(s_source_volume, UI_SRC_VOLUME_TEXT_X, UI_SRC_VOLUME_TEXT_Y);
#ifdef UI_SRC_VOLUME_TEXT_RIGHT
    lv_obj_set_width(s_source_volume, UI_SRC_VOLUME_TEXT_RIGHT - UI_SRC_VOLUME_TEXT_X);
    lv_obj_set_style_text_align(s_source_volume, LV_TEXT_ALIGN_RIGHT, 0);
#endif
    ui_paint(s_source_volume, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    lv_label_set_text(s_source_volume, "");
    /* Right-aligned on the volume figure's right edge, in the strip between
     * the meter's lower rule and the footer - where a file's progress bar
     * runs, which is why it is shown for streams only. */
    s_source_level = lv_label_create(s_source_screen);
    lv_obj_set_style_text_font(s_source_level, UI_FONT_LEVEL, 0);
    lv_obj_set_width(s_source_level, UI_SRC_LEVEL_W);
    lv_obj_set_style_text_align(s_source_level, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(s_source_level, UI_SRC_LEVEL_X, UI_SRC_LEVEL_Y);
    ui_paint(s_source_level, UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
    lv_label_set_text(s_source_level, "");
    lv_obj_add_flag(s_source_level, LV_OBJ_FLAG_HIDDEN);

    /* Pause badge, created last so it draws over everything else.
     *
     * A word in a corner competed with the performer for the same row and lost
     * either way. A symbol in the middle of the screen says the same thing
     * without needing a line to itself, and reads at a glance from across the
     * room - which the word never did. */
    s_source_pause = lv_obj_create(s_source_screen);
    lv_obj_set_size(s_source_pause, UI_SRC_PAUSE_SIZE, UI_SRC_PAUSE_SIZE);
#if UI_SRC_PAUSE_CENTRED
    lv_obj_center(s_source_pause);
#else
    /* On the cover, where the shape says the middle of the screen is text. */
    lv_obj_set_pos(s_source_pause, UI_SRC_PAUSE_X, UI_SRC_PAUSE_Y);
#endif
    lv_obj_set_style_radius(s_source_pause, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_source_pause, lv_color_hex(0x000000), 0);
    // Translucent rather than solid: the badge has to read as laid over the
    // screen, not as a hole punched in it.
    lv_obj_set_style_bg_opa(s_source_pause, LV_OPA_60, 0);
    ui_paint(s_source_pause, UI_PAINT_BORDER, UI_ROLE_TEXT, 0);
    lv_obj_set_style_border_opa(s_source_pause, LV_OPA_30, 0);
    lv_obj_set_style_border_width(s_source_pause, 1, 0);
    lv_obj_set_style_pad_all(s_source_pause, 0, 0);
    lv_obj_clear_flag(s_source_pause, LV_OBJ_FLAG_SCROLLABLE);
    for (int bar = 0; bar < 2; ++bar) {
        lv_obj_t *stroke = lv_obj_create(s_source_pause);
        lv_obj_set_size(stroke, UI_SRC_PAUSE_BAR_W, UI_SRC_PAUSE_BAR_H);
        lv_obj_set_pos(stroke,
                       (UI_SRC_PAUSE_SIZE - (2 * UI_SRC_PAUSE_BAR_W + UI_SRC_PAUSE_GAP)) / 2 +
                           bar * (UI_SRC_PAUSE_BAR_W + UI_SRC_PAUSE_GAP),
                       (UI_SRC_PAUSE_SIZE - UI_SRC_PAUSE_BAR_H) / 2);
        // The muted tone the rest of the screen uses for secondary text, not
        // pure white: the badge should read clearly without being the
        // brightest thing on a dark panel.
        ui_paint(stroke, UI_PAINT_BG, UI_ROLE_SECONDARY, 0);
        lv_obj_set_style_bg_opa(stroke, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(stroke, 0, 0);
        lv_obj_set_style_radius(stroke, 2, 0);
        lv_obj_set_style_pad_all(stroke, 0, 0);
        lv_obj_clear_flag(stroke, LV_OBJ_FLAG_SCROLLABLE);
    }
    lv_obj_add_flag(s_source_pause, LV_OBJ_FLAG_HIDDEN);
}

static bool ui_submit_player_command(const player_command_t *command)
{
    if (!ui_player_state_can_post(&s_player_ui, command)) {
        ESP_LOGW(TAG, "player command rejected: busy or invalid; kind=%d",
                 command == NULL ? -1 : (int)command->kind);
        return false;
    }
    if (!player_control_post(command)) {
        ESP_LOGW(TAG, "player command queue full; kind=%d", (int)command->kind);
        return false;
    }
    if (!ui_player_state_apply_post_result(&s_player_ui, command, true,
                                           ui_tick_get_ms())) {
        ESP_LOGW(TAG, "player command rejected after post; kind=%d",
                 (int)command->kind);
        return false;
    }
    // Autoplay's own select and play come before it arms the retry.
    if (!s_autoplay_retry_sending) ui_autoplay_retry_disarm(&s_autoplay_retry);
    return true;
}

static void ui_load_source_screen(audio_source_t selected_source)
{
    ws_mode(WS_BASE);
    (void)ui_menu_select_source(&s_menu, selected_source);
    /* And the same for the other home screen. Leaving the player should land
     * on the icon it was started from, whoever started it - a press on the
     * feed, autoplay at boot, or the web UI. Done here rather than at the
     * press that started it because those last two never touch this screen,
     * and this is the one place every route to the player passes through. */
    (void)ui_feed_model_select_source(&s_feed_model, selected_source);
    const uint8_t index = ui_menu_selected_index(&s_menu);
    ui_scroller_set_text(&s_source_title,
                      ui_menu_item_label((ui_menu_item_t)index, s_device_settings.language));
    lv_screen_load(s_source_screen);
    if (selected_source == AUDIO_SOURCE_INTERNET_RADIO) {
        ui_set_state_line("Connecting...", "", false);
        ui_scroller_set_text(&s_source_detail, "");
        ui_set_label_text_if_changed(s_source_stream, "");
        s_waiting_for_source_item = true;
        s_source_item_wait_started_ms = ui_tick_get_ms();
    } else if (selected_source == AUDIO_SOURCE_YANDEX) {
        /* Connecting like a station: its name is known before the first byte
         * arrives, so the line says so rather than sitting idle.
         *
         * And armed like the radio, for the case this screen cannot tell from
         * a start: the web picking the source and nothing else. Until
         * 2026-09-16 only the radio was, and choosing Yandex Music in the
         * browser left the panel on a player reading "Stopped" for ever while
         * the browser showed the stations - reported from the bench. */
        ui_set_state_line("Connecting...", "", false);
        ui_set_label_text_if_changed(s_source_stream, "");
        s_waiting_for_source_item = true;
        s_source_item_wait_started_ms = ui_tick_get_ms();
    } else if (audio_source_is_files(selected_source)) {
        s_waiting_for_source_item = false;
        // Nothing plays until a file is chosen, so this screen opens idle
        // rather than pretending to connect.
        ui_set_state_line(ui_text(DEVICE_TEXT_CHOOSE_FILE), "", false);
        ui_scroller_set_text(&s_source_detail, "");
        ui_set_label_text_if_changed(s_source_stream, "");
    } else if (selected_source == AUDIO_SOURCE_DLNA) {
        s_waiting_for_source_item = false;
        /* Nothing plays until a track is chosen, as on a volume - but unlike a
         * volume the listing is not there yet: the search listens for a couple
         * of seconds before the browser can open. Saying so beats an idle
         * screen that looks like nothing happened. */
        ui_set_state_line(ui_text(DEVICE_TEXT_SEARCHING_SERVER), "", false);
        ui_scroller_set_text(&s_source_detail, "");
        ui_set_label_text_if_changed(s_source_stream, "");
    } else {
        s_waiting_for_source_item = false;
        ui_set_state_line("Not implemented", "", false);
        ui_scroller_set_text(&s_source_detail, "");
        ui_set_label_text_if_changed(s_source_stream, "");
    }
}

/* The two sources that stream from the internet are refused rather than
 * started when there is no network. A press that did nothing at all would read
 * as a broken button, so it answers on the same notice line that explains a
 * missing drive. */
static bool ui_network_source_blocked(ui_menu_item_t item, lv_obj_t *notice)
{
    if (ui_menu_item_is_enabled(item, ui_menu_visible_mask(&s_menu),
                                s_last_wifi_connected)) {
        return false;
    }
    ui_set_label_text_if_changed(notice, ui_text(DEVICE_TEXT_NO_NETWORK));
    return true;
}

/* The Bluetooth item stays on the menu whenever the board has the module,
 * answering or not: it answers about ten seconds after the board does, and
 * an item that came and went with it would move the rows under the cursor.
 * Until 2026-12-05 selecting it with the module silent did nothing at all -
 * the player refused the source and the log said only "invalid player
 * command kind=0" - and a forum user with the UART lines swapped took the
 * press for a broken menu. */
static bool ui_bluetooth_source_blocked(ui_menu_item_t item, lv_obj_t *notice)
{
    if (item != UI_MENU_ITEM_BLUETOOTH || bt_link_alive()) return false;
    ESP_LOGW(TAG, "Bluetooth selected, but the module does not answer on its UART");
    ui_set_label_text_if_changed(notice, ui_text(DEVICE_TEXT_BT_NOT_ANSWERING));
    return true;
}

/* At a select of the media server: what plays now is what to go back to. */
static void ui_dlna_fallback_arm_now(void)
{
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    ui_dlna_fallback_arm(&s_dlna_fallback, snapshot.active_source, ui_playback_running(&snapshot),
                         player_control_listing_revision());
}

static void ui_show_source(void)
{
    const audio_source_t selected_source = ui_menu_activate(&s_menu);
    if (selected_source == AUDIO_SOURCE_NONE) return;
    /* Yandex has its own list screen rather than the shared one: it is fetched
     * from the account, not read from the catalog file. */
    if (selected_source == AUDIO_SOURCE_YANDEX) {
        ui_show_yandex();
        return;
    }
    // A drive that cannot be browsed still opens its screen - the list, empty,
    // saying why. Refusing to leave the menu left the user pressing a working
    // button with nothing happening but a line of small print.
    /* The drive is judged from what the snapshot last saw, because it is
     * mounted the whole time and that reading is current. The card is not:
     * nothing detects it being inserted, so its state is only ever as fresh as
     * the last attempt, and refusing on it would leave a card put in after
     * boot unreachable. Selecting the card therefore always tries - the mount
     * is the detection - and the notice arrives from the snapshot afterwards. */
    s_files_unavailable =
        selected_source == AUDIO_SOURCE_USB &&
        !ui_files_can_open(selected_source, s_last_usb_media, s_last_files_entry_count);
    s_files_unavailable_source = s_files_unavailable ? selected_source : AUDIO_SOURCE_NONE;
    ui_set_label_text_if_changed(s_menu_notice, "");
    const player_command_t command = {
        .kind = PLAYER_COMMAND_SELECT_SOURCE,
        .source = selected_source,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (s_files_unavailable) {
        // No source to select, so drive the screen directly.
        s_player_ui.source = selected_source;
        ui_show_station_list();
        return;
    }
    /* The volumes and the media server all open onto a browser rather than a
     * player: there is nothing to show until something is chosen. For the
     * server the wait is longer - the search listens for a couple of seconds
     * before there is a listing at all - which is exactly why the jump waits
     * on the revision rather than happening here. */
    if (audio_source_is_files(selected_source) || selected_source == AUDIO_SOURCE_DLNA) {
        s_files_list_open_revision = player_control_listing_revision();
        s_files_list_open_requested = true;
    }
    if (selected_source == AUDIO_SOURCE_DLNA) ui_dlna_fallback_arm_now();
    if (!ui_submit_player_command(&command)) return;
    /* The phone is not a list to choose from: the player screen is the whole
     * of this source, and while no phone is on it the screen says where to
     * look for the device. */
    if (selected_source == AUDIO_SOURCE_BLUETOOTH || selected_source == AUDIO_SOURCE_FM) {
        /* Nor is the tuner, until it has presets: choosing it plays it. */
        ui_load_source_screen(selected_source);
        return;
    }
    // Both sources open on their list rather than the player: there is nothing
    // to look at on the player screen until something has been chosen.
    ui_show_station_list();
}

/* The radio, opened the way the home screen would have opened it. On a device
 * with no home screen this is where "back" leads: with only two places to be,
 * one of them has to be the resting place, and it is the one that plays.
 *
 * The list rather than the player, because that is where the radio starts from
 * everywhere else - there is nothing to look at on the player screen until a
 * station has been chosen.
 *
 * False when the attempt has to wait. The way back here is out of Settings,
 * and Settings is the one screen the poll loop does not sync the player state
 * on - so the stop that opened it can still be pending, and a select posted
 * while one is in flight is refused. The caller arms a retry; it clears on the
 * next pass, once the snapshot has confirmed the stop. */
static bool ui_open_radio_home(void)
{
    const player_command_t command = {
        .kind = PLAYER_COMMAND_SELECT_SOURCE,
        .source = AUDIO_SOURCE_INTERNET_RADIO,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (!ui_submit_player_command(&command)) return false;
    (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_INTERNET_RADIO);
    ui_show_station_list();
    return true;
}

static void ui_load_menu_screen(void)
{
    s_waiting_for_source_item = false;
    if (!ui_home_screen_exists()) {
        /* Not while autoplay waits to resume: this select goes out at boot,
         * before the Wi-Fi, and the controller refuses it - but the view
         * machine holds it as pending for its 13 s, and autoplay's own
         * select, a moment later with the network up, was refused as busy
         * and never tried again. A user's board with the radio as its only
         * source booted to the list and stayed silent, on power-on and on
         * every wake (2026-10-29). Held back instead, and dropped when
         * autoplay has started something; with nothing to resume it opens
         * the radio as before. */
        if (s_autoplay_pending) {
            s_radio_home_pending = true;
            return;
        }
        s_radio_home_pending = !ui_open_radio_home();
        return;
    }
    if (s_device_settings.home_screen == DEVICE_HOME_SCREEN_FEED && s_feed_screen != NULL) {
        ui_update_feed_screen();
        lv_screen_load(s_feed_screen);
        return;
    }
    ui_update_menu_highlight();
    lv_screen_load(s_menu_screen);
}

static void ui_show_menu(void)
{
    ws_mode(WS_YELLOW);
    ui_end_seek();
    ui_end_fm_tune(false);
    s_files_unavailable = false;
    s_files_unavailable_source = AUDIO_SOURCE_NONE;
    const ui_player_view_t old_view = ui_player_state_view(&s_player_ui);
    const audio_source_t old_source = ui_player_state_source(&s_player_ui);
    const player_command_t command = {
        .kind = PLAYER_COMMAND_STOP_SOURCE,
        .source = AUDIO_SOURCE_NONE,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (!ui_submit_player_command(&command)) return;
    /* With no home screen this gesture is not a way out but a two-way switch,
     * and this is the half that leads to Settings. It still stops what is
     * playing, which is the point rather than a side effect: the radio is the
     * other half of the switch, and leaving it running behind a screen with no
     * transport controls is how a device ends up playing with no way to say
     * so. */
    if (!ui_home_screen_exists()) {
        ui_show_settings();
        return;
    }
    if (old_view != ui_player_state_view(&s_player_ui) ||
        old_source != ui_player_state_source(&s_player_ui)) {
        ui_load_menu_screen();
    }
}

/* Says a browse has been asked for. The bar at the foot of the list answers
 * for it from here on - see ui_update_list_progress().
 *
 * No word on the notice line any more. It sat across the middle of the rows it
 * was describing, and a caption that does not move is what a hung device looks
 * like anyway; the moving bar says the same thing without covering anything.
 *
 * The flag is set immediately rather than on the next poll: the whole point is
 * the moment between the press and the answer, and a state written one poll
 * later is written after the frame the user was looking at. */
static void ui_note_browse_started(void)
{
    s_browse_waiting = true;
    s_browse_waiting_revision = player_control_listing_revision();
    s_browse_waiting_started_ms = ui_tick_get_ms();
}

/* Long enough that no browse this device makes is cut short - the slowest
 * measured is a container fetched in eight round trips - and short enough that
 * a server which stopped answering does not leave the word up for ever. */
#define UI_BROWSE_WAIT_TIMEOUT_MS 20000U

// Re-seeds the list state from a fresh snapshot. Split out because the USB
// browser has to do it again on every directory change, not just on open.
static void ui_reset_list_from_snapshot(const player_snapshot_t *snapshot)
{
    // The listing it was waiting for has arrived.
    s_browse_waiting = false;
    size_t count = snapshot->item_count;
    size_t active_index = snapshot->active_item_index;
    if (s_files_unavailable) {
        // Nothing to list and nothing to scroll: the screen exists only to say
        // why, and to be left with F2 or a long press. The rule marks the
        // bottom of a list that is not there, so it goes with the rows.
        ui_set_label_text_if_changed(s_station_list_title,
                                     ui_source_short_name(s_files_unavailable_source));
        ui_set_label_text_if_changed(
            s_station_list_notice,
            ui_files_notice(s_files_unavailable_source,
                            ui_media_for_source(s_files_unavailable_source),
                            s_last_files_entry_count, s_device_settings.language));
        const lv_image_dsc_t *icon = ui_source_icon(s_files_unavailable_source);
        if (icon != NULL) lv_image_set_src(s_station_list_notice_icon, icon);
        lv_obj_clear_flag(s_station_list_notice_icon, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_station_list_rule, LV_OBJ_FLAG_HIDDEN);
        s_browser_has_parent_row = false;
        station_list_init(&s_station_list, 0U, 0U, PLAYER_ITEM_NONE);
        /* Its idle wait starts now, as a list's does below: left at the last
         * list's, it had long run out while the radio played, and the remote's
         * USB key closed the notice the moment it opened (2026-11-21). */
        station_list_note_activity(&s_station_list, ui_tick_get_ms());
        ui_update_station_list();
        return;
    }
    ui_set_label_text_if_changed(s_station_list_notice, "");
    lv_obj_add_flag(s_station_list_notice_icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_station_list_rule, LV_OBJ_FLAG_HIDDEN);
    if (ui_list_shows_dlna()) {
        /* The trail says whether there is anywhere above, because a server's
         * tree has no path to cut: the ids are opaque and the way back is
         * remembered rather than derived. */
        s_browser_has_parent_row = !dlna_source_at_root();
        const size_t offset = ui_browser_row_offset();
        count += offset;
        active_index = active_index == PLAYER_ITEM_NONE ? PLAYER_ITEM_NONE
                                                        : active_index + offset;
        /* The container's own title, or the server's name at the root where
         * the container has none. */
        ui_set_label_text_if_changed(s_station_list_title, dlna_source_heading());
        /* An empty root is the one case worth a line rather than a blank
         * screen: it means the search found no server, which the user can act
         * on - the NAS is off, or on another network. Deeper in the tree an
         * empty container is just an empty container, and the ".." row is
         * already the way out of it.
         *
         * But only once the search has finished. The listing is empty for the
         * whole second it runs, and the source is selected - and the revision
         * bumped - before it even starts, so this said "not found" the instant
         * the screen opened and then filled with rows a moment later. A verdict
         * announced before the question has been asked is worse than silence:
         * the sweeping bar below already says the device is looking. */
        if (count == 0U) {
            ui_set_label_text_if_changed(s_station_list_title, "DLNA");
            const bool searching = dlna_source_is_searching();
            /* Open with nothing at the root is a server that answered the
             * search and then not the browse - switched off since. */
            ui_set_label_text_if_changed(
                s_station_list_notice,
                searching            ? ""
                : dlna_source_is_open() ? ui_text(DEVICE_TEXT_SERVER_NOT_ANSWERING)
                                        : ui_text(DEVICE_TEXT_NO_SERVER_FOUND));
            const lv_image_dsc_t *icon = ui_source_icon(AUDIO_SOURCE_DLNA);
            if (icon != NULL) lv_image_set_src(s_station_list_notice_icon, icon);
            if (searching) {
                lv_obj_add_flag(s_station_list_notice_icon, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_clear_flag(s_station_list_notice_icon, LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_add_flag(s_station_list_rule, LV_OBJ_FLAG_HIDDEN);
        }
    } else if (ui_list_shows_files()) {
        s_browser_has_parent_row = !file_browser_path_is_root(snapshot->context);
        const size_t offset = ui_browser_row_offset();
        count += offset;
        // The ".." row pushes every entry down, including the playing one.
        active_index = active_index == PLAYER_ITEM_NONE ? PLAYER_ITEM_NONE
                                                        : active_index + offset;
        ui_set_label_text_if_changed(s_station_list_title, ui_path_leaf(snapshot->context));
    } else {
        s_browser_has_parent_row = false;
        ui_set_label_text_if_changed(s_station_list_title, ui_text(DEVICE_TEXT_STATIONS));
    }
    /* With nothing playing, the cursor goes to the station played last rather
     * than to the top. The menu stops the radio on the way in, so the way back
     * from the settings - to the sound, say - always arrived at a list with
     * nothing in it to stand on, and a user had to scroll back to the station
     * they had just left. Only the cursor: the station is not marked as
     * playing, because it is not. */
    size_t cursor_hint = active_index;
    /* Out of a folder or a container with "..": the cursor on the one just
     * left, which is where the listener was. */
    if (active_index == PLAYER_ITEM_NONE && (ui_list_shows_files() || ui_list_shows_dlna()) &&
        snapshot->cursor_item_index < snapshot->item_count) {
        cursor_hint = snapshot->cursor_item_index + ui_browser_row_offset();
    }
    size_t last_station = PLAYER_ITEM_NONE;
    if (active_index == PLAYER_ITEM_NONE &&
        ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_INTERNET_RADIO &&
        player_control_last_station(&last_station) && last_station < count) {
        cursor_hint = last_station;
    }
    const size_t initial_index =
        station_list_initial_index(count, cursor_hint, ui_browser_row_offset());
    station_list_init(&s_station_list, count, initial_index, active_index);
    station_list_note_activity(&s_station_list, ui_tick_get_ms());
    ui_update_station_list();
}

static void ui_load_station_list_screen(void)
{
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    ESP_LOGI(TAG, "show list: source=%d player_state=%d active_item=%u",
             (int)snapshot.active_source, (int)snapshot.playback_state,
             (unsigned int)snapshot.active_item_index);
    s_waiting_for_source_item = false;
    s_files_listing_revision = player_control_listing_revision();
    ui_reset_list_from_snapshot(&snapshot);
    lv_screen_load(s_station_list_screen);
}

/* Opening the browser should show the file that is playing, not wherever
 * browsing last stopped. Walking out of the playing file's directory and then
 * letting the idle timeout return to the player screen used to leave the
 * listing there for good: the browser reopened on that directory, with no row
 * marked, and the way back to the current album was to walk it again.
 *
 * Posted rather than done here: the listing belongs to the player_control
 * task, and reading a directory from this one would stall the poll loop that
 * drives LVGL. The new listing arrives through the revision the poll already
 * watches, which is the same path a directory change takes. */
static void ui_request_files_reveal(void)
{
    if (!ui_list_shows_files()) return;
    const player_command_t reveal = {
        .kind = PLAYER_COMMAND_BROWSE_REVEAL,
        .source = ui_player_state_source(&s_player_ui),
        .item_index = PLAYER_ITEM_NONE,
    };
    (void)ui_submit_player_command(&reveal);
}

static void ui_show_station_list(void)
{
    ws_mode(WS_GREEN);
    // Reachable from the poll loop as well as from a press, so the mode is
    // closed here rather than at each caller.
    ui_end_seek();
    if (!ui_player_state_show_station_list(&s_player_ui)) return;
    s_waiting_for_source_item = false;
    ui_request_files_reveal();
    ui_load_station_list_screen();
}

/* Leaves the browser for the player, in the view state as well as on screen.
 *
 * Dropping the deferred list-open is the load-bearing part. ui_show_source()
 * arms it for USB and then opens the list itself, and the block that consumes
 * it only runs while the view is SOURCE - which, until a file could move the
 * view out of the list, never happened during browsing. So the request sat
 * armed for the whole session, harmless only because nothing looked at it.
 * The moment the player screen takes over it would fire on the listing
 * revision the user's own directory change produced, throw the player screen
 * away and put the browser back, until the idle timeout undid that too. */
static void ui_leave_station_list(void)
{
    ws_mode(WS_BASE);
    s_files_list_open_requested = false;
    s_files_unavailable = false;
    s_files_unavailable_source = AUDIO_SOURCE_NONE;
    ui_player_state_close_station_list(&s_player_ui);
}

static void ui_close_station_list_to_source(void)
{
    ui_leave_station_list();
    lv_screen_load(s_source_screen);
}

static void ui_render_player_state(void)
{
    switch (ui_player_state_view(&s_player_ui)) {
    case UI_PLAYER_VIEW_MENU:
        ui_load_menu_screen();
        break;
    case UI_PLAYER_VIEW_SOURCE:
        ui_load_source_screen(ui_player_state_source(&s_player_ui));
        break;
    case UI_PLAYER_VIEW_STATION_LIST:
        ui_load_station_list_screen();
        break;
    }
}

/* Grows the progress bar into a control and back. Called only on the two
 * transitions, not per pass: a resize invalidates the area, and this loop runs
 * every 10 ms. */
static void ui_apply_seek_visual(bool seeking)
{
    const int32_t height = seeking ? UI_SRC_PROGRESS_SEEK_H : UI_SRC_PROGRESS_H;
    lv_obj_set_pos(s_source_progress, UI_SRC_BODY_X,
                   UI_SRC_PROGRESS_Y - (height - UI_SRC_PROGRESS_H) / 2);
    lv_obj_set_size(s_source_progress, UI_SRC_BODY_W, height);
    lv_obj_t *played = lv_obj_get_child(s_source_progress, 0);
    if (played != NULL) lv_obj_set_height(played, height);
}

/* True when the file could be scrubbed right now. The length is the part that
 * can be missing: it is estimated from the first frame's bitrate, so for the
 * first moments of a track - and for the whole of one whose bitrate never
 * became known - there is no scale to aim along. */
static bool ui_seek_available(void)
{
    if (ui_player_state_playback(&s_player_ui) != PLAYER_PLAYBACK_PLAYING) return false;
    return player_control_track_seekable();
}

/* Opens the mode. Playback is deliberately left running: an earlier version
 * paused the file for the duration, on the theory that hearing one part of the
 * track while pointing at another was confusing - but the break in the music,
 * and the pause badge that came with it, read as a fault rather than as a
 * mode. The track carries on; only the readout follows the knob. */
static void ui_begin_seek(void)
{
    uint32_t elapsed = 0U;
    uint32_t total = 0U;
    if (!player_control_track_progress(&elapsed, &total)) return;
    if (!ui_seek_begin(&s_player_seek, elapsed, total)) return;
    ui_apply_seek_visual(true);
    ui_update_footer();
}

// Leaves scrubbing without jumping. Nothing to undo - the file has been
// playing the whole time - so this is only the target and the bar.
static void ui_end_seek(void)
{
    if (!ui_seek_is_active(&s_player_seek)) return;
    ui_seek_reset(&s_player_seek);
    ui_apply_seek_visual(false);
    ui_update_footer();
}

/* ---- Tuning the FM receiver by hand ---------------------------------- */

/* Straight to the queue, past ui_submit_player_command(): its gate refuses a
 * second command while one is unconfirmed, and a knob turned quickly is a
 * stream of them that no snapshot confirms one by one. */
static void ui_fm_tune_post(player_command_kind_t kind, uint32_t khz)
{
    const player_command_t command = {
        .kind = kind,
        .source = AUDIO_SOURCE_FM,
        .item_index = PLAYER_ITEM_NONE,
        .frequency_khz = khz,
    };
    (void)player_control_post(&command);
}

static void ui_fm_tune_paint(bool tuning)
{
    lv_obj_set_style_text_color(s_source_fm_digits,
                                lv_color_hex(tuning ? ui_hex(UI_ROLE_ACCENT) : ui_hex(UI_ROLE_TEXT)), 0);
}

static void ui_begin_fm_tune(void)
{
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    if (snapshot.active_source != AUDIO_SOURCE_FM ||
        !ui_fm_tune_begin(&s_fm_tune, snapshot.fm_khz, ui_tick_get_ms())) {
        return;
    }
    s_fm_tune_following = false;
    ui_fm_tune_paint(true);
}

/* Closes the mode: keeping the frequency reached, or going back to the one
 * it began on. The tuner is told only when it is not already there. */
static void ui_end_fm_tune(bool keep)
{
    if (!ui_fm_tune_is_active(&s_fm_tune)) return;
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    const uint32_t khz = keep ? ui_fm_tune_keep(&s_fm_tune) : ui_fm_tune_cancel(&s_fm_tune);
    s_fm_tune_following = false;
    ui_fm_tune_paint(false);
    if (snapshot.active_source == AUDIO_SOURCE_FM && khz != 0U && khz != snapshot.fm_khz) {
        ui_fm_tune_post(PLAYER_COMMAND_FM_TUNE, khz);
    }
}

/* The long press inside the mode: the frequency reached is kept, as a press
 * keeps it, and goes into the presets as well - the way to a station the
 * scan did not find, or one found later, without scanning the list away.
 * The list is read here only to say what happened; the player adds it. */
static void ui_fm_tune_keep_as_preset(void)
{
    const uint32_t khz = ui_fm_tune_khz(&s_fm_tune);
    ui_end_fm_tune(true);
    if (khz == 0U) return;
    const size_t count = player_control_fm_preset_count();
    bool already = false;
    for (size_t index = 0U; index < count && !already; ++index) {
        fm_preset_t preset;
        already = player_control_fm_preset_at(index, &preset) && preset.khz == khz;
    }
    if (already) {
        s_fm_saved_note = DEVICE_TEXT_FM_PRESET_ALREADY;
    } else if (count >= FM_PRESETS_MAX) {
        s_fm_saved_note = DEVICE_TEXT_FM_PRESET_FULL;
    } else {
        ui_fm_tune_post(PLAYER_COMMAND_FM_PRESET_ADD, khz);
        s_fm_saved_note = DEVICE_TEXT_FM_PRESET_ADDED;
    }
    s_fm_saved_note_ms = ui_tick_get_ms();
}

/* Every pass: the frequency the knob has reached goes out at a measured pace,
 * a seek's result is taken up, and a mode left alone closes. */
static void ui_fm_tune_tick(void)
{
    if (!ui_fm_tune_is_active(&s_fm_tune)) return;
    const uint32_t now = ui_tick_get_ms();
    uint32_t khz = 0U;
    if (ui_fm_tune_due(&s_fm_tune, now, &khz)) ui_fm_tune_post(PLAYER_COMMAND_FM_TUNE, khz);
    if (ui_fm_tune_idle(&s_fm_tune, now)) ui_end_fm_tune(true);
}

/* Handles a key while the mode is open. True when the key was the mode's. */
static bool ui_fm_tune_input(board_input_action_t action)
{
    if (!ui_fm_tune_is_active(&s_fm_tune)) return false;
    const uint32_t now = ui_tick_get_ms();
    switch (action) {
    case BOARD_INPUT_ACTION_ENCODER_LEFT:
    case BOARD_INPUT_ACTION_ENCODER_RIGHT:
        s_fm_tune_following = false;
        (void)ui_fm_tune_move(&s_fm_tune, action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1,
                              now);
        return true;
    case BOARD_INPUT_ACTION_ENCODER_BUTTON:
        ui_end_fm_tune(true);
        return true;
    case BOARD_INPUT_ACTION_ENCODER_LONG:
        ui_fm_tune_keep_as_preset();
        return true;
    case BOARD_INPUT_ACTION_BTN_PREV:
    case BOARD_INPUT_ACTION_BTN_NEXT: {
        /* Inside the mode the keys search the air rather than step along the
         * presets: what is on it is what tuning by hand is looking for. */
        player_snapshot_t snapshot;
        player_control_get_snapshot(&snapshot);
        s_fm_tune_follow_from = snapshot.fm_khz;
        s_fm_tune_follow_ms = now;
        s_fm_tune_following = true;
        ui_fm_tune_follow(&s_fm_tune, ui_fm_tune_khz(&s_fm_tune), now);
        ui_fm_tune_post(action == BOARD_INPUT_ACTION_BTN_NEXT ? PLAYER_COMMAND_FM_SEEK_UP
                                                               : PLAYER_COMMAND_FM_SEEK_DOWN,
                        0U);
        return true;
    }
    case BOARD_INPUT_ACTION_VOLUME_UP:
    case BOARD_INPUT_ACTION_VOLUME_DOWN:
    case BOARD_INPUT_ACTION_MUTE:
        // The remote's volume is not a way out of anything.
        return false;
    default:
        /* Any other key puts the tuner back where it was and then does its
         * own job - a mode with only one way out is a trap. */
        ui_end_fm_tune(false);
        return false;
    }
}

static void ui_commit_seek(void)
{
    const player_command_t seek = {
        .kind = PLAYER_COMMAND_SEEK,
        .source = ui_player_state_source(&s_player_ui),
        .item_index = PLAYER_ITEM_NONE,
        .position_seconds = ui_seek_target(&s_player_seek),
    };
    (void)ui_submit_player_command(&seek);
    ui_end_seek();
}

static void ui_toggle_playback(void)
{
    const player_command_t command = {
        .kind = PLAYER_COMMAND_TOGGLE,
        .source = AUDIO_SOURCE_NONE,
        .item_index = PLAYER_ITEM_NONE,
    };
    (void)ui_submit_player_command(&command);
}

/* Remembers the row OK was pressed on. Starting it takes two commands that
 * cannot be posted together - the source, then the row - because a
 * SELECT_ITEM is only accepted once a snapshot has confirmed the source and
 * the item count that goes with it. So the press records the row and the poll
 * loop drives it, one step per pass. */
static void ui_yandex_start_selected(void)
{
    size_t row;
    if (!station_list_get_selection(&s_yandex_list, &row)) return;
    s_yandex_start_row = row;
    s_yandex_start_deadline_ms = ui_tick_get_ms() + UI_YANDEX_START_TIMEOUT_MS;
}

/* One step of that start, called from the poll loop while the screen is open.
 *
 * The source is taken here rather than when the screen opens, so that looking
 * at the list does not stop whatever is playing - and so that a station can
 * still be started right after the account was linked, when no source could
 * have been selected in advance. */
static void ui_yandex_step_start(const player_snapshot_t *snapshot)
{
    if (s_yandex_start_row == PLAYER_ITEM_NONE) return;
    if ((int32_t)(ui_tick_get_ms() - s_yandex_start_deadline_ms) >= 0) {
        s_yandex_start_row = PLAYER_ITEM_NONE;
        ui_yandex_show_notice(ui_text(DEVICE_TEXT_STATION_START_FAILED));
        return;
    }
    // A command is still on its way; the next pass will find out how it went.
    if (ui_player_state_is_pending(&s_player_ui)) return;

    if (snapshot->active_source != AUDIO_SOURCE_YANDEX) {
        const player_command_t select_source = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = AUDIO_SOURCE_YANDEX,
            .item_index = PLAYER_ITEM_NONE,
        };
        (void)ui_submit_player_command(&select_source);
        return;
    }
    /* The source is up but its list has not reached the snapshot yet. Waiting
     * is right: posting now would be refused for an index the player does not
     * know about. */
    if (s_yandex_start_row >= snapshot->item_count) return;

    const size_t row = s_yandex_start_row;
    const player_command_t start = {
        .kind = PLAYER_COMMAND_SELECT_ITEM,
        .source = AUDIO_SOURCE_YANDEX,
        .item_index = row,
    };
    if (!ui_submit_player_command(&start)) return;
    s_yandex_start_row = PLAYER_ITEM_NONE;
    s_yandex_open = false;
    s_yandex_notice = NULL;
    /* The screen this leaves for is the player, so the view state has to say
     * so: it was never in the player's view machine while this screen was up,
     * and a view left saying "menu" would bind the buttons to the wrong
     * screen. */
    s_player_ui.view = UI_PLAYER_VIEW_SOURCE;
    s_player_ui.source = AUDIO_SOURCE_YANDEX;
    ui_load_source_screen(AUDIO_SOURCE_YANDEX);
    yandex_station_t station;
    if (yandex_catalog_station_at(row, &station)) {
        ui_scroller_set_text(&s_source_title, station.name);
        ui_scroller_set_text(&s_source_detail, station.name);
    }
}

/* The sleep button (F1) held. Everything outside the chip is about to lose
 * power, so what is playing is stopped rather than cut mid-frame, the
 * settings that were waiting out their settle timer are written, and the
 * module is told to drop its Bluetooth link while it still has power to do it
 * politely.
 *
 * Nothing about the session is saved here: waking is a fresh boot, the resume
 * point was written when the source was chosen, and the autoplay setting
 * alone decides whether it is used - which is what the user asked for. */
static void ui_enter_deep_sleep(void)
{
    ESP_LOGW(TAG, "deep sleep requested");
    /* The screen goes first, before the second or so of shutting down below:
     * it is the only acknowledgement the user gets that the hold registered,
     * and a panel still showing the player reads as a button that did
     * nothing. */
    (void)board_backlight_set(0);

    const player_command_t stop = {
        .kind = PLAYER_COMMAND_STOP_SOURCE,
        .source = AUDIO_SOURCE_NONE,
        .item_index = PLAYER_ITEM_NONE,
    };
    /* Posted past ui_submit_player_command: its view machine can refuse while
     * another command is still pending, and there is no screen left to refuse
     * on behalf of. */
    if (player_control_post(&stop)) {
        for (int waited_ms = 0; waited_ms < UI_SLEEP_STOP_WAIT_MS; waited_ms += 20) {
            player_snapshot_t snapshot;
            player_control_get_snapshot(&snapshot);
            if (snapshot.playback_state == PLAYER_PLAYBACK_STOPPED) break;
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }

    /* Whatever was waiting out its settle timer is written now - a volume set
     * a second before the hold would otherwise be lost, and the device would
     * come back at the old one. */
    if (s_volume_save_pending) {
        s_volume_save_pending = false;
        (void)device_settings_set_volume(&s_device_settings, board_audio_volume());
    }
    if (s_brightness_save_pending) {
        s_brightness_save_pending = false;
        (void)device_settings_set_brightness(&s_device_settings, s_device_settings.brightness);
    }
    if (s_tone_save_pending) {
        s_tone_save_pending = false;
        (void)device_settings_save_tone_later(&s_device_settings, s_device_settings.tone_bass,
                                              s_device_settings.tone_treble);
    }
    /* And whatever the background writer has not reached yet: a sleep is a
     * reset, and a value still in its queue would be gone with it. */
    (void)settings_csv_flush_pending();

    /* On a board that does not cut the module's power this is what actually
     * releases the speaker; on one that does, it is the difference between a
     * disconnect and a peer that simply vanished. */
    (void)bt_link_set_mode(JBT_MODE_OFF, UI_SLEEP_BT_TIMEOUT_MS);
    (void)wifi_provisioning_stop();

    /* The alarm is what decides whether the board sleeps with a timer as well
     * as the button. Asked here rather than remembered, so an alarm moved or
     * switched off in the browser a minute ago is the one that counts. The
     * clock is read last, with the Wi-Fi already down: SNTP cannot move it
     * under us between the reading and the sleep. */
    int weekday = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    const bool clock_valid = device_clock_moment(&weekday, &hour, &minute, &second);
    const uint32_t wake_after = alarm_sleep_wake_after_seconds(
        &s_device_settings.alarm, clock_valid, weekday, hour, minute, second);
    /* For the power coming back while it sleeps - see power_restore_decide(). */
    power_mark_write(POWER_MARK_ASLEEP);
    board_deep_sleep(wake_after);  /* does not return */
}

/* The fade's start, for the sleep timer and the switch-off alarm alike. From
 * the level that is playing: the alarm's, while it stands, is not the
 * listener's, and a fade that jumped to theirs first would be heard as the
 * radio getting louder before it went quiet. */
static void ui_sleep_fade_begin(uint32_t now_ms)
{
    s_sleep_fading = true;
    s_sleep_pausing = false;
    s_sleep_fade_started_ms = now_ms;
    s_sleep_fade_from = board_audio_volume();
    s_alarm_rising = false;
}

/* The pause mode's end of the fade: what the play key does on the player.
 * Only a playing source takes a pause; one still connecting or trying again
 * would come back on its own in the night, so it is stopped instead, the way
 * leaving the player stops it. */
static void ui_sleep_pause_start(uint32_t now_ms)
{
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    if (snapshot.playback_state == PLAYER_PLAYBACK_PLAYING) {
        const player_command_t pause = {
            .kind = PLAYER_COMMAND_PAUSE,
            .source = AUDIO_SOURCE_NONE,
            .item_index = PLAYER_ITEM_NONE,
        };
        // Straight to the controller when the view machine is busy with another.
        if (!ui_submit_player_command(&pause)) (void)player_control_post(&pause);
    } else if (snapshot.playback_state == PLAYER_PLAYBACK_CONNECTING ||
               snapshot.playback_state == PLAYER_PLAYBACK_RECONNECTING) {
        ui_show_menu();
    }
    s_sleep_pausing = true;
    s_sleep_pause_sent_ms = now_ms;
}

/* Waits for the sound to have stopped, then gives the listener their volume
 * back and leaves everything else running. A source that will not pause in
 * time is stopped outright: the volume cannot stay at zero - the poll loop
 * would save it as theirs - and cannot come back over a playing stream. */
static void ui_sleep_pause_step(uint32_t now_ms)
{
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    const bool sounding = snapshot.playback_state == PLAYER_PLAYBACK_PLAYING ||
                          snapshot.playback_state == PLAYER_PLAYBACK_CONNECTING ||
                          snapshot.playback_state == PLAYER_PLAYBACK_RECONNECTING;
    if (sounding && (uint32_t)(now_ms - s_sleep_pause_sent_ms) < UI_SLEEP_STOP_WAIT_MS) return;
    if (sounding) {
        ESP_LOGW(TAG, "sleep: the source did not pause; stopping it");
        const player_command_t stop = {
            .kind = PLAYER_COMMAND_STOP_SOURCE,
            .source = AUDIO_SOURCE_NONE,
            .item_index = PLAYER_ITEM_NONE,
        };
        (void)player_control_post(&stop);
    }
    s_sleep_pausing = false;
    s_sleep_fading = false;
    s_alarm_volume_held = false;
    board_audio_set_volume(s_device_settings.volume);
    // For SmartStart: a cut in the night comes back to this, not to the music.
    power_mark_write(POWER_MARK_PAUSED);
    s_power_mark_paused = true;
    ESP_LOGI(TAG, "sleep: the sound paused; the rest runs on");
}

/* One pass of the sleep timer's fade; the last one sends the board to sleep.
 * Driven from the poll loop rather than by sleeping inside a loop of its own,
 * because the screen and the buttons have to stay alive through it: ten
 * seconds of a frozen panel would read as a crash, and a listener who is
 * still awake has to be able to stop it. */
static void ui_sleep_fade_step(uint32_t now_ms)
{
    if (s_sleep_pausing) {
        ui_sleep_pause_step(now_ms);
        return;
    }
    const uint8_t chosen = s_device_settings.volume;
    const uint8_t from = s_sleep_fade_from;
    const uint32_t elapsed_ms = now_ms - s_sleep_fade_started_ms;
    if (elapsed_ms >= UI_SLEEP_FADE_MS && s_device_settings.timer_off == DEVICE_TIMER_OFF_PAUSE) {
        board_audio_set_volume(0U);
        ui_sleep_pause_start(now_ms);
        return;
    }
    if (elapsed_ms >= UI_SLEEP_FADE_MS) {
        /* Put back before anything else: ui_enter_deep_sleep() writes a
         * volume that was waiting to be saved, and the one it must never
         * write is the zero this fade ends on. */
        board_audio_set_volume(chosen);
        s_sleep_fading = false;
        ui_enter_deep_sleep();
        return;
    }
    board_audio_set_volume(
        (uint8_t)((uint32_t)from * (UI_SLEEP_FADE_MS - elapsed_ms) / UI_SLEEP_FADE_MS));
}

/* Whoever touches a control during those ten seconds is awake, and a device
 * that switches itself off under their hands would be indistinguishable from
 * a fault. The timer itself is already spent by then - it is one-shot - so
 * this leaves the player running with no timer, which is what the gesture
 * means. */
static void ui_sleep_fade_cancel(void)
{
    if (!s_sleep_fading) return;
    s_sleep_fading = false;
    s_sleep_pausing = false;
    board_audio_set_volume(s_device_settings.volume);
    ESP_LOGI(TAG, "sleep timer cancelled by a key press");
}

/* --- The quick panel -------------------------------------------------------
 *
 * One window, on LVGL's top layer so it is drawn over whichever screen is
 * loaded. The panel has to be reachable from the player, the station list and
 * the home screen alike, and a copy per screen would be four windows to keep
 * in step - which is how two of them would end up disagreeing.
 *
 * The objects are created once, at start-up, and only shown and hidden
 * afterwards. Building them on the press is the tempting shape and the wrong
 * one: an allocation that exhausts the LVGL pool is a silent while(1) inside
 * the refresh, and one that happens on a button press happens on a Tuesday
 * evening rather than on the bench. */
static ui_quick_menu_t s_quick;
static lv_obj_t *s_quick_window;
/* One set of widgets per drawn row, rewritten as the list scrolls under them:
 * the rows are positions on the window, not the functions themselves. */
static lv_obj_t *s_quick_row[UI_QUICK_ROW_COUNT];
static lv_obj_t *s_quick_name[UI_QUICK_ROW_COUNT];
static lv_obj_t *s_quick_value[UI_QUICK_ROW_COUNT];
/* Every row carries both a reading and a switch, and shows the one its function
 * needs: the two kinds of row have to line up on the same right edge, and a
 * widget created when the cursor first lands on a switch is an allocation on a
 * button press - the thing this window is built at start-up to avoid. */
static lv_obj_t *s_quick_switch[UI_QUICK_ROW_COUNT];
/* In the window's right padding, which the cursor's fill stops short of. It is
 * what says there is more below: four rows look like the whole list. */
#define UI_QUICK_BAR_W 4
#define UI_QUICK_BAR_X (UI_QUICK_W - UI_QUICK_BAR_W - 2)
#define UI_QUICK_BAR_THUMB_MIN_H 12
static lv_obj_t *s_quick_bar;
static lv_obj_t *s_quick_bar_thumb;
/* Whether the window is up, which is not the same as the model being open: the
 * closing slide still runs for a fifth of a second after the model has let go
 * of the knob. */
static bool s_quick_visible;
/* What is on the window now, so a poll that finds nothing changed costs no
 * invalidation. The panel is polled a hundred times a second and LVGL repaints
 * a label whose text is set again whether or not the text differs. */
static char s_quick_value_shown[UI_QUICK_ROW_COUNT][32];
static ui_quick_item_t s_quick_item_shown[UI_QUICK_ROW_COUNT];
static bool s_quick_switch_shown[UI_QUICK_ROW_COUNT];
/* 0xFF means "nothing is highlighted yet", which is what the window is on the
 * pass that puts it up: without it the first row's fill would be skipped as
 * already correct. */
#define UI_QUICK_CURSOR_NONE 0xFFU
static uint8_t s_quick_cursor_shown = UI_QUICK_CURSOR_NONE;
static bool s_quick_editing_shown;
/* How many rows the window is drawn with now. The Bluetooth row comes and goes
 * while the firmware runs, and a window that kept its tallest height would show
 * an empty band instead - so the window follows the list. */
static uint8_t s_quick_rows_shown;

/* The firmware update's window, over every screen on the top layer like the
 * quick panel. Built at start-up with everything else: objects made later
 * come out of the same pool the screens already fill.
 *
 * It is the panel's half of an upload from the browser - the progress while
 * the file is written, then the question nobody on the network can answer
 * for the person standing at the radio. */
#define UI_OTA_CONFIRM_TIMEOUT_MS 60000U

static lv_obj_t *s_ota_window;
static lv_obj_t *s_ota_running;
static lv_obj_t *s_ota_incoming;
static lv_obj_t *s_ota_line;
static lv_obj_t *s_ota_hint;
/* Install and Cancel under the question, on a panel with touch. Without them
 * a board with no encoder - the JC3248W535 as it comes - could not install
 * an upload at all: only the knob's press answered yes (2026-12-06). */
static lv_obj_t *s_ota_buttons[2];
#define UI_OTA_BUTTON_W 150
#define UI_OTA_BUTTON_H 48
#define UI_OTA_BUTTON_GAP 24
// A finger a little off the edge still means that button; the gap is wider.
#define UI_OTA_BUTTON_SLACK 8
static bool s_ota_visible;
static uint32_t s_ota_serial_shown;
static unsigned s_ota_percent_shown = 101U;
static uint32_t s_ota_confirm_since_ms;
static ota_state_t s_ota_state = OTA_STATE_IDLE;

static void ui_ota_create(void)
{
    s_ota_window = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_ota_window);
    lv_obj_remove_flag(s_ota_window, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_ota_window, 0, 0);
    lv_obj_set_size(s_ota_window, TFT_WIDTH, TFT_HEIGHT);
    ui_paint(s_ota_window, UI_PAINT_BG, UI_ROLE_GROUND, 0);
    lv_obj_set_style_bg_opa(s_ota_window, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_ota_window, LV_OBJ_FLAG_HIDDEN);

    const int line_h = UI_FONT_BODY_LINE_H + 6;
    const int top = TFT_HEIGHT / 2 - 5 * line_h / 2;
    /* The title a row above the block with a blank row under it - unless
     * that puts it above the panel, as on the 142 px bar, where the title
     * went off the top edge: there the blank row goes and the five lines are
     * centred together. */
    int title_y = top - line_h;
    int first_y = top + line_h;
    if (title_y < 0) {
        title_y = (TFT_HEIGHT - 5 * line_h) / 2;
        first_y = title_y + line_h;
    }
    lv_obj_t *title = lv_label_create(s_ota_window);
    lv_obj_set_pos(title, UI_CONTENT_X, title_y);
    lv_obj_set_width(title, UI_CONTENT_W);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(title, UI_FONT_TITLE, 0);
    ui_paint(title, UI_PAINT_TEXT, UI_ROLE_ACCENT, 0);
    lv_label_set_text(title, "");
    lv_obj_set_user_data(s_ota_window, title);

    /* The two versions on lines of their own: a build between releases is
     * named like v1.5.5-4-ge5fcf3d-dirty, and two of those side by side
     * wrapped onto the line below. */
    lv_obj_t **lines[] = {&s_ota_running, &s_ota_incoming, &s_ota_line, &s_ota_hint};
    const ui_role_t roles[] = {UI_ROLE_SECONDARY, UI_ROLE_TEXT, UI_ROLE_TEXT, UI_ROLE_DIM};
    for (size_t index = 0U; index < 4U; ++index) {
        lv_obj_t *line = lv_label_create(s_ota_window);
        lv_obj_set_pos(line, UI_CONTENT_X, first_y + (int)index * line_h);
        /* A height of its own, or LV_LABEL_LONG_DOT has nothing to cut to and
         * the label wraps instead. */
        lv_obj_set_size(line, UI_CONTENT_W, UI_FONT_BODY_LINE_H);
        lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(line, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(line, UI_FONT_BODY, 0);
        ui_paint(line, UI_PAINT_TEXT, roles[index], 0);
        lv_label_set_text(line, "");
        *lines[index] = line;
    }

    if (!board_has_touch()) return;
    // In place of the hint line and the blank one below it.
    const int buttons_y = first_y + 3 * line_h;
    const device_text_id_t texts[] = {DEVICE_TEXT_OTA_INSTALL, DEVICE_TEXT_OTA_CANCEL};
    for (size_t index = 0U; index < 2U; ++index) {
        lv_obj_t *button = lv_obj_create(s_ota_window);
        lv_obj_remove_style_all(button);
        lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(button, UI_OTA_BUTTON_W, UI_OTA_BUTTON_H);
        lv_obj_set_pos(button,
                       TFT_WIDTH / 2 + (index == 0U ? -UI_OTA_BUTTON_GAP / 2 - UI_OTA_BUTTON_W
                                                    : UI_OTA_BUTTON_GAP / 2),
                       buttons_y);
        ui_paint(button, UI_PAINT_BG, UI_ROLE_TILE, 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        ui_paint(button, UI_PAINT_BORDER, index == 0U ? UI_ROLE_ACCENT : UI_ROLE_TILE_EDGE, 0);
        lv_obj_set_style_border_width(button, 2, 0);
        lv_obj_set_style_radius(button, 6, 0);
        lv_obj_t *label = lv_label_create(button);
        lv_obj_set_style_text_font(label, UI_FONT_BODY, 0);
        ui_paint(label, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
        lv_label_set_text(label, "");
        lv_obj_center(label);
        lv_obj_set_user_data(button, (void *)(uintptr_t)texts[index]);
        lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        s_ota_buttons[index] = button;
    }
}

/* Which button a tap landed on: 0 Install, 1 Cancel, -1 neither. A tap
 * beside them answers nothing - the window is the whole screen, and a finger
 * resting on it is not a decision either way. */
static int ui_ota_button_at(int x, int y)
{
    for (int index = 0; index < 2; ++index) {
        const lv_obj_t *button = s_ota_buttons[index];
        if (button == NULL || lv_obj_has_flag(button, LV_OBJ_FLAG_HIDDEN)) continue;
        const int left = lv_obj_get_x(button);
        const int top = lv_obj_get_y(button);
        if (x >= left - UI_OTA_BUTTON_SLACK && x < left + UI_OTA_BUTTON_W + UI_OTA_BUTTON_SLACK &&
            y >= top - UI_OTA_BUTTON_SLACK && y < top + UI_OTA_BUTTON_H + UI_OTA_BUTTON_SLACK) {
            return index;
        }
    }
    return -1;
}

static void ui_ota_show_buttons(bool shown, device_language_t language)
{
    for (size_t index = 0U; index < 2U; ++index) {
        lv_obj_t *button = s_ota_buttons[index];
        if (button == NULL) continue;
        if (shown) {
            lv_label_set_text(lv_obj_get_child(button, 0),
                              device_text((device_text_id_t)(uintptr_t)lv_obj_get_user_data(button),
                                          language));
            lv_obj_clear_flag(button, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(button, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void ui_ota_poll(uint32_t now_ms)
{
    ota_status_t status;
    ota_update_get_status(&status);
    const bool wanted = status.state == OTA_STATE_RECEIVING ||
                        status.state == OTA_STATE_CONFIRM ||
                        status.state == OTA_STATE_RESTARTING;
    const unsigned percent =
        status.total == 0U ? 0U : (unsigned)((uint64_t)status.done * 100U / status.total);
    if (status.state == OTA_STATE_CONFIRM && s_ota_state != OTA_STATE_CONFIRM) {
        s_ota_confirm_since_ms = now_ms;
    }
    s_ota_state = status.state;
    /* Unanswered, it is a no: an upload left behind on a radio nobody is
     * standing at must not wait for the first press of the morning. */
    if (status.state == OTA_STATE_CONFIRM &&
        (uint32_t)(now_ms - s_ota_confirm_since_ms) >= UI_OTA_CONFIRM_TIMEOUT_MS) {
        ota_update_cancel();
        return;
    }
    if (!wanted) {
        if (s_ota_visible) {
            lv_obj_add_flag(s_ota_window, LV_OBJ_FLAG_HIDDEN);
            s_ota_visible = false;
        }
        return;
    }
    if (s_ota_visible && status.serial == s_ota_serial_shown &&
        (status.state != OTA_STATE_RECEIVING || percent == s_ota_percent_shown)) {
        return;
    }
    const device_language_t language = s_device_settings.language;
    if (!s_ota_visible) {
        /* Nobody can answer a question on a dark panel. */
        (void)ui_screensaver_wake(&s_saver, s_device_settings.screensaver, now_ms);
        lv_label_set_text(lv_obj_get_user_data(s_ota_window),
                          device_text(DEVICE_TEXT_OTA_TITLE, language));
        lv_obj_clear_flag(s_ota_window, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_ota_window);
        s_ota_visible = true;
    }
    lv_label_set_text(s_ota_running, esp_app_get_description()->version);
    lv_label_set_text_fmt(s_ota_incoming, "\xC2\xBB %s", status.version);
    ui_ota_show_buttons(status.state == OTA_STATE_CONFIRM, language);
    if (status.state == OTA_STATE_RECEIVING) {
        lv_label_set_text_fmt(s_ota_line, "%s %u%%",
                              device_text(DEVICE_TEXT_OTA_WRITING, language), percent);
        lv_label_set_text(s_ota_hint, "");
    } else if (status.state == OTA_STATE_CONFIRM && s_ota_buttons[0] != NULL) {
        // The knob still answers, but the buttons say it for a touch panel.
        lv_label_set_text(s_ota_line, device_text(DEVICE_TEXT_OTA_TOUCH_ASK, language));
        lv_label_set_text(s_ota_hint, "");
    } else if (status.state == OTA_STATE_CONFIRM) {
        lv_label_set_text(s_ota_line, device_text(DEVICE_TEXT_OTA_PRESS, language));
        lv_label_set_text(s_ota_hint, device_text(DEVICE_TEXT_OTA_OTHER_CANCELS, language));
    } else {
        lv_label_set_text(s_ota_line, device_text(DEVICE_TEXT_OTA_RESTARTING, language));
        lv_label_set_text(s_ota_hint, "");
    }
    s_ota_serial_shown = status.serial;
    s_ota_percent_shown = percent;
}

/* True when the window took the press. While it is up every press is its:
 * the screen under it is covered, and a press that worked it unseen would be
 * a surprise after the update. */
static bool ui_ota_handle_input(board_input_action_t action)
{
    if (!s_ota_visible) return false;
    if (s_ota_state == OTA_STATE_CONFIRM) {
        if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
            (void)ota_update_confirm();
        } else if (action != BOARD_INPUT_ACTION_ENCODER_LEFT &&
                   action != BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            /* A turn is not an answer: the knob is also the volume, and
             * somebody reaching for it has not decided anything. */
            ota_update_cancel();
        }
    }
    return true;
}

static void ui_quick_set_y(void *target, int32_t value)
{
    lv_obj_set_y((lv_obj_t *)target, (int32_t)value);
}

/* The volume under a finger, which covers the footer's reading on its way along
 * the right edge: built here for the reason the quick panel is, an allocation on
 * the gesture would be a press away from the pool running out. */
#define UI_VOLUME_OVERLAY_W 156
#define UI_VOLUME_OVERLAY_H 64
#define UI_VOLUME_OVERLAY_MS 1200U
static lv_obj_t *s_volume_overlay;
static lv_obj_t *s_volume_overlay_text;
static uint32_t s_volume_overlay_shown_ms;
/* A plain line along the right edge, where the finger turns the volume:
 * nothing on the player says that is where it is (Ден, 2026-12-10). Only a
 * pointer, brought up by a tap on the footer's volume - not a second level,
 * and not shown while the volume is being turned. */
#define UI_VOLUME_HINT_W 6
#define UI_VOLUME_HINT_EDGE 8
#define UI_VOLUME_HINT_H (TFT_HEIGHT * 3 / 5)
#define UI_VOLUME_HINT_MS 2000U
static lv_obj_t *s_volume_hint;
static uint32_t s_volume_hint_shown_ms;

static void ui_volume_overlay_create(void)
{
    s_volume_overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_volume_overlay);
    lv_obj_remove_flag(s_volume_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_volume_overlay, UI_VOLUME_OVERLAY_W, UI_VOLUME_OVERLAY_H);
    lv_obj_set_pos(s_volume_overlay, (TFT_WIDTH - UI_VOLUME_OVERLAY_W) / 2,
                   (TFT_HEIGHT - UI_VOLUME_OVERLAY_H) / 2);
    ui_paint(s_volume_overlay, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_volume_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_volume_overlay, 8, 0);
    ui_paint(s_volume_overlay, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_volume_overlay, 1, 0);
    lv_obj_add_flag(s_volume_overlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *icon = lv_image_create(s_volume_overlay);
    lv_obj_remove_style_all(icon);
    lv_image_set_src(icon, &ui_feed_icon_volume_16);
    lv_obj_set_size(icon, 16, 16);
    lv_image_set_scale(icon, 512);
    lv_obj_set_pos(icon, 20, (UI_VOLUME_OVERLAY_H - 16) / 2);
    ui_paint(icon, UI_PAINT_RECOLOR, UI_ROLE_TEXT, 0);
    lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);

    s_volume_overlay_text = lv_label_create(s_volume_overlay);
    lv_obj_set_style_text_font(s_volume_overlay_text, &ui_font_bold_digits_40, 0);
    ui_paint(s_volume_overlay_text, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(s_volume_overlay_text, "");
    lv_obj_align(s_volume_overlay_text, LV_ALIGN_LEFT_MID, 54, 0);

    s_volume_hint = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_volume_hint);
    lv_obj_remove_flag(s_volume_hint, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_volume_hint, UI_VOLUME_HINT_W, UI_VOLUME_HINT_H);
    lv_obj_set_pos(s_volume_hint, TFT_WIDTH - UI_VOLUME_HINT_EDGE - UI_VOLUME_HINT_W,
                   (TFT_HEIGHT - UI_VOLUME_HINT_H) / 2);
    lv_obj_set_style_radius(s_volume_hint, UI_VOLUME_HINT_W / 2, 0);
    // The overlay's speaker's colour: the two say the same thing.
    ui_paint(s_volume_hint, UI_PAINT_BG, UI_ROLE_TEXT, 0);
    lv_obj_set_style_bg_opa(s_volume_hint, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_volume_hint, LV_OBJ_FLAG_HIDDEN);
}

/* The remote's "What's playing?" at work: a note in a disc in the middle of
 * the screen, a ring round it pulsing, from the press until the song is
 * named or the tries run out - a recognition takes seconds, and with nothing
 * to show for them the key got pressed again (Ден, 2026-12-26). Only the
 * ring's border is animated: a small area, and no image is rescaled. */
#define UI_LISTEN_DISC 84
#define UI_LISTEN_RING (UI_LISTEN_DISC + 20)
#define UI_LISTEN_PULSE_MS 650U
static lv_obj_t *s_listen_disc;
static lv_obj_t *s_listen_ring;

static void ui_listen_ring_opa(void *ring, int32_t opa)
{
    lv_obj_set_style_border_opa((lv_obj_t *)ring, (lv_opa_t)opa, 0);
}

static void ui_listen_overlay_create(void)
{
    s_listen_ring = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_listen_ring);
    lv_obj_remove_flag(s_listen_ring, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_listen_ring, UI_LISTEN_RING, UI_LISTEN_RING);
    lv_obj_set_pos(s_listen_ring, (TFT_WIDTH - UI_LISTEN_RING) / 2, (TFT_HEIGHT - UI_LISTEN_RING) / 2);
    lv_obj_set_style_radius(s_listen_ring, LV_RADIUS_CIRCLE, 0);
    ui_paint(s_listen_ring, UI_PAINT_BORDER, UI_ROLE_ACCENT, 0);
    lv_obj_set_style_border_width(s_listen_ring, 4, 0);
    lv_obj_add_flag(s_listen_ring, LV_OBJ_FLAG_HIDDEN);

    s_listen_disc = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_listen_disc);
    lv_obj_remove_flag(s_listen_disc, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_listen_disc, UI_LISTEN_DISC, UI_LISTEN_DISC);
    lv_obj_set_pos(s_listen_disc, (TFT_WIDTH - UI_LISTEN_DISC) / 2, (TFT_HEIGHT - UI_LISTEN_DISC) / 2);
    lv_obj_set_style_radius(s_listen_disc, LV_RADIUS_CIRCLE, 0);
    ui_paint(s_listen_disc, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_listen_disc, LV_OPA_COVER, 0);
    ui_paint(s_listen_disc, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_listen_disc, 1, 0);
    lv_obj_add_flag(s_listen_disc, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *note = lv_image_create(s_listen_disc);
    lv_obj_remove_style_all(note);
    lv_image_set_src(note, &ui_feed_icon_music_note_64);
    lv_obj_set_size(note, 64, 64);
    lv_obj_center(note);
    ui_paint(note, UI_PAINT_RECOLOR, UI_ROLE_ACCENT, 0);
    lv_obj_set_style_image_recolor_opa(note, LV_OPA_COVER, 0);
}

static void ui_listen_overlay_sync(bool listening)
{
    const bool shown = !lv_obj_has_flag(s_listen_disc, LV_OBJ_FLAG_HIDDEN);
    if (listening == shown) return;
    if (listening) {
        lv_obj_remove_flag(s_listen_ring, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_listen_disc, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_listen_ring);
        lv_obj_move_foreground(s_listen_disc);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, s_listen_ring);
        lv_anim_set_exec_cb(&anim, ui_listen_ring_opa);
        lv_anim_set_values(&anim, LV_OPA_COVER, LV_OPA_10);
        lv_anim_set_duration(&anim, UI_LISTEN_PULSE_MS);
        lv_anim_set_reverse_duration(&anim, UI_LISTEN_PULSE_MS);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
        lv_anim_start(&anim);
    } else {
        lv_anim_delete(s_listen_ring, ui_listen_ring_opa);
        lv_obj_add_flag(s_listen_ring, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_listen_disc, LV_OBJ_FLAG_HIDDEN);
    }
}

/* The station the second encoder has turned to, shown in the middle of the
 * screen until the knob rests and it is started (ui_knobs.h). Its own tile
 * rather than the player's title: that is redrawn from the snapshot every
 * pass, and would put back the station still playing between two detents. */
#define UI_KNOB_DIAL_H 56
static lv_obj_t *s_knob_dial_tile;
static lv_obj_t *s_knob_dial_label;
static ui_knobs_dial_t s_knob_dial;

static void ui_knob_dial_create(void)
{
    s_knob_dial_tile = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_knob_dial_tile);
    lv_obj_remove_flag(s_knob_dial_tile, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_knob_dial_tile, TFT_WIDTH - 40, UI_KNOB_DIAL_H);
    lv_obj_set_pos(s_knob_dial_tile, 20, (TFT_HEIGHT - UI_KNOB_DIAL_H) / 2);
    lv_obj_set_style_radius(s_knob_dial_tile, 8, 0);
    ui_paint(s_knob_dial_tile, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_knob_dial_tile, LV_OPA_COVER, 0);
    ui_paint(s_knob_dial_tile, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_knob_dial_tile, 1, 0);
    lv_obj_add_flag(s_knob_dial_tile, LV_OBJ_FLAG_HIDDEN);
    s_knob_dial_label = lv_label_create(s_knob_dial_tile);
    lv_obj_set_width(s_knob_dial_label, TFT_WIDTH - 60);
    lv_label_set_long_mode(s_knob_dial_label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_knob_dial_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_knob_dial_label, UI_FONT_TITLE, 0);
    ui_paint(s_knob_dial_label, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_obj_center(s_knob_dial_label);
}

static void ui_knob_dial_hide(void)
{
    ui_knobs_dial_cancel(&s_knob_dial);
    if (s_knob_dial_tile != NULL && !lv_obj_has_flag(s_knob_dial_tile, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(s_knob_dial_tile, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ui_volume_hint_show(void)
{
    if (lv_obj_has_flag(s_volume_hint, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_remove_flag(s_volume_hint, LV_OBJ_FLAG_HIDDEN);
    }
    s_volume_hint_shown_ms = ui_tick_get_ms();
}

static void ui_volume_overlay_show(void)
{
    char text[8];
    snprintf(text, sizeof(text), "%u", (unsigned int)board_audio_volume());
    ui_set_label_text_if_changed(s_volume_overlay_text, text);
    if (lv_obj_has_flag(s_volume_overlay, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_remove_flag(s_volume_overlay, LV_OBJ_FLAG_HIDDEN);
    }
    s_volume_overlay_shown_ms = ui_tick_get_ms();
}

static void ui_quick_create(void)
{
    s_quick_window = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_quick_window);
    lv_obj_remove_flag(s_quick_window, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_quick_window, UI_QUICK_W, UI_QUICK_H);
    lv_obj_set_pos(s_quick_window, UI_QUICK_X, -UI_QUICK_H);
    ui_paint(s_quick_window, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_quick_window, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_quick_window, 8, 0);
    ui_paint(s_quick_window, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_quick_window, 1, 0);
    lv_obj_add_flag(s_quick_window, LV_OBJ_FLAG_HIDDEN);

    s_quick_bar = lv_obj_create(s_quick_window);
    lv_obj_remove_style_all(s_quick_bar);
    lv_obj_remove_flag(s_quick_bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_quick_bar, UI_QUICK_BAR_X, UI_QUICK_PAD_Y);
    lv_obj_set_size(s_quick_bar, UI_QUICK_BAR_W, UI_QUICK_ROW_COUNT * UI_QUICK_ROW_H);
    lv_obj_set_style_radius(s_quick_bar, 2, 0);
    ui_paint(s_quick_bar, UI_PAINT_BG, UI_ROLE_TRACK, 0);
    lv_obj_set_style_bg_opa(s_quick_bar, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_quick_bar, LV_OBJ_FLAG_HIDDEN);
    s_quick_bar_thumb = lv_obj_create(s_quick_bar);
    lv_obj_remove_style_all(s_quick_bar_thumb);
    lv_obj_remove_flag(s_quick_bar_thumb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(s_quick_bar_thumb, UI_QUICK_BAR_W);
    lv_obj_set_style_radius(s_quick_bar_thumb, 2, 0);
    ui_paint(s_quick_bar_thumb, UI_PAINT_BG, UI_ROLE_ACCENT, 0);
    lv_obj_set_style_bg_opa(s_quick_bar_thumb, LV_OPA_COVER, 0);

    for (unsigned row = 0U; row < UI_QUICK_ROW_COUNT; ++row) {
        /* The row itself is only a fill: it carries the cursor, and the cursor
         * is what says which of the three the knob is on. */
        s_quick_row[row] = lv_obj_create(s_quick_window);
        lv_obj_remove_style_all(s_quick_row[row]);
        lv_obj_remove_flag(s_quick_row[row], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(s_quick_row[row], UI_QUICK_PAD_X - 4,
                       UI_QUICK_PAD_Y + (int)row * UI_QUICK_ROW_H);
        lv_obj_set_size(s_quick_row[row], UI_QUICK_TEXT_W + 8, UI_QUICK_ROW_H);
        lv_obj_set_style_radius(s_quick_row[row], 5, 0);
        ui_paint(s_quick_row[row], UI_PAINT_BG, UI_ROLE_SELECTED, 0);
        lv_obj_set_style_bg_opa(s_quick_row[row], LV_OPA_TRANSP, 0);

        const int text_y = (UI_QUICK_ROW_H - UI_FONT_BODY_LINE_H) / 2;
        s_quick_name[row] = lv_label_create(s_quick_window);
        lv_obj_set_pos(s_quick_name[row], UI_QUICK_PAD_X,
                       UI_QUICK_PAD_Y + (int)row * UI_QUICK_ROW_H + text_y);
        lv_obj_set_size(s_quick_name[row], UI_QUICK_NAME_W, UI_FONT_BODY_LINE_H);
        /* One line, dotted rather than wrapped: a name that wrapped would push
         * the rows below it out of a window whose height is fixed. */
        lv_label_set_long_mode(s_quick_name[row], LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(s_quick_name[row], UI_FONT_BODY, 0);
        ui_paint(s_quick_name[row], UI_PAINT_TEXT, UI_ROLE_SECONDARY, 0);
        lv_label_set_text(s_quick_name[row], "");

        /* The value is pinned to the right of the row, and its colour is what
         * says who the knob belongs to: amber while it is moving this value,
         * ordinary text while it is moving between rows. Without that the two
         * modes look identical and the first turn is a guess. */
        s_quick_value[row] = lv_label_create(s_quick_window);
        lv_obj_set_pos(s_quick_value[row], UI_QUICK_PAD_X + UI_QUICK_NAME_W + 6,
                       UI_QUICK_PAD_Y + (int)row * UI_QUICK_ROW_H + text_y);
        lv_obj_set_size(s_quick_value[row], UI_QUICK_VALUE_W, UI_FONT_BODY_LINE_H);
        lv_label_set_long_mode(s_quick_value[row], LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(s_quick_value[row], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(s_quick_value[row], UI_FONT_BODY, 0);
        ui_paint(s_quick_value[row], UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
        lv_label_set_text(s_quick_value[row], "");

        /* The switch rows get the same widget the settings screen uses, styled
         * the same way: a switch that looked different here would read as a
         * different kind of setting. It sits at the row's right edge, where the
         * reading on the other rows ends. */
        s_quick_switch[row] = lv_switch_create(s_quick_window);
        lv_obj_set_size(s_quick_switch[row], UI_QUICK_SWITCH_W, UI_QUICK_SWITCH_H);
        lv_obj_set_pos(s_quick_switch[row],
                       UI_QUICK_PAD_X + UI_QUICK_TEXT_W - UI_QUICK_SWITCH_W,
                       UI_QUICK_PAD_Y + (int)row * UI_QUICK_ROW_H +
                           (UI_QUICK_ROW_H - UI_QUICK_SWITCH_H) / 2);
        lv_obj_set_style_bg_color(s_quick_switch[row], lv_color_hex(0x546E7A), LV_PART_MAIN);
        ui_paint(s_quick_switch[row], UI_PAINT_BG, UI_ROLE_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(s_quick_switch[row], lv_color_hex(0xECEFF1), LV_PART_KNOB);
        ui_paint(s_quick_switch[row], UI_PAINT_BG, UI_ROLE_TEXT, LV_PART_KNOB | LV_STATE_CHECKED);
        /* The outline is the edit mark on these rows, the way amber text is on
         * the others: transparent until the knob has taken this switch. */
        ui_paint(s_quick_switch[row], UI_PAINT_BORDER, UI_ROLE_ACCENT, LV_PART_MAIN);
        lv_obj_set_style_border_width(s_quick_switch[row], 2, LV_PART_MAIN);
        lv_obj_set_style_border_opa(s_quick_switch[row], LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_add_flag(s_quick_switch[row], LV_OBJ_FLAG_HIDDEN);
    }
}

#define UI_QUICK_MIN_COLOR_NAME UI_MIN_COLOR_ROW_TEXT

/* The window's colours that stay put; the rows' follow the cursor and are set
 * by ui_quick_refresh. */
static void ui_quick_paint_minimal(void)
{
    lv_obj_set_style_bg_color(s_quick_window, lv_color_hex(ui_min_rgb(UI_MIN_ROLE_WINDOW)), 0);
    lv_obj_set_style_border_color(s_quick_window, lv_color_hex(UI_MIN_COLOR_RULE), 0);
    lv_obj_set_style_bg_color(s_quick_bar, lv_color_hex(ui_min_rgb(UI_MIN_ROLE_TRACK)), 0);
    lv_obj_set_style_bg_color(s_quick_bar_thumb, lv_color_hex(ui_min_rgb(UI_MIN_ROLE_THUMB)), 0);
    for (unsigned row = 0U; row < UI_QUICK_ROW_COUNT; ++row) {
        lv_obj_set_style_bg_color(s_quick_row[row], lv_color_hex(ui_min_rgb(UI_MIN_ROLE_TRACK)),
                                  0);
        lv_obj_set_style_border_color(s_quick_row[row], lv_color_hex(UI_MIN_COLOR_ACCENT), 0);
    }
}

/* The window in the minimal style: the same objects, dressed like its lists.
 * A ruled edge instead of a tile, the cursor a lighter row with the accent
 * stripe at its left, the values in the accent, and words instead of the
 * switches - the settings screen made that call already. */
static void ui_quick_restyle_minimal(void)
{
    lv_obj_set_style_radius(s_quick_window, 2, 0);
    lv_obj_set_style_radius(s_quick_bar, 0, 0);
    lv_obj_set_style_radius(s_quick_bar_thumb, 0, 0);
    lv_obj_set_width(s_quick_bar, 2);
    lv_obj_set_width(s_quick_bar_thumb, 2);
    for (unsigned row = 0U; row < UI_QUICK_ROW_COUNT; ++row) {
        const int32_t row_y = UI_QUICK_PAD_Y + (int32_t)row * UI_QUICK_ROW_H;
        const int32_t text_y = row_y + (UI_QUICK_ROW_H - UI_MIN_BODY_LINE_H) / 2;
        lv_obj_set_style_radius(s_quick_row[row], 0, 0);
        lv_obj_set_style_border_side(s_quick_row[row], LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_width(s_quick_row[row], 3, 0);
        lv_obj_set_style_border_opa(s_quick_row[row], LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_font(s_quick_name[row], UI_MIN_FONT_BODY, 0);
        lv_obj_set_y(s_quick_name[row], text_y);
        lv_obj_set_height(s_quick_name[row], UI_MIN_BODY_LINE_H);
        lv_obj_set_style_text_font(s_quick_value[row], UI_MIN_FONT_BODY, 0);
        lv_obj_set_y(s_quick_value[row], text_y);
        lv_obj_set_height(s_quick_value[row], UI_MIN_BODY_LINE_H);
    }    ui_quick_paint_minimal();
}

/* The value as the window shows it. Every row is read from where the value
 * actually lives - the timer service, the settings this task holds - so a
 * change made from the web page appears here without anything telling us.
 *
 * Short, because a row is a name and a value side by side: the alarm's hour
 * *is* its "on", and the switches are one word. */
/* The nudge goes to the player as a command and comes back through the
 * board, a pass or two later. Steps taken quicker than that count on from
 * the last one sent, or a fast turn would send the same value twice. */
#define UI_LEVEL_NUDGE_SENT_MS 600U
static int s_level_nudge_sent;
static uint32_t s_level_nudge_sent_ms;
static bool s_level_nudge_sending;

static int ui_level_nudge_now(void)
{
    if (s_level_nudge_sending &&
        (uint32_t)(ui_tick_get_ms() - s_level_nudge_sent_ms) < UI_LEVEL_NUDGE_SENT_MS) {
        return s_level_nudge_sent;
    }
    s_level_nudge_sending = false;
    int db = 0;
    (void)board_audio_level_nudge(&db);
    return db;
}

static void ui_level_nudge_step(int direction)
{
    int next = ui_level_nudge_now() + (direction > 0 ? 1 : -1);
    if (next > AUDIO_LEVEL_NUDGE_LIMIT_DB) next = AUDIO_LEVEL_NUDGE_LIMIT_DB;
    if (next < -AUDIO_LEVEL_NUDGE_LIMIT_DB) next = -AUDIO_LEVEL_NUDGE_LIMIT_DB;
    const player_command_t command = {
        .kind = PLAYER_COMMAND_LEVEL_NUDGE,
        .source = AUDIO_SOURCE_INTERNET_RADIO,
        .item_index = PLAYER_ITEM_NONE,
        .level_nudge_db = (int8_t)next,
    };
    if (!player_control_post(&command)) return;
    s_level_nudge_sent = next;
    s_level_nudge_sent_ms = ui_tick_get_ms();
    s_level_nudge_sending = true;
    ESP_LOGI(TAG, "quick panel: station nudge %+d dB", next);
}

static void ui_quick_value_text(ui_quick_item_t item, char *out, size_t size)
{
    switch (item) {
    case UI_QUICK_ITEM_SLEEP: {
        const uint16_t minutes = sleep_timer_service_minutes();
        if (minutes == 0U) {
            snprintf(out, size, "%s", ui_text(DEVICE_TEXT_OFF));
        } else {
            snprintf(out, size, "%u %s", (unsigned)minutes,
                     ui_text(DEVICE_TEXT_MINUTES_SHORT));
        }
        break;
    }
    case UI_QUICK_ITEM_ALARM:
    case UI_QUICK_ITEM_ALARM_OFF:
    case UI_QUICK_ITEM_LIKE:
    case UI_QUICK_ITEM_DISLIKE:
    case UI_QUICK_ITEM_BT_OUTPUT:
        /* All are switches, and a switch says it itself. The alarm's hour is
         * not put here either: there is no room beside the switch on the
         * narrowest panel, and the strip's bell already says it is armed. */
        if (size > 0U) out[0] = '\0';
        break;
    case UI_QUICK_ITEM_BRIGHTNESS:
        if (ui_auto_backlight_leads()) {
            snprintf(out, size, "%u%% %s", (unsigned)s_device_settings.brightness,
                     ui_text(DEVICE_TEXT_AUTO_SHORT));
        } else {
            snprintf(out, size, "%u%%", (unsigned)s_device_settings.brightness);
        }
        break;
    case UI_QUICK_ITEM_BASS:
    case UI_QUICK_ITEM_TREBLE: {
        const int db = item == UI_QUICK_ITEM_BASS ? (int)s_device_settings.tone_bass
                                                  : (int)s_device_settings.tone_treble;
        // Zero without a sign: "+0 dB" reads as a boost that is not there.
        if (db == 0) snprintf(out, size, "0 %s", ui_text(DEVICE_TEXT_DB_SHORT));
        else snprintf(out, size, "%+d %s", db, ui_text(DEVICE_TEXT_DB_SHORT));
        break;
    }
    case UI_QUICK_ITEM_LEVEL_NUDGE: {
        const int db = ui_level_nudge_now();
        if (db == 0) snprintf(out, size, "0 %s", ui_text(DEVICE_TEXT_DB_SHORT));
        else snprintf(out, size, "%+d %s", db, ui_text(DEVICE_TEXT_DB_SHORT));
        break;
    }
    case UI_QUICK_ITEM_LOUDNESS:
        snprintf(out, size, "%s",
                 ui_text(s_device_settings.loudness == DEVICE_LOUDNESS_WEAK     ? DEVICE_TEXT_LOUDNESS_WEAK
                         : s_device_settings.loudness == DEVICE_LOUDNESS_MEDIUM ? DEVICE_TEXT_LOUDNESS_MEDIUM
                         : s_device_settings.loudness == DEVICE_LOUDNESS_STRONG ? DEVICE_TEXT_LOUDNESS_STRONG
                                                                                : DEVICE_TEXT_OFF));
        break;
    default:
        if (size > 0U) out[0] = '\0';
        break;
    }
}

/* The window as tall as `rows` functions, with the spare row widgets taken off
 * screen. Called when the count changes, which is rare - the module answering
 * or going quiet - and never per frame. */
static void ui_quick_layout_rows(uint8_t rows)
{
    if (rows == 0U) rows = 1U;
    if (rows > (uint8_t)UI_QUICK_ROW_COUNT) rows = (uint8_t)UI_QUICK_ROW_COUNT;
    s_quick_rows_shown = rows;
    lv_obj_set_size(s_quick_window, UI_QUICK_W, UI_QUICK_H_FOR(rows));
    for (unsigned row = 0U; row < UI_QUICK_ROW_COUNT; ++row) {
        const bool used = row < rows;
        if (used) {
            lv_obj_remove_flag(s_quick_row[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_quick_name[row], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_quick_row[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_quick_name[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_quick_value[row], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_quick_switch[row], LV_OBJ_FLAG_HIDDEN);
        }
        /* Which of the two the used rows show is the item's business, and
         * ui_quick_refresh() settles it on the same pass. */
    }
}

static bool ui_quick_switch_state(ui_quick_item_t item)
{
    switch (item) {
    case UI_QUICK_ITEM_ALARM: return s_device_settings.alarm.enabled;
    case UI_QUICK_ITEM_ALARM_OFF: return s_device_settings.alarm_off.enabled;
    case UI_QUICK_ITEM_BT_OUTPUT: return s_device_settings.bt_output;
    case UI_QUICK_ITEM_LIKE: return s_track_marks == 1;
    case UI_QUICK_ITEM_DISLIKE: return s_track_marks == 2;
    default: break;
    }
    return false;
}

static void ui_quick_refresh(void)
{
    if (s_quick_window == NULL) return;
    const uint8_t rows = ui_quick_menu_visible_count(&s_quick);
    if (rows != s_quick_rows_shown) ui_quick_layout_rows(rows);
    if (rows > (uint8_t)UI_QUICK_ROW_COUNT) {
        const int track = (int)UI_QUICK_ROW_COUNT * UI_QUICK_ROW_H;
        const int thumb = LV_MAX(track * (int)UI_QUICK_ROW_COUNT / (int)rows, UI_QUICK_BAR_THUMB_MIN_H);
        const int last_top = (int)rows - (int)UI_QUICK_ROW_COUNT;
        lv_obj_set_height(s_quick_bar_thumb, thumb);
        lv_obj_set_y(s_quick_bar_thumb, (track - thumb) * (int)s_quick.top / last_top);
        lv_obj_remove_flag(s_quick_bar, LV_OBJ_FLAG_HIDDEN);
    } else if (!lv_obj_has_flag(s_quick_bar, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(s_quick_bar, LV_OBJ_FLAG_HIDDEN);
    }
    const uint8_t cursor = ui_quick_menu_cursor_row(&s_quick);
    /* One comparison for the whole window rather than one per row: the cursor
     * and the mode are single values, and when either moves two rows change. */
    const bool marks_stale =
        cursor != s_quick_cursor_shown || s_quick.editing != s_quick_editing_shown;
    const bool minimal = s_built_style == DEVICE_STYLE_MINIMAL;
    for (unsigned row = 0U; row < UI_QUICK_ROW_COUNT; ++row) {
        const ui_quick_item_t item = ui_quick_menu_row_item(&s_quick, (uint8_t)row);
        const bool item_moved = item != s_quick_item_shown[row];
        const bool is_cursor = (uint8_t)row == cursor && item != UI_QUICK_ITEM_COUNT;
        const bool taken = is_cursor && s_quick.editing;
        if (item_moved) {
            s_quick_item_shown[row] = item;
            /* An empty row happens on a board whose module is not answering:
             * three rows of window, two functions in it. */
            lv_label_set_text(s_quick_name[row],
                              item == UI_QUICK_ITEM_COUNT
                                  ? ""
                                  : ui_quick_item_label(item, s_device_settings.language));
            s_quick_value_shown[row][0] = '\0';
        }
        // The minimal style says a switch's state in a word, as a value.
        const bool is_switch =
            !minimal && item != UI_QUICK_ITEM_COUNT && ui_quick_item_is_switch(item);
        if (item_moved) {
            /* One of the two per row, and the other out of the way: they share
             * the row's right edge. */
            if (is_switch) {
                lv_obj_add_flag(s_quick_value[row], LV_OBJ_FLAG_HIDDEN);
                lv_obj_remove_flag(s_quick_switch[row], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_quick_switch[row], LV_OBJ_FLAG_HIDDEN);
                if (item != UI_QUICK_ITEM_COUNT) {
                    lv_obj_remove_flag(s_quick_value[row], LV_OBJ_FLAG_HIDDEN);
                }
            }
        }
        if (is_switch) {
            const bool on = ui_quick_switch_state(item);
            if (item_moved || on != s_quick_switch_shown[row]) {
                s_quick_switch_shown[row] = on;
                if (on) lv_obj_add_state(s_quick_switch[row], LV_STATE_CHECKED);
                else lv_obj_remove_state(s_quick_switch[row], LV_STATE_CHECKED);
            }
        } else {
            char value[sizeof(s_quick_value_shown[0])];
            if (minimal && item != UI_QUICK_ITEM_COUNT && ui_quick_item_is_switch(item)) {
                snprintf(value, sizeof(value), "%s",
                         ui_text(ui_quick_switch_state(item) ? DEVICE_TEXT_ON : DEVICE_TEXT_OFF));
            } else {
                ui_quick_value_text(item, value, sizeof(value));
            }
            if (minimal && taken) {
                // The value the knob owns, as on the settings screen.
                char plain[sizeof(value)];
                snprintf(plain, sizeof(plain), "%s", value);
                snprintf(value, sizeof(value), "\u2039 %.20s \u203a", plain);
            }
            if (strcmp(value, s_quick_value_shown[row]) != 0) {
                snprintf(s_quick_value_shown[row], sizeof(s_quick_value_shown[row]), "%s", value);
                lv_label_set_text(s_quick_value[row], value);
            }
        }
        if (!marks_stale && !item_moved) continue;
        lv_obj_set_style_bg_opa(s_quick_row[row], is_cursor ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        if (minimal) {
            lv_obj_set_style_border_opa(s_quick_row[row], is_cursor ? LV_OPA_COVER : LV_OPA_TRANSP,
                                        0);
            lv_obj_set_style_text_color(
                s_quick_name[row],
                lv_color_hex(is_cursor ? UI_MIN_COLOR_TEXT : UI_QUICK_MIN_COLOR_NAME), 0);
            lv_obj_set_style_text_color(s_quick_value[row], lv_color_hex(UI_MIN_COLOR_ACCENT), 0);
            continue;
        }
        lv_obj_set_style_text_color(s_quick_name[row],
                                    lv_color_hex(is_cursor ? ui_hex(UI_ROLE_TEXT) : ui_hex(UI_ROLE_SECONDARY)), 0);
        lv_obj_set_style_text_color(s_quick_value[row],
                                    lv_color_hex(taken ? ui_hex(UI_ROLE_ACCENT) : ui_hex(UI_ROLE_TEXT)), 0);
        lv_obj_set_style_border_opa(s_quick_switch[row],
                                    taken ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
    }
    s_quick_cursor_shown = cursor;
    s_quick_editing_shown = s_quick.editing;
}

static void ui_quick_hidden_cb(lv_anim_t *anim)
{
    (void)anim;
    if (s_quick_window != NULL) lv_obj_add_flag(s_quick_window, LV_OBJ_FLAG_HIDDEN);
}

/* Down from the top edge, and back up.
 *
 * The window's own area is what each frame of this costs - the window plus the
 * strip it uncovers - so it is affordable where a full-screen animation is
 * not. UI_QUICK_SLIDE_MS at 0 turns the whole thing into one placement. */
static void ui_quick_slide(bool down)
{
    if (s_quick_window == NULL) return;
    lv_anim_delete(s_quick_window, ui_quick_set_y);
    /* Off the top by its own height, not by the tallest the window can be: a
     * three-row window parked at -UI_QUICK_H would leave a band of it on the
     * screen, and the slide would start from the wrong place. */
    const int32_t to = down ? UI_QUICK_Y : -(int32_t)lv_obj_get_height(s_quick_window);
    if (UI_QUICK_SLIDE_MS == 0U) {
        lv_obj_set_y(s_quick_window, to);
        if (!down) lv_obj_add_flag(s_quick_window, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, s_quick_window);
    lv_anim_set_exec_cb(&anim, ui_quick_set_y);
    lv_anim_set_values(&anim, lv_obj_get_y(s_quick_window), to);
    lv_anim_set_duration(&anim, UI_QUICK_SLIDE_MS);
    /* Slowing into place: a linear slide of a solid block reads as a jump on
     * a panel this size. */
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    if (!down) lv_anim_set_completed_cb(&anim, ui_quick_hidden_cb);
    lv_anim_start(&anim);
}

static void ui_quick_show(void)
{
    if (s_quick_window == NULL) return;
    s_quick_visible = true;
    /* Filled before it is on screen: the first frame of the slide already
     * carries the rows and the cursor. Every cache is put out of date first,
     * because what was drawn last time was another screen's worth of state. */
    for (unsigned row = 0U; row < UI_QUICK_ROW_COUNT; ++row) {
        s_quick_item_shown[row] = UI_QUICK_ITEM_COUNT;
        s_quick_value_shown[row][0] = '\0';
    }
    s_quick_cursor_shown = UI_QUICK_CURSOR_NONE;
    ui_quick_refresh();
    /* Above the top edge by the height it has just been given, so the slide
     * starts off screen whatever the row count turned out to be. */
    lv_obj_set_y(s_quick_window, -(int32_t)lv_obj_get_height(s_quick_window));
    lv_obj_remove_flag(s_quick_window, LV_OBJ_FLAG_HIDDEN);
    /* Which rows it came up with, because the one that can be missing is the
     * Bluetooth row and the reason is never on the screen: the module answers a
     * good ten seconds after a boot, and until then the panel is one row
     * shorter. */
    ESP_LOGI(TAG, "quick panel: %u rows (bluetooth row %s)",
             (unsigned)s_quick_rows_shown,
             ui_quick_menu_item_visible(&s_quick, UI_QUICK_ITEM_BT_OUTPUT) ? "yes" : "no");
    ui_quick_slide(true);
}

static void ui_quick_hide(void)
{
    if (s_quick_window == NULL || !s_quick_visible) return;
    s_quick_visible = false;
    ui_quick_slide(false);
}

/* One detent on the row the knob owns. Each row is applied the way its own
 * setting already is elsewhere in this file, deliberately: the quick panel is
 * another way to reach these settings, not another place where they are written. */
static void ui_quick_apply_step(int direction)
{
    switch (s_quick.item) {
    case UI_QUICK_ITEM_SLEEP: {
        const uint16_t next = ui_quick_sleep_step(sleep_timer_service_minutes(), direction);
        sleep_timer_service_set(next);
        ESP_LOGI(TAG, "quick panel: sleep timer %u min", (unsigned)next);
        break;
    }
    case UI_QUICK_ITEM_ALARM: {
        /* A switch, so either direction flips it - and the click comes here
         * as a step up. A knob that only turned the alarm on clockwise would
         * need a second guess to turn it off. */
        const bool next = !s_device_settings.alarm.enabled;
        if (!device_settings_set_alarm_enabled(&s_device_settings, next)) {
            ESP_LOGW(TAG, "quick panel: the alarm switch was not saved");
            break;
        }
        device_settings_publish(&s_device_settings);
        ESP_LOGI(TAG, "quick panel: alarm %s", next ? "on" : "off");
        break;
    }
    case UI_QUICK_ITEM_ALARM_OFF: {
        const bool next = !s_device_settings.alarm_off.enabled;
        if (!device_settings_set_alarm_off_enabled(&s_device_settings, next)) {
            ESP_LOGW(TAG, "quick panel: the switch-off alarm's switch was not saved");
            break;
        }
        device_settings_publish(&s_device_settings);
        ESP_LOGI(TAG, "quick panel: switch-off alarm %s", next ? "on" : "off");
        break;
    }
    case UI_QUICK_ITEM_BT_OUTPUT: {
        const bool next = !s_device_settings.bt_output;
        if (!device_settings_set_bt_output(&s_device_settings, next)) {
            ESP_LOGW(TAG, "quick panel: the Bluetooth switch was not saved");
            break;
        }
        ui_apply_bt_output();
        device_settings_publish(&s_device_settings);
        ESP_LOGI(TAG, "quick panel: sound over Bluetooth %s", next ? "on" : "off");
        break;
    }
    case UI_QUICK_ITEM_LIKE:
    case UI_QUICK_ITEM_DISLIKE:
        ui_submit_rating(s_quick.item == UI_QUICK_ITEM_LIKE ? PLAYER_COMMAND_TOGGLE_LIKE
                                                            : PLAYER_COMMAND_TOGGLE_DISLIKE);
        break;
    case UI_QUICK_ITEM_BRIGHTNESS:
        ui_brightness_step(direction);
        break;
    case UI_QUICK_ITEM_BASS:
    case UI_QUICK_ITEM_TREBLE:
        ui_tone_setting_step(s_quick.item == UI_QUICK_ITEM_BASS, direction);
        break;
    case UI_QUICK_ITEM_LEVEL_NUDGE:
        ui_level_nudge_step(direction);
        break;
    case UI_QUICK_ITEM_LOUDNESS: {
        // Round the four either way, off included, as the settings row does.
        const unsigned count = DEVICE_LOUDNESS_STRONG + 1U;
        const unsigned next = (s_device_settings.loudness + count + (direction > 0 ? 1U : count - 1U)) % count;
        /* In the background: written here, a detent held the screen until
         * the card had the file back, and the word under the arrows caught up
         * seconds after the knob (Ден, 2026-12-16). */
        if (!device_settings_save_loudness_later(&s_device_settings, next)) {
            ESP_LOGW(TAG, "quick panel: loudness was not saved");
            break;
        }
        ui_apply_tone();
        device_settings_publish(&s_device_settings);
        ESP_LOGI(TAG, "quick panel: loudness %u", next);
        break;
    }
    default:
        break;
    }
}

/* Which rows the panel has, asked every pass because two of them come and
 * go: the Bluetooth row is there while the module answers and the player is
 * not listening to a phone - sending the sound to a speaker while a phone is
 * feeding it is the one combination the module cannot do - and the station's
 * nudge while a station plays. */
static void ui_quick_sync_rows(void)
{
    const bool bluetooth = board_has_bluetooth() && bt_link_alive() &&
                           ui_player_state_source(&s_player_ui) != AUDIO_SOURCE_BLUETOOTH;
    ui_quick_menu_set_visible(&s_quick, UI_QUICK_ITEM_BT_OUTPUT, bluetooth);
    ui_quick_menu_set_visible(&s_quick, UI_QUICK_ITEM_LEVEL_NUDGE, board_audio_level_nudge(NULL));
    ui_quick_menu_set_visible(&s_quick, UI_QUICK_ITEM_LIKE, s_track_marks >= 0);
    ui_quick_menu_set_visible(&s_quick, UI_QUICK_ITEM_DISLIKE, s_track_marks >= 0);
}

static void ui_quick_poll(uint32_t now_ms)
{
    if (s_quick_window == NULL) return;
    ui_quick_sync_rows();
    if (!s_quick.open) return;
    /* An untouched panel closes itself, because while it is up the knob is
     * not the volume. And the screensaver coming up closes it too: what is
     * behind a dark panel is not a setting anybody is reading. */
    if (ui_quick_menu_idle_expired(&s_quick, now_ms) || s_saver_view.active) {
        ui_quick_menu_close(&s_quick);
        ui_quick_hide();
        return;
    }
    /* Values move under the panel: the web page has the same settings,
     * and the sleep timer counts down on its own. */
    ui_quick_refresh();
}

/* One step of volume, from the knob on the player or from the remote's key
 * anywhere. Reaches the audio path at once - it is one atomic store, and the
 * next PCM block is already attenuated. Saving is what has to wait: writing
 * settings.csv per click stalled this task long enough that clicks queued up
 * and then arrived in a burst. */
static void ui_volume_step(int step)
{
    if (s_muted) {
        /* A volume key while muted is "sound, please": the level comes back
         * first and the step lands on it. */
        s_muted = false;
        board_audio_set_volume(s_muted_level);
    }
    const uint8_t volume = audio_volume_step(board_audio_volume(), step);
    ws_volume(volume);
    board_audio_set_volume(volume);
    s_device_settings.volume = volume;
    s_volume_save_pending = true;
    s_volume_changed_ms = ui_tick_get_ms();
    /* Per detent, not per save: the web slider has to follow the knob while
     * it is being turned, and the save is a second and a half behind on
     * purpose. */
    device_settings_publish(&s_device_settings);
    ui_update_footer();
}

static void ui_mute_toggle(void)
{
    if (s_muted) {
        s_muted = false;
        board_audio_set_volume(s_muted_level);
        ESP_LOGI(TAG, "remote: unmuted, back to %u", (unsigned)s_muted_level);
    } else {
        s_muted_level = board_audio_volume();
        s_muted = true;
        board_audio_set_volume(0U);
        ESP_LOGI(TAG, "remote: muted from %u", (unsigned)s_muted_level);
    }
    ui_update_footer();
}

/* A station by its row, both commands straight to the controller - the
 * alarm's route, and for the alarm's reason: ui_submit_player_command()
 * refuses a second command while the first is unconfirmed, and the source
 * and the row are inseparable. The queue keeps the order, and a command is
 * decided when it is dequeued, so the row is read with the radio active. */
static bool ui_start_station_index(size_t index)
{
    if (player_control_station_at(index) == NULL) return false;
    (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_INTERNET_RADIO);
    const player_command_t select = {
        .kind = PLAYER_COMMAND_SELECT_SOURCE,
        .source = AUDIO_SOURCE_INTERNET_RADIO,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (!player_control_post(&select)) {
        ESP_LOGW(TAG, "the player queue is full");
        return false;
    }
    const player_command_t start = {
        .kind = PLAYER_COMMAND_SELECT_ITEM,
        .source = AUDIO_SOURCE_INTERNET_RADIO,
        .item_index = index,
    };
    (void)player_control_post(&start);
    return true;
}

static unsigned ui_station_count(void)
{
    unsigned count = 0U;
    while (count < UI_DIAL_MAX && player_control_station_at(count) != NULL) ++count;
    return count;
}

static void ui_knob_dial_turn(int direction)
{
    if (s_knob_dial_tile == NULL) return;
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    const size_t current = snapshot.active_source == AUDIO_SOURCE_INTERNET_RADIO
                               ? snapshot.active_item_index
                               : 0U;
    const size_t target = ui_knobs_dial_turn(&s_knob_dial, direction, current,
                                             ui_station_count(), ui_tick_get_ms());
    if (!s_knob_dial.pending) return;
    const station_catalog_entry_t *entry = player_control_station_at(target);
    // Numbered from 1, as the list shows them.
    char text[STATION_CATALOG_NAME_MAX_LEN + 8U];
    snprintf(text, sizeof(text), "%u  %s", (unsigned)(target + 1U),
             entry == NULL ? "" : entry->name);
    lv_label_set_text(s_knob_dial_label, text);
    lv_obj_remove_flag(s_knob_dial_tile, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_knob_dial_tile);
}

// The knob has rested on a station, or the player it was turned on has gone.
static void ui_knob_dial_poll(void)
{
    if (s_knob_dial_tile == NULL || !s_knob_dial.pending) return;
    if (ui_player_state_view(&s_player_ui) != UI_PLAYER_VIEW_SOURCE ||
        ui_player_state_source(&s_player_ui) != AUDIO_SOURCE_INTERNET_RADIO) {
        ui_knob_dial_hide();
        return;
    }
    size_t target;
    if (!ui_knobs_dial_due(&s_knob_dial, ui_tick_get_ms(), &target)) return;
    ui_knob_dial_hide();
    ESP_LOGI(TAG, "second encoder: station %u", (unsigned)(target + 1U));
    (void)ui_start_station_index(target);
}

static void ui_dial_station(unsigned number)
{
    if (number == 0U) return;
    ESP_LOGI(TAG, "remote: station %u", number);
    if (!ui_start_station_index(number - 1U)) return;
    s_autoplay_pending = false;
    if (lv_screen_active() != s_source_screen) ui_load_source_screen(AUDIO_SOURCE_INTERNET_RADIO);
    s_waiting_for_source_item = false;
}

static audio_source_t ui_source_of_action(board_input_action_t action)
{
    switch (action) {
    case BOARD_INPUT_ACTION_SOURCE_RADIO: return AUDIO_SOURCE_INTERNET_RADIO;
    case BOARD_INPUT_ACTION_SOURCE_USB: return AUDIO_SOURCE_USB;
    case BOARD_INPUT_ACTION_SOURCE_SD: return AUDIO_SOURCE_SD;
    case BOARD_INPUT_ACTION_SOURCE_BLUETOOTH: return AUDIO_SOURCE_BLUETOOTH;
    case BOARD_INPUT_ACTION_SOURCE_YANDEX: return AUDIO_SOURCE_YANDEX;
    case BOARD_INPUT_ACTION_SOURCE_DLNA: return AUDIO_SOURCE_DLNA;
    case BOARD_INPUT_ACTION_SOURCE_FM: return AUDIO_SOURCE_FM;
    default: return AUDIO_SOURCE_NONE;
    }
}

/* A source key on the remote: the source picks up where it was left - the
 * radio's last station, Yandex's, the server's place, the file on that
 * volume - the way autoplay resumes the last source at power-on, and through
 * autoplay's own steps, which know what each source has to wait for. Asked
 * for by Ден, 2026-10-29: radio, then Yandex, then back to the radio, and
 * the station from before plays at once.
 *
 * The list instead, as before, when there is nothing to resume (a volume
 * with no file of its own, Yandex or the server never played), when the
 * network it needs is down - the list says so - and when the key names the
 * source already playing: pressed again, it is the way to that source's
 * list, and restarting what plays would be no answer. */
/* The file a volume would resume, from its own resume point. */
static bool ui_volume_resume_file(audio_source_t source, char *out, size_t size)
{
    out[0] = '\0';
    if (!audio_source_is_files(source)) return false;
    return device_settings_volume_file(
        &s_device_settings, source == AUDIO_SOURCE_SD ? FILE_BROWSER_SD_ROOT : FILE_BROWSER_USB_ROOT,
        out, size);
}

static void ui_remote_open_source(audio_source_t source, bool from_web)
{
    /* A newer key replaces a resume still under way: left armed, the drive's
     * resume finished after the card's key and the drive came up instead
     * (reported on the forum 2026-10-31). */
    if (s_autoplay_pending && s_autoplay_target != AUDIO_SOURCE_NONE) {
        s_autoplay_pending = false;
        s_autoplay_target = AUDIO_SOURCE_NONE;
    }
    player_snapshot_t snapshot;
    player_control_get_snapshot(&snapshot);
    char path[DEVICE_LAST_FILE_MAX];
    const bool volume_has_file = ui_volume_resume_file(source, path, sizeof(path));
    const ui_autoplay_action_t action = ui_autoplay_decide_for(
        &s_device_settings, source, volume_has_file, snapshot.usb_media, snapshot.sd_media, true,
        BOARD_HAS_YANDEX_MUSIC, BOARD_HAS_DLNA, board_has_bluetooth(), ui_fm_tuner_answered());
    const bool network = action == UI_AUTOPLAY_RADIO || action == UI_AUTOPLAY_YANDEX ||
                         action == UI_AUTOPLAY_DLNA;
    const bool resume = network || action == UI_AUTOPLAY_FILE;
    if (!resume || (network && !snapshot.wifi_connected) ||
        snapshot.active_source == source) {
        ui_show_source();
        /* The rotor never played has no wave to resume, and its list opens on
         * this screen alone: the source is chosen by starting a wave there.
         * From the web page that left the radio the source and the browser
         * on its stations, the tab seemingly dead (forum, 2026-12-16). The
         * page lists the waves of the source that is selected, so it is
         * selected here, as the page's own row click would. */
        if (from_web && source == AUDIO_SOURCE_YANDEX && snapshot.active_source != source &&
            yandex_auth_is_authorized()) {
            const player_command_t command = {
                .kind = PLAYER_COMMAND_SELECT_SOURCE,
                .source = AUDIO_SOURCE_YANDEX,
                .item_index = PLAYER_ITEM_NONE,
            };
            (void)ui_submit_player_command(&command);
        }
        return;
    }
    ESP_LOGI(TAG, "remote: resuming source %d", (int)source);
    s_autoplay_target = source;
    s_autoplay_select_sent = false;
    s_autoplay_volume_has_file = volume_has_file;
    s_autoplay_for_alarm = false;
    s_autoplay_pending = true;
    s_autoplay_started_ms = ui_tick_get_ms();
}

/* The source key waiting, acted on once the controller has taken the last
 * command. Pressed while a select was still unconfirmed, the key used to be
 * refused by the command gate and lost - "the remote did not react", then
 * the next key switched to the source before it. The latest key wins, and
 * the gate's own timeout bounds the wait. */
/* Between two sources the snapshot can read none for a moment; that is not a
 * source anybody chose, so the one before it is what Back returns to. */
static void ui_track_previous_source(const player_snapshot_t *snapshot)
{
    const audio_source_t active = snapshot->active_source;
    if (active == AUDIO_SOURCE_NONE || active == s_last_seen_source) return;
    s_previous_source = s_last_seen_source;
    s_last_seen_source = active;
}

static void ui_remote_source_poll(void)
{
    const int requested =
        atomic_exchange_explicit(&s_web_source_request, AUDIO_SOURCE_NONE, memory_order_acq_rel);
    if (requested != AUDIO_SOURCE_NONE) {
        s_remote_source_waiting = (audio_source_t)requested;
        s_remote_source_from_web = true;
    }
    if (s_remote_source_waiting == AUDIO_SOURCE_NONE) return;
    if (ui_player_state_is_pending(&s_player_ui)) return;
    const audio_source_t source = s_remote_source_waiting;
    const bool from_web = s_remote_source_from_web;
    s_remote_source_waiting = AUDIO_SOURCE_NONE;
    s_remote_source_from_web = false;
    /* Through the home screen's own path, which is what knows whether the
     * source is on this board, has its network, and how it opens. A source
     * not on the menu is a key that does nothing, quietly. */
    /* The FM key too when the tuner did not answer: see ui_fm_tuner_answered(). */
    if (source == AUDIO_SOURCE_FM && !ui_fm_tuner_answered()) return;
    if (source == AUDIO_SOURCE_BLUETOOTH && !bt_link_alive()) {
        ESP_LOGW(TAG, "remote: Bluetooth key, but the module does not answer on its UART");
        return;
    }
    if (ui_menu_select_source(&s_menu, source)) ui_remote_open_source(source, from_web);
}

/* A remote seek key: the knob's scrub, opened at the position playing now if
 * it is not open yet, a step per press, and the jump made by
 * ui_remote_seek_poll() once the keys have been left alone. Only on the
 * player of something that can be scrubbed - USB, the card, DLNA - and not
 * under the settings or the quick panel, where there is no bar to watch. */
static void ui_remote_seek(int direction)
{
    if (s_ota_visible || s_settings_open || s_quick.open) return;
    if (lv_screen_active() != s_source_screen) return;
    if (!ui_seek_is_active(&s_player_seek)) {
        if (!ui_seek_available()) return;
        ui_begin_seek();
        if (!ui_seek_is_active(&s_player_seek)) return;
    }
    if (ui_seek_nudge(&s_player_seek, direction, ui_tick_get_ms())) ui_update_footer();
}

static void ui_remote_seek_poll(uint32_t now_ms)
{
    if (ui_seek_due(&s_player_seek, now_ms)) ui_commit_seek();
}

/* The keys a remote has and the case does not. True when the action was one
 * of them, whatever it did: they are handled here, before any screen, because
 * Vol+ has to be volume on every screen and a digit a station from anywhere.
 * The exception is Settings, whose knob is spoken for row by row: there only
 * the sound keys act. */
static bool ui_handle_remote_action(board_input_action_t action)
{
    switch (action) {
    case BOARD_INPUT_ACTION_VOLUME_UP:
        ui_volume_step(ui_encoder_volume_step());
        return true;
    case BOARD_INPUT_ACTION_VOLUME_DOWN:
        ui_volume_step(-ui_encoder_volume_step());
        return true;
    case BOARD_INPUT_ACTION_MUTE:
        ui_mute_toggle();
        return true;
    case BOARD_INPUT_ACTION_PLAY_PAUSE:
        ui_toggle_playback();
        return true;
    case BOARD_INPUT_ACTION_SLEEP_CYCLE: {
        const uint16_t next = ui_quick_sleep_step(sleep_timer_service_minutes(), 1);
        sleep_timer_service_set(next);
        ESP_LOGI(TAG, "remote: sleep timer %u min", (unsigned)next);
        return true;
    }
    case BOARD_INPUT_ACTION_SPDIF_TOGGLE:
        ui_toggle_spdif_output();
        return true;
    case BOARD_INPUT_ACTION_SEEK_BACK:
    case BOARD_INPUT_ACTION_SEEK_FORWARD:
        ui_remote_seek(action == BOARD_INPUT_ACTION_SEEK_FORWARD ? 1 : -1);
        return true;
    case BOARD_INPUT_ACTION_LISTEN: {
        // The player says no to anything but a station that is playing.
        const player_command_t listen = {.kind = PLAYER_COMMAND_LISTEN};
        (void)player_control_post(&listen);
        return true;
    }
    case BOARD_INPUT_ACTION_LIKE:
        ui_submit_like_press(false);
        return true;
    case BOARD_INPUT_ACTION_DISLIKE:
        ui_submit_like_press(true);
        return true;
    default:
        break;
    }
    if (s_settings_open) {
        /* The rest would work the screens under the settings list. */
        return action == BOARD_INPUT_ACTION_LIST ||
               (action >= BOARD_INPUT_ACTION_DIGIT_0 && action <= BOARD_INPUT_ACTION_DIGIT_9) ||
               ui_source_of_action(action) != AUDIO_SOURCE_NONE;
    }
    if (action >= BOARD_INPUT_ACTION_DIGIT_0 && action <= BOARD_INPUT_ACTION_DIGIT_9) {
        /* A station number is the radio's: dialled while a file or a Yandex
         * station plays, the digits do nothing rather than switch the source
         * under the listener. */
        player_snapshot_t snapshot;
        player_control_get_snapshot(&snapshot);
        if (snapshot.active_source != AUDIO_SOURCE_INTERNET_RADIO) return true;
        const unsigned digit = (unsigned)(action - BOARD_INPUT_ACTION_DIGIT_0);
        ui_dial_station(ui_station_dial_press(&s_dial, digit, ui_station_count(), ui_tick_get_ms()));
        return true;
    }
    if (action == BOARD_INPUT_ACTION_LIST) {
        ui_show_station_list();
        return true;
    }
    if (action == BOARD_INPUT_ACTION_SOURCE_PREVIOUS) {
        // Nothing before this one yet: a key that does nothing, quietly.
        if (s_previous_source != AUDIO_SOURCE_NONE) {
            s_remote_source_waiting = s_previous_source;
            s_remote_source_from_web = false;
            ui_remote_source_poll();
        }
        return true;
    }
    const audio_source_t source = ui_source_of_action(action);
    if (source != AUDIO_SOURCE_NONE) {
        // Now if the controller is free, else as soon as it is.
        s_remote_source_waiting = source;
        s_remote_source_from_web = false;
        ui_remote_source_poll();
        return true;
    }
    return false;
}

/* Turns the remote's navigation keys - and its Play/Pause, which in a menu
 * starts what is highlighted - into what they mean on this screen
 * (ui_remote_keys.h), opening the list first where that is the answer. */
static board_input_action_t ui_remote_keys_apply(board_input_action_t action)
{
    const lv_obj_t *screen = lv_screen_active();
    ui_remote_screen_t kind = UI_REMOTE_SCREEN_OTHER;
    if (s_ota_visible || s_settings_open || s_quick.open) {
        kind = UI_REMOTE_SCREEN_OTHER;
    } else if (screen == s_source_screen) {
        kind = UI_REMOTE_SCREEN_PLAYER;
    } else if (screen == s_menu_screen || screen == s_feed_screen ||
               screen == s_station_list_screen || screen == s_yandex_screen) {
        kind = UI_REMOTE_SCREEN_CHOOSER;
    }
    /* OK over a scrub is the knob's press - the jump now - rather than the
     * list it opens on the player otherwise. */
    if (kind == UI_REMOTE_SCREEN_PLAYER && action == BOARD_INPUT_ACTION_REMOTE_OK &&
        ui_seek_is_active(&s_player_seek)) {
        ui_commit_seek();
        return BOARD_INPUT_ACTION_NONE;
    }
    const ui_remote_step_t step = ui_remote_keys_translate(action, kind);
    if (step.open_list) {
        const audio_source_t source = ui_player_state_source(&s_player_ui);
        /* A phone has no list to open, and a list that would not open is a
         * key that does nothing rather than one that turns the volume. */
        if (source == AUDIO_SOURCE_BLUETOOTH) return BOARD_INPUT_ACTION_NONE;
        ui_open_source_list(source);
        if (lv_screen_active() == s_source_screen) return BOARD_INPUT_ACTION_NONE;
    }
    return step.action;
}

/* The player screen while it waits for the network. The wait stops the
 * source, and the view machine takes a stop for the home screen at once - so
 * the knob went to a menu that was not on screen, and with the network gone
 * for good the listener could not get off the player to another source (Ден,
 * 2026-11-16). Here it is the player's: the knob is the volume, and the hold
 * gives up the wait and goes home. */
static bool ui_network_wait_input(board_input_action_t action)
{
    if (!s_autoplay_network_held || lv_screen_active() != s_source_screen) return false;
    if (action == BOARD_INPUT_ACTION_ENCODER_LONG) {
        s_autoplay_pending = false;
        s_autoplay_network_held = false;
        ui_autoplay_retry_disarm(&s_autoplay_retry);
        ESP_LOGI(TAG, "autoplay: the wait for the network left for the home screen");
        ui_load_menu_screen();
    } else if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
               action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
        ui_volume_step(action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? ui_encoder_volume_step()
                                                                  : -ui_encoder_volume_step());
    }
    // Anything else would start or browse a source there is no network for.
    return true;
}

static void ui_handle_input(board_input_action_t action)
{
    /* Before the screensaver, and from every screen: holding F1 means sleep
     * wherever the user is, and having to wake the clock first only to hold
     * the same button again would be a puzzle, not a feature. */
    if (action == BOARD_INPUT_ACTION_SLEEP_LONG) {
        s_sleep_fading = false;  /* about to sleep anyway, and by request */
        ui_enter_deep_sleep();
        return;
    }
    /* The look at the clock wakes nothing and counts as nobody at the
     * controls; anything else pressed while it is up only takes it down. */
    if (action == BOARD_INPUT_ACTION_PEEK) {
        weather_report_t report;
        ui_peek_press(&s_peek, &s_saver_view, weather_current(&report), ui_tick_get_ms());
        return;
    }
    const bool peeked = ui_peek_cancel(&s_peek);
    ui_sleep_fade_cancel();
    /* Somebody is up before the alarm is: the panel is theirs again. Before
     * the screensaver's own wake, so the level this puts back is the one the
     * saver then keeps. */
    if (s_alarm_boot_dark) {
        s_alarm_boot_dark = false;
        ui_backlight_apply(s_device_settings.brightness);
    }
    /* A press that only wakes the screensaver goes no further: with the panel
     * dark nobody could see what it would have done. */
    if (ui_screensaver_wake(&s_saver, s_device_settings.screensaver, ui_tick_get_ms()) ||
        peeked) {
        return;
    }
    action = ui_remote_keys_apply(action);
    if (action == BOARD_INPUT_ACTION_NONE) return;
    if (ui_ota_handle_input(action)) return;

    if (ui_handle_remote_action(action)) return;

    /* The quick panel owns the knob while it is up, so it is asked before any
     * screen's own handler. The settings screen is the exception: there the
     * knob is already spoken for row by row, and a window over that list would
     * cover the very rows it duplicates. */
    if (!s_settings_open) {
        const bool quick_was_open = s_quick.open;
        switch (ui_quick_menu_handle(&s_quick, action, ui_tick_get_ms())) {
        case UI_QUICK_RESULT_OPENED:
            /* A click still waiting out its double-click window would land
             * on the player under the panel - a pause nobody asked for. */
            ui_click_gesture_cancel(&s_player_click);
            ui_click_gesture_cancel(&s_like_click);
            ui_click_gesture_cancel(&s_list_click);
            ui_quick_show();
            return;
        case UI_QUICK_RESULT_CLOSED:
            ui_quick_hide();
            return;
        case UI_QUICK_RESULT_MOVED:
            ui_quick_refresh();
            return;
        case UI_QUICK_RESULT_STEP_UP:
            ui_quick_apply_step(1);
            ui_quick_refresh();
            return;
        case UI_QUICK_RESULT_STEP_DOWN:
            ui_quick_apply_step(-1);
            ui_quick_refresh();
            return;
        case UI_QUICK_RESULT_TOGGLE:
            // A switch flips whichever way it is stepped.
            ui_quick_apply_step(1);
            ui_quick_refresh();
            return;
        default:
            break;
        }
        /* Open, and the press meant nothing to the panel: it is still the
         * panel's press. Letting it through would work the screen underneath
         * while the window covers the part that shows what happened. */
        if (quick_was_open) return;
    }

    /* Anybody touching a control has taken over from the resume, and a browser
     * opening under their hands a second later is not something they asked
     * for. */
    s_dlna_resume_waiting = false;

    // Settings sits outside the player's view state: it shows no source and
    // starts nothing, so making it a fourth view would put an entry in every
    // transition table for no gain. The way out is the long press, and it
    // returns to the main screen.
    if (s_yandex_open) {
        station_list_note_activity(&s_yandex_list, ui_tick_get_ms());
        if (action == BOARD_INPUT_ACTION_ENCODER_LONG ||
            action == BOARD_INPUT_ACTION_ENCODER2_LONG) {
            ui_close_yandex();
        } else if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
                   action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            if (station_list_handle_input(&s_yandex_list, action)) {
                ws_scroll(action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1);
                ui_update_yandex();
            }
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
            const yandex_auth_status_t status = yandex_auth_get_status();
            ui_yandex_view_t view;
            ui_yandex_view_build(&status, yandex_catalog_get_state(),
                                 yandex_catalog_count(), s_device_settings.language, &view);
            if (view.mode == UI_YANDEX_MODE_PAIRING) {
                /* Only a retry: pressing OK during an attempt would do
                 * nothing, and there is no account to re-link here. */
                if (!ui_yandex_view_is_busy(&status)) (void)yandex_auth_begin();
            } else if (view.mode == UI_YANDEX_MODE_LIST) {
                ui_yandex_start_selected();
            } else if (yandex_catalog_get_state() != YANDEX_CATALOG_LOADING) {
                (void)yandex_catalog_request_refresh();
            }
            ui_update_yandex();
        }
        return;
    }
    if (s_settings_open) {
        if (s_about_open) {
            /* One thing on screen and one way off it, like the QR overlay:
             * the press or the hold returns, and the knob has nothing to
             * move. */
            if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON ||
                action == BOARD_INPUT_ACTION_ENCODER_LONG) {
                ui_hide_about();
            }
            return;
        }
        if (s_qr_open) {
            /* One thing on screen and one way off it: the press or the hold
             * returns, and the knob has nothing to move. */
            if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON ||
                action == BOARD_INPUT_ACTION_ENCODER_LONG) {
                ui_hide_qr();
            }
            return;
        }
        if (action == BOARD_INPUT_ACTION_ENCODER_LONG) {
            ui_close_settings();
        } else if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
                   action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            const int direction = action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1;
            if (ui_settings_model_is_editing(&s_settings_model)) {
                ui_settings_change_number(direction);
            } else {
                (void)ui_settings_model_move(&s_settings_model, direction);
            }
            ui_update_settings();
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
            const ui_settings_row_t row = ui_settings_model_row_at(
                &s_settings_model, s_settings_model.cursor);
            if (row.kind == UI_SETTINGS_ROW_BAND) {
                ui_show_qr();
            } else if (row.kind == UI_SETTINGS_ROW_ACTION) {
                ui_show_about();
            } else if (ui_settings_row_is_number(row.id)) {
                /* The click arms and disarms the knob rather than changing
                 * anything: a number has no next value to step to the way a
                 * switch does. */
                (void)ui_settings_model_toggle_edit(&s_settings_model);
            } else if (row.kind == UI_SETTINGS_ROW_GROUP) {
                (void)ui_settings_model_activate(&s_settings_model);
            } else {
                ui_settings_change_selected();
            }
            ui_update_settings();
        }
        return;
    }
    if (ui_network_wait_input(action)) return;
    if (ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_STATION_LIST) {
        station_list_note_activity(&s_station_list, ui_tick_get_ms());
        if (action == BOARD_INPUT_ACTION_ENCODER2_LONG) {
            /* The second encoder's way out: back to what plays, the music
             * left alone - or home, when nothing does. */
            player_snapshot_t snapshot;
            player_control_get_snapshot(&snapshot);
            if (ui_playback_running(&snapshot)) {
                ui_close_station_list_to_source();
            } else {
                ui_show_menu();
            }
        } else if (action == BOARD_INPUT_ACTION_ENCODER_LONG) {
            // Same gesture as on the player screen: hold to leave and stop.
            // Without it the list was a dead end for anyone using the encoder
            // alone, since a short press there selects rather than exits.
            ui_show_menu();
        } else if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
                   action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            if (station_list_handle_input(&s_station_list, action)) { ws_scroll(action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1); ui_update_station_list(); }
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON && ui_list_shows_dlna()) {
            size_t row;
            if (!station_list_get_selection(&s_station_list, &row)) return;
            if (s_browser_has_parent_row && row == 0U) {
                const player_command_t up = {
                    .kind = PLAYER_COMMAND_BROWSE_UP,
                    .source = AUDIO_SOURCE_DLNA,
                    .item_index = PLAYER_ITEM_NONE,
                };
                if (ui_submit_player_command(&up)) ui_note_browse_started();
                return;
            }
            const size_t index = row - ui_browser_row_offset();
            dlna_entry_t entry;
            if (!dlna_source_entry_at(index, &entry)) return;
            /* A row the device cannot play swallows the press rather than
             * sending a command that would be refused further down. The cross
             * on the row has already said why. */
            if (entry.kind == DLNA_ENTRY_ITEM && !entry.playable) return;
            const player_command_t command = {
                .kind = PLAYER_COMMAND_SELECT_ITEM,
                .source = AUDIO_SOURCE_DLNA,
                .item_index = index,
            };
            if (!ui_submit_player_command(&command)) return;
            // Opening a container keeps the browser on screen; the new listing
            // arrives through the snapshot poll. Only a track switches away.
            if (entry.kind == DLNA_ENTRY_CONTAINER) {
                /* And it takes a round trip, or several for a large one. The
                 * rows do not move while it does, so without a word here the
                 * press looks like it was dropped. */
                ui_note_browse_started();
                return;
            }
            /* And it leaves the list in the view state too, for the reason the
             * file browser does: the automatic list-to-player transition only
             * fires for the radio, so without this the encoder stays bound to
             * "select this row" while the player screen is up. */
            ui_leave_station_list();
            ui_load_source_screen(AUDIO_SOURCE_DLNA);
            ui_scroller_set_text(&s_source_title,
                              ui_menu_item_label(UI_MENU_ITEM_DLNA, s_device_settings.language));
            /* Not "opening a file": the track is fetched over the network, and
             * the wait before sound is the server's rather than a disc's. */
            ui_set_state_line(ui_text(DEVICE_TEXT_STATE_CONNECTING), "", false);
            ui_scroller_set_text(&s_source_detail, entry.title);
            ui_set_label_text_if_changed(s_source_stream,
                                         radio_stream_format_codec_name(entry.format));
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON &&
                   ui_player_state_source(&s_player_ui) == AUDIO_SOURCE_FM) {
            size_t index;
            if (!station_list_get_selection(&s_station_list, &index)) return;
            const player_command_t command = {
                .kind = PLAYER_COMMAND_SELECT_ITEM,
                .source = AUDIO_SOURCE_FM,
                .item_index = index,
            };
            if (!ui_submit_player_command(&command)) return;
            /* Back to the digits at once: a preset is heard as soon as the
             * chip has tuned, and the list-to-player step the radio takes on
             * its own only fires for the radio. */
            ui_leave_station_list();
            ui_load_source_screen(AUDIO_SOURCE_FM);
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON && ui_list_shows_files()) {
            size_t row;
            if (!station_list_get_selection(&s_station_list, &row)) return;
            if (s_browser_has_parent_row && row == 0U) {
                const player_command_t up = {
                    .kind = PLAYER_COMMAND_BROWSE_UP,
                    .source = ui_player_state_source(&s_player_ui),
                    .item_index = PLAYER_ITEM_NONE,
                };
                (void)ui_submit_player_command(&up);
                return;
            }
            const size_t index = row - ui_browser_row_offset();
            file_browser_entry_t entry;
            if (!player_control_file_entry_at(index, &entry)) return;
            const audio_source_t source = ui_player_state_source(&s_player_ui);
            const player_command_t command = {
                .kind = PLAYER_COMMAND_SELECT_ITEM,
                .source = source,
                .item_index = index,
            };
            if (!ui_submit_player_command(&command)) return;
            // Opening a directory or a playlist keeps the browser on screen;
            // the new listing arrives through the snapshot poll. Only a file
            // switches to the player.
            if (entry.kind != FILE_BROWSER_ENTRY_FILE) return;
            // Leave the list in the view state too, not just on screen. The
            // automatic list-to-player transition in
            // ui_player_state_apply_snapshot() only fires for the radio, so USB
            // used to sit in the list view behind the player screen until the
            // 10 s idle timeout - and while it did, the encoder was still bound
            // to "select this row", so a press meant as pause restarted the
            // track and F3 did nothing. Every press also refreshed the idle
            // timer, so pressing again pushed the recovery further away.
            ui_leave_station_list();
            ui_load_source_screen(source);
            ui_scroller_set_text(&s_source_title,
                              ui_menu_item_label(source == AUDIO_SOURCE_SD
                                                     ? UI_MENU_ITEM_SD_CARD
                                                     : UI_MENU_ITEM_USB_FILES,
                                                 s_device_settings.language));
            ui_set_state_line(ui_text(DEVICE_TEXT_OPENING_FILE), "", false);
            char label[FILE_BROWSER_NAME_MAX_LEN];
            file_storage_entry_label(index, &entry, label, sizeof(label));
            ui_scroller_set_text(&s_source_detail, label);
            ui_set_label_text_if_changed(s_source_stream,
                                         file_browser_entry_type_label(&entry));
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
            size_t index;
            if (!station_list_get_selection(&s_station_list, &index) ||
                !ui_player_state_can_select_item(&s_player_ui, index)) return;
            const station_catalog_entry_t *entry = player_control_station_at(index);
            const player_command_t command = {
                .kind = PLAYER_COMMAND_SELECT_ITEM,
                .source = AUDIO_SOURCE_INTERNET_RADIO,
                .item_index = index,
            };
            if (!ui_submit_player_command(&command)) return;
            ui_load_source_screen(AUDIO_SOURCE_INTERNET_RADIO);
            if (entry != NULL) ui_scroller_set_text(&s_source_title, entry->name);
            ui_set_state_line("Connecting", "", false);
            ui_scroller_set_text(&s_source_detail,
                                         entry == NULL ? "" : entry->name);
            char stream_text[32];
            ui_radio_stream_text_for_url(stream_text, sizeof(stream_text),
                                         entry == NULL ? NULL : entry->url);
            ui_set_label_text_if_changed(s_source_stream, stream_text);
        }
        return;
    }
    if (ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_SOURCE) {
        const audio_source_t source = ui_player_state_source(&s_player_ui);
        const bool has_list = audio_source_is_stations(source) ||
                              audio_source_is_files(source) ||
                              source == AUDIO_SOURCE_DLNA || source == AUDIO_SOURCE_FM;
        if (ui_fm_tune_input(action)) return;
        if (ui_seek_is_active(&s_player_seek)) {
            // Scrubbing owns the knob and the press while it is open, so the
            // volume and the play/pause click are unreachable and cannot be
            // triggered by accident by the gesture that chooses a position.
            if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
                action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
                if (ui_seek_move(&s_player_seek,
                                 action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1)) {
                    ui_update_footer();
                }
                return;
            }
            if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
                ui_commit_seek();
                return;
            }
            /* Every other button abandons the scrub rather than doing its own
             * job on top of it: a mode with only one way out is a trap. The
             * two that leave the screen go on to do that as well, since
             * closing the mode changes nothing about what is playing. */
            ui_end_seek();
            if (action != BOARD_INPUT_ACTION_ENCODER_LONG) {
                return;
            }
        }
        /* The second encoder's turn is the Prev and Next keys - but not on
         * the rotor, where Prev is the like key and a turn back would mark a
         * track nobody meant to, and not straight away on the radio. */
        if (action == BOARD_INPUT_ACTION_ENCODER2_LEFT ||
            action == BOARD_INPUT_ACTION_ENCODER2_RIGHT) {
            const bool forward = action == BOARD_INPUT_ACTION_ENCODER2_RIGHT;
            if (source == AUDIO_SOURCE_INTERNET_RADIO) {
                ui_knob_dial_turn(forward ? 1 : -1);
                return;
            }
            if (source == AUDIO_SOURCE_YANDEX && !forward) return;
            action = forward ? BOARD_INPUT_ACTION_BTN_NEXT : BOARD_INPUT_ACTION_BTN_PREV;
        }
        // Held on the rotor: the like, the one key it has no other way to.
        if (action == BOARD_INPUT_ACTION_ENCODER2_LONG) {
            if (source == AUDIO_SOURCE_YANDEX) ui_submit_like_press(false);
            return;
        }
        if (action == BOARD_INPUT_ACTION_ENCODER_LONG) {
            // Leaving the screen entirely, so a click waiting out its window
            // must not land on the home screen.
            ui_click_gesture_cancel(&s_player_click);
            ui_click_gesture_cancel(&s_like_click);
            ui_click_gesture_cancel(&s_list_click);
            ui_show_menu();
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
            /* Every press, whether or not this screen has a list behind it.
             *
             * It used to be taken only when it had one, and a source of none
             * is a screen with none: after a boot where autoplay opened the
             * player and the start it asked for never happened, the screen sat
             * saying "stopped" with the press dead - the home screen was the
             * only way out, and the one control that means "play" did nothing.
             * The command was never the problem: TOGGLE on a stopped player
             * decides START_SAVED, and the executor adopts the radio when no
             * source has been chosen yet, which is exactly what a press there
             * should do.
             *
             * Double click opens the list, triple click starts scrubbing, and
             * both leave playback alone; the single click that toggles
             * play/pause is delivered later, from the poll loop, once no
             * further press has arrived. */
            /* The tuner has a third press too: tuning by hand. */
            const bool tunable = source == AUDIO_SOURCE_FM &&
                                 (ui_player_state_playback(&s_player_ui) ==
                                      PLAYER_PLAYBACK_PLAYING ||
                                  ui_player_state_playback(&s_player_ui) == PLAYER_PLAYBACK_PAUSED);
            switch (ui_click_gesture_press(&s_player_click, ui_tick_get_ms(),
                                           ui_seek_available() || tunable)) {
            case UI_CLICK_DOUBLE:
                /* Only where there is one to open. With no source the double
                 * is spent rather than acted on, and the single that follows
                 * it is what starts the music. */
                if (has_list) ui_open_source_list(source);
                break;
            case UI_CLICK_TRIPLE:
                if (source == AUDIO_SOURCE_FM) {
                    ui_begin_fm_tune();
                } else {
                    ui_begin_seek();
                }
                break;
            default:
                break;
            }
        } else if (action == BOARD_INPUT_ACTION_ENCODER2_BUTTON) {
            /* The list at once where nothing else is on this press; where
             * scrubbing or tuning is, a single waits out the window for the
             * double, from the poll loop. */
            const bool tunable = source == AUDIO_SOURCE_FM &&
                                 (ui_player_state_playback(&s_player_ui) ==
                                      PLAYER_PLAYBACK_PLAYING ||
                                  ui_player_state_playback(&s_player_ui) == PLAYER_PLAYBACK_PAUSED);
            // Doubled on the rotor it is the dislike, as the like key's is.
            const bool rotor = source == AUDIO_SOURCE_YANDEX;
            if (!ui_seek_available() && !tunable && !rotor) {
                if (has_list) ui_open_source_list(source);
            } else if (ui_click_gesture_press(&s_list_click, ui_tick_get_ms(), false) ==
                       UI_CLICK_DOUBLE) {
                if (rotor) {
                    ui_submit_like_press(true);
                } else if (source == AUDIO_SOURCE_FM) {
                    ui_begin_fm_tune();
                } else {
                    ui_begin_seek();
                }
            }
        } else if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
                   action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            // The encoder was unused on this screen, which is why volume gets
            // it: no gesture has to be given up to make room.
            ui_volume_step(action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? ui_encoder_volume_step()
                                                                       : -ui_encoder_volume_step());
        } else if (action == BOARD_INPUT_ACTION_BTN_PREV ||
                   action == BOARD_INPUT_ACTION_BTN_NEXT) {
            const bool forward = action == BOARD_INPUT_ACTION_BTN_NEXT;
            player_command_t command = {
                .source = source,
                .item_index = PLAYER_ITEM_NONE,
            };
            if (source == AUDIO_SOURCE_YANDEX) {
                /* The rotor's chain runs one way only - there is no previous
                 * track to go back to - so on this source the two keys are not
                 * a pair: forward asks for the next track, and back carries
                 * both marks. A double press is the rejection, delivered at
                 * once; the single press waits out its window in the poll
                 * loop, which is the cost of the second gesture and is not
                 * felt on an action nothing is waiting for. */
                if (!forward) {
                    if (ui_click_gesture_press(&s_like_click, ui_tick_get_ms(), false) ==
                        UI_CLICK_DOUBLE) {
                        ui_submit_like_press(true);
                    }
                    return;
                }
                command.kind = PLAYER_COMMAND_NEXT_TRACK;
            } else if (has_list || source == AUDIO_SOURCE_BLUETOOTH ||
                       source == AUDIO_SOURCE_FM) {
                /* The phone's queue has both directions, and no list on this
                 * side to page through: the keys go straight to it. On the
                 * tuner they seek up and down the band. */
                command.kind = forward ? PLAYER_COMMAND_NEXT_ITEM
                                       : PLAYER_COMMAND_PREVIOUS_ITEM;
            } else {
                return;
            }
            (void)ui_submit_player_command(&command);
        }
        return;
    }
    if (s_device_settings.home_screen == DEVICE_HOME_SCREEN_FEED &&
        lv_screen_active() == s_feed_screen) {
        if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
            action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            /* Reversed here and nowhere else: the common menu semantics, the
             * volume and the lists keep their direction. */
            ui_feed_model_move(&s_feed_model,
                               ui_feed_model_turn_step(action == BOARD_INPUT_ACTION_ENCODER_RIGHT,
                                                       s_device_settings.feed_reverse));
            /* The feed is also a source chooser (WS_YELLOW), but it has its
             * own input branch and never reaches ui_menu_handle_input().
             * Drive the same yellow/white encoder pulse here as in the
             * ordinary source menu. */
            ws_scroll(action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1);
            ui_update_feed_screen();
        } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
            const ui_feed_item_t item = ui_feed_model_selected(&s_feed_model);
            if (item == UI_FEED_SETTINGS) {
                ui_show_settings();
            } else if (ui_network_source_blocked((ui_menu_item_t)item, s_feed_notice) ||
                       ui_bluetooth_source_blocked((ui_menu_item_t)item, s_feed_notice)) {
                return;
            } else if (item == UI_FEED_YANDEX) {
                /* Not a source yet - the account is linked here, and playback
                 * arrives in a later step. */
                ui_set_label_text_if_changed(s_feed_notice, "");
                ui_show_yandex();
            } else {
                audio_source_t source = AUDIO_SOURCE_NONE;
                if (!ui_feed_model_activate(item, &source)) {
                    ui_set_label_text_if_changed(s_feed_notice,
                                                 ui_text(DEVICE_TEXT_NOT_AVAILABLE_YET));
                    return;
                }
                ui_set_label_text_if_changed(s_feed_notice, "");
                (void)ui_menu_select_source(&s_menu, source);
                ui_show_source();
            }
        }
        return;
    }
    if (ui_menu_handle_input(&s_menu, action)) {
        // The source menu uses the yellow strip mode. Move its white highlight
        // on every successful encoder step, just like the station/Yandex lists.
        if (action == BOARD_INPUT_ACTION_ENCODER_LEFT ||
            action == BOARD_INPUT_ACTION_ENCODER_RIGHT) {
            ws_scroll(action == BOARD_INPUT_ACTION_ENCODER_RIGHT ? 1 : -1);
        }
        // Clears the "insert a drive" notice as soon as the user moves on.
        ui_set_label_text_if_changed(s_menu_notice, "");
        ui_update_menu_highlight();
    } else if (action == BOARD_INPUT_ACTION_ENCODER_BUTTON) {
        if (ui_menu_selection_is_settings(&s_menu)) {
            ui_show_settings();
            return;
        }
        const ui_menu_item_t item = (ui_menu_item_t)ui_menu_selected_index(&s_menu);
        if (ui_network_source_blocked(item, s_menu_notice) ||
            ui_bluetooth_source_blocked(item, s_menu_notice)) {
            return;
        }
        if (ui_menu_selected_index(&s_menu) == (uint8_t)UI_MENU_ITEM_YANDEX_MUSIC) {
            ui_show_yandex();
            return;
        }
        ui_show_source();
    }
}

// Defined beside the player's update, which it belongs with.
static void ui_update_min_spectrum(uint32_t now_ms);

/* Keeps the resume point current. Written from the poll loop rather than at
 * the moment of selection because this is the one place that sees both the
 * active source and the file the USB player actually opened; the setters skip
 * a write when nothing changed, so this does not hammer the flash. */
/* Every marquee on the device, moved one frame. Driven from the poll loop
 * rather than from an LVGL animation because the offset is a function of the
 * clock: a frame missed while the decoder holds a core catches up instead of
 * leaving the line behind. Only the screen on show is walked - the rest are on
 * parents LVGL is not drawing. */
static void ui_scroll_tick(void)
{
    const ui_text_scroll_mode_t mode = s_device_settings.scroll == DEVICE_SCROLL_LEFT
                                           ? UI_TEXT_SCROLL_LEFT
                                           : UI_TEXT_SCROLL_BOUNCE;
    const uint32_t now = ui_tick_get_ms();
    lv_obj_t *active = lv_screen_active();
    if (active == s_source_screen) {
        ui_scroller_tick(&s_source_title, mode, now);
        ui_scroller_tick(&s_source_detail, mode, now);
        ui_minimal_tick(mode, now);
        ui_update_min_spectrum(now);
#if UI_SRC_FM_TEXT_ROW
        if (s_fm_text.box != NULL) ui_scroller_tick(&s_fm_text, mode, now);
#endif
    } else if (active == s_station_list_screen) {
        for (size_t row = 0; row < UI_STATION_LIST_MAX_ROWS; ++row) {
            ui_scroller_tick(&s_station_list_rows[row], mode, now);
        }
        ui_min_list_tick(&s_min_stations, mode, now);
    } else if (active == s_yandex_screen) {
        for (size_t row = 0; row < UI_YANDEX_LIST_ROWS; ++row) {
            ui_scroller_tick(&s_yandex_rows[row], mode, now);
        }
        ui_min_list_tick(&s_min_yandex, mode, now);
    } else if (active == s_settings_screen) {
        ui_min_list_tick(&s_min_settings, mode, now);
    }
}

/* The frequency the tuner settled on, whether or not autoplay is on: coming
 * back to FM means coming back to it. The setter skips an unchanged value. */
static void ui_remember_fm(const player_snapshot_t *snapshot)
{
    if (snapshot->active_source != AUDIO_SOURCE_FM || snapshot->fm_khz == 0U) return;
    // Not every step of the knob: flash has an erase budget. Kept on closing.
    if (ui_fm_tune_is_active(&s_fm_tune)) return;
    (void)device_settings_set_fm_frequency(&s_device_settings, snapshot->fm_khz);
}

static void ui_remember_playing(const player_snapshot_t *snapshot)
{
    if (!s_device_settings.autoplay) return;
    switch (snapshot->active_source) {
    case AUDIO_SOURCE_INTERNET_RADIO:
        (void)device_settings_set_last_source(&s_device_settings,
                                              DEVICE_LAST_SOURCE_INTERNET_RADIO);
        return;
    case AUDIO_SOURCE_YANDEX: {
        /* The station by identity, asked of the controller for the reason the
         * file path is: the row on screen moves while a station plays on, and
         * the dashboard can hand the rows out in another order next time. */
        char id[DEVICE_LAST_YANDEX_ID_MAX];
        char name[DEVICE_LAST_YANDEX_NAME_MAX];
        char from[DEVICE_LAST_YANDEX_FROM_MAX];
        if (!player_control_playing_yandex_station(id, sizeof(id), name, sizeof(name), from,
                                                   sizeof(from))) {
            // Nothing has been started yet - leave the previous point alone.
            return;
        }
        (void)device_settings_set_last_source(&s_device_settings, DEVICE_LAST_SOURCE_YANDEX);
        (void)device_settings_set_last_yandex(&s_device_settings, id, name, from);
        return;
    }
    case AUDIO_SOURCE_DLNA: {
        /* Where on the server, not which row: a listing is fetched fresh every
         * time and a server is free to renumber its rows, so the row that
         * played today is a different album tomorrow. The server's own uuid and
         * its object ids are what survive a power cut. */
        char server[DEVICE_LAST_DLNA_SERVER_MAX];
        char container[DEVICE_LAST_DLNA_ID_MAX];
        char title[DEVICE_LAST_DLNA_TITLE_MAX];
        char track[DEVICE_LAST_DLNA_ID_MAX];
        if (!dlna_source_playing_point(server, sizeof(server), container, sizeof(container),
                                       title, sizeof(title), track, sizeof(track))) {
            // Browsing without playing must not erase the previous point.
            return;
        }
        (void)device_settings_set_last_source(&s_device_settings, DEVICE_LAST_SOURCE_DLNA);
        (void)device_settings_set_last_dlna(&s_device_settings, server, container, track, title);
        return;
    }
    case AUDIO_SOURCE_FM:
        (void)device_settings_set_last_source(&s_device_settings, DEVICE_LAST_SOURCE_FM);
        return;
    case AUDIO_SOURCE_BLUETOOTH:
        /* Written as soon as the source is active, not when sound arrives: the
         * phone decides that, and waiting for a phone is the normal state of
         * this screen rather than an unfinished one. */
        (void)device_settings_set_last_source(&s_device_settings,
                                              DEVICE_LAST_SOURCE_BLUETOOTH);
        return;
    case AUDIO_SOURCE_SD:
    case AUDIO_SOURCE_USB: {
        (void)device_settings_set_last_source(&s_device_settings,
                                              snapshot->active_source == AUDIO_SOURCE_SD
                                                  ? DEVICE_LAST_SOURCE_SD
                                                  : DEVICE_LAST_SOURCE_USB);
        /* Asked of the controller rather than built from the snapshot's
         * directory and track name: browsing moves that directory while the
         * track plays on, and the two together then name a file nobody opened.
         *
         * Returning false covers "nothing is playing" as well, which is the
         * old guard: leaving the browser must not erase the previous resume
         * point. */
        char path[FILE_BROWSER_PATH_MAX_LEN];
        if (player_control_playing_file_path(path, sizeof(path))) {
            (void)device_settings_set_last_file(&s_device_settings, path);
        }
        return;
    }
    default:
        return;
    }
}

/* The network went away for good while one of the two streaming sources was
 * playing. Waiting on a screen for a stream that cannot come back is worse than
 * being taken home, and going home also stops the source rather than leaving it
 * retrying behind a screen with nothing to say.
 *
 * Edge-triggered on the setup AP, not on "not connected": between losing a
 * network and giving up there is a retry that usually succeeds within seconds,
 * and throwing the user out of the player every time the air goes quiet would
 * be worse than the wait. */
static void ui_autoplay_hold_for_network(ui_autoplay_action_t action);

/* What happens once it has. Taking the listener home was right while the setup
 * AP was the end of the road; it now listens for the saved networks and goes
 * back to one when it is heard, so the station is waited for on its screen the
 * way autoplay waits for it at boot, and resumed when the network is back.
 * Found on the bench 2026-11-15: the access points switched off under a
 * playing station and back on, and the radio rejoined and stayed on the home
 * screen. The source is still stopped: a stream retrying behind the screen
 * has nothing to reach. */
static void ui_wait_for_network_on_player(audio_source_t source)
{
    const player_command_t stop = {
        .kind = PLAYER_COMMAND_STOP_SOURCE,
        .source = AUDIO_SOURCE_NONE,
        .item_index = PLAYER_ITEM_NONE,
    };
    if (!ui_submit_player_command(&stop)) {
        ui_show_menu();
        return;
    }
    s_autoplay_target = source;
    s_autoplay_select_sent = false;
    s_autoplay_volume_has_file = false;
    s_autoplay_for_alarm = false;
    s_autoplay_pending = true;
    // Already past the boot's wait: there is no lease on its way to wait for.
    s_autoplay_started_ms = ui_tick_get_ms() - UI_AUTOPLAY_NETWORK_WAIT_MS;
    s_autoplay_network_held = false;
    ui_autoplay_hold_for_network(source == AUDIO_SOURCE_YANDEX ? UI_AUTOPLAY_YANDEX
                                 : source == AUDIO_SOURCE_DLNA ? UI_AUTOPLAY_DLNA
                                                               : UI_AUTOPLAY_RADIO);
}

static bool ui_network_lost_for_good(const player_snapshot_t *snapshot)
{
    const bool lost = snapshot->wifi_setup_ap && !s_last_wifi_setup_ap;
    s_last_wifi_setup_ap = snapshot->wifi_setup_ap;
    /* A track - a media server's, a Yandex wave's - is not stopped for the
     * setup AP: its pickup waits for the network and goes on from the byte it
     * stopped at, which a stop and a fresh start would lose. */
    if (lost && snapshot->active_source == AUDIO_SOURCE_INTERNET_RADIO) return true;
    /* Or a source that failed with no network, which is not the network's
     * walk to the setup AP: the next track of a chain is tried three times
     * and then ends in an error, and a drop shorter than that walk left the
     * source failed with the network back. The media server sat stopped like
     * that (Ден, 2026-11-16); waited out, it resumes where the resume point
     * says, as it does at power-on. Once: the failed source stays in the
     * snapshot until the stop sent for it lands, and asked again the stop
     * was refused as busy (bench, 2026-11-16). */
    return !s_autoplay_network_held && !snapshot->wifi_connected &&
           snapshot->playback_state == PLAYER_PLAYBACK_ERROR &&
           (snapshot->active_source == AUDIO_SOURCE_INTERNET_RADIO ||
            snapshot->active_source == AUDIO_SOURCE_YANDEX ||
            snapshot->active_source == AUDIO_SOURCE_DLNA);
}

/* Hands the minimal player what the classic one was just given, read back
 * where the classic screen already decided it: the now-playing lines from
 * ui_update_radio_status(), the state line - retries, errors and all - from
 * its label. Two derivations of one answer is what ui_now_playing.c exists to
 * prevent. Only while the player is on show; the panel is on its screen. */
/* The status row's readings for a minimal screen, as the classic strip
 * reads them. The text goes into the caller's buffers. */
static ui_minimal_status_t ui_minimal_status_now(const player_snapshot_t *snapshot,
                                                 char *clock_text, size_t clock_size,
                                                 char *temperature, size_t temperature_size)
{
    int hour = 0;
    int minute = 0;
    const bool have_time = device_clock_now(&hour, &minute);
    ui_status_clock_text(clock_text, clock_size, have_time, hour, minute);
    temperature[0] = '\0';
    weather_report_t report;
    if (weather_current(&report)) weather_temperature_text(temperature, temperature_size, &report);
    /* The standard strip's rule (ui_status_strip_update_sleep): the timer over
     * the alarm, the bell with no time. Only this task builds it. */
    static char s_mark_text[8];
    const sleep_timer_reading_t reading = sleep_timer_service_reading();
    ui_min_mark_t mark = UI_MIN_MARK_NONE;
    s_mark_text[0] = '\0';
    if (reading.value != 0U) {
        mark = UI_MIN_MARK_SLEEP;
        snprintf(s_mark_text, sizeof(s_mark_text), reading.seconds ? ":%02u" : "%u",
                 (unsigned)reading.value);
    } else if (alarm_config_valid(&s_device_settings.alarm)) {
        mark = UI_MIN_MARK_ALARM;
    }
    return (ui_minimal_status_t){
        .clock = clock_text,
        .temperature = temperature,
        .wifi_bars = ui_status_wifi_bars(snapshot->wifi_rssi_valid, snapshot->wifi_rssi_dbm),
        .wired = snapshot->wired,
        .mark = mark,
        .mark_text = s_mark_text,
    };
}

/* The minimal player's spectrum, about 25 times a second while it is on
 * screen. The transform runs here, on the screen's task, not in the audio
 * path: what it costs is paid only while somebody is looking. */
#define UI_MIN_SPECTRUM_FRAME_MS 40U
static audio_spectrum_t *s_spectrum;
static int16_t *s_spectrum_samples;
static uint32_t s_spectrum_frame_ms;

static void ui_update_min_spectrum(uint32_t now_ms)
{
    if (!ui_minimal_active() || lv_screen_active() != s_source_screen) return;
    const uint32_t elapsed = now_ms - s_spectrum_frame_ms;
    if (elapsed < UI_MIN_SPECTRUM_FRAME_MS) return;
    s_spectrum_frame_ms = now_ms;
    if (s_spectrum == NULL) {
        s_spectrum = heap_caps_malloc(sizeof(*s_spectrum), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_spectrum == NULL) return;
        audio_spectrum_init(s_spectrum);
        s_spectrum_samples = heap_caps_malloc(AUDIO_SPECTRUM_SAMPLES * sizeof(int16_t),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_spectrum_samples == NULL) return;
    }
    if (s_spectrum_samples == NULL) return;
    uint8_t levels[AUDIO_SPECTRUM_BANDS];
    uint32_t rate = 0U;
    /* About 1.9 ms a frame at 20 frames a second, 3.8 % of a core, measured
     * on the bench 2026-12-16 with the buffers in PSRAM. */
    if (board_audio_spectrum_take(s_spectrum_samples, &rate)) {
        audio_spectrum_run(s_spectrum, s_spectrum_samples, rate, elapsed, levels);
    } else {
        // Nothing played since the last frame - a pause, a source that does not come this way.
        audio_spectrum_fall(s_spectrum, elapsed, levels);
    }
    ui_minimal_spectrum(levels, AUDIO_SPECTRUM_BANDS);
}

static void ui_update_minimal(const player_snapshot_t *snapshot)
{
    if (!ui_minimal_active() || lv_screen_active() != s_source_screen) return;
    const audio_source_t source = ui_player_state_source(&s_player_ui);

    ui_minimal_input_t input = {
        .source = source,
        .language = s_device_settings.language,
        .now = &s_now_playing,
        .codec = snapshot->codec,
        .bitrate_kbps = snapshot->bitrate_kbps,
        .sample_rate_hz = snapshot->sample_rate_hz,
        .volume = board_audio_volume(),
        .fm_khz = snapshot->fm_khz,
        .fm_stereo = snapshot->fm_stereo,
        .fm_rds = snapshot->fm_rds,
        .fm_signal = snapshot->fm_signal,
    };
    input.sound_out = bt_link_output_connected()  ? UI_MIN_SOUND_BLUETOOTH
                      : board_audio_spdif_active() ? UI_MIN_SOUND_SPDIF
                                                   : UI_MIN_SOUND_LOCAL;
    input.paused = snapshot->playback_state == PLAYER_PLAYBACK_PAUSED;
    input.tuning = ui_fm_tune_is_active(&s_fm_tune);
    input.fm_digits = lv_label_get_text(s_source_fm_digits);
    input.like = !snapshot->track_likeable  ? -1
                 : snapshot->track_disliked ? 2
                 : snapshot->track_liked    ? 1
                                            : 0;
    input.state = lv_obj_has_flag(s_source_status, LV_OBJ_FLAG_HIDDEN)
                      ? ""
                      : lv_label_get_text(s_source_status);

    // The number is the station's, and the one just picked while the switch is pending.
    if (source == AUDIO_SOURCE_INTERNET_RADIO) {
        size_t pending_item_index;
        input.index = ui_player_state_pending_item(&s_player_ui, &pending_item_index)
                          ? pending_item_index
                          : snapshot->active_item_index;
        input.count = snapshot->item_count;
    }

    char clock_text[8];
    char temperature[16];
    input.status = ui_minimal_status_now(snapshot, clock_text, sizeof(clock_text), temperature,
                                         sizeof(temperature));

    input.have_fill = player_control_input_fill(&input.fill);
    input.have_progress = player_control_track_progress(&input.elapsed_s, &input.total_s);
    // The place aimed at while seeking, as the classic footer shows it.
    input.seeking = ui_seek_is_active(&s_player_seek);
    if (input.seeking) {
        input.have_progress = true;
        input.elapsed_s = ui_seek_target(&s_player_seek);
    }
    ui_minimal_update(&input);
}

static void ui_sync_player_snapshot(const player_snapshot_t *snapshot)
{
    if (snapshot == NULL) return;
    ws_status(snapshot->wifi_connected, snapshot->playback_state == PLAYER_PLAYBACK_PLAYING);
    const ui_player_view_t old_view = ui_player_state_view(&s_player_ui);
    const audio_source_t old_source = ui_player_state_source(&s_player_ui);
    /* The home screens grey out the sources that need a network, and until now
     * nothing redrew them when one arrived: both are painted when the screen
     * is loaded and when a button is pressed, so a device that reached the
     * home screen before the Wi-Fi did - which is the ordinary case, the join
     * takes about three seconds - sat there with the radio and Yandex dimmed
     * until somebody moved the cursor and back. The row was live all along;
     * only the paint was stale.
     *
     * Watched here rather than in the loop because this is where the flag the
     * two screens read is written, and only on the edge: repainting either of
     * them every pass would be a hundred redraws a second for a thing that
     * changes twice a day. */
    const bool wifi_changed = snapshot->wifi_connected != s_last_wifi_connected;
    s_last_wifi_connected = snapshot->wifi_connected;
    if (wifi_changed) ui_refresh_home_screen();
    if (ui_network_lost_for_good(snapshot)) {
        ui_wait_for_network_on_player(snapshot->active_source);
        return;
    }
    s_last_usb_media = snapshot->usb_media;
    s_last_sd_media = snapshot->sd_media;
    s_last_files_entry_count = snapshot->files_entry_count;
    ui_remember_fm(snapshot);
    ui_remember_playing(snapshot);
    if (s_files_unavailable &&
        ui_files_can_open(s_files_unavailable_source,
                          ui_media_for_source(s_files_unavailable_source),
                          s_last_files_entry_count)) {
        // A drive appeared while its "unavailable" screen was open: pick the
        // source up rather than making the user back out and re-enter.
        const player_command_t select = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = s_files_unavailable_source,
            .item_index = PLAYER_ITEM_NONE,
        };
        s_files_unavailable = false;
        s_files_unavailable_source = AUDIO_SOURCE_NONE;
        if (ui_submit_player_command(&select)) {
            s_files_list_open_revision = player_control_listing_revision();
            s_files_list_open_requested = true;
        }
    }
    /* The file can stop under the mode - it ended, it failed, the drive was
     * pulled - and then there is nothing left to scrub. Paused is not one of
     * those: it can only arrive from the web UI while this screen is open, and
     * the position it stopped at is still worth aiming at. */
    /* The tuner can go away under the mode - the web chose another source -
     * and then there is nothing to tune or to put back. */
    if (ui_fm_tune_is_active(&s_fm_tune) && snapshot->active_source != AUDIO_SOURCE_FM) {
        ui_fm_tune_reset(&s_fm_tune);
        s_fm_tune_following = false;
        ui_fm_tune_paint(false);
    }
    if (snapshot->active_source != AUDIO_SOURCE_FM) {
        s_fm_tune_entry_pending = true;
    } else if (s_fm_tune_entry_pending) {
        /* Once per time FM is chosen: the mode can be left and the source
         * stay, and it must not come back by itself. Kept until the tuner has
         * a frequency to begin from. */
        if (!ui_fm_tune_opens_on_entry(player_control_fm_preset_count())) {
            s_fm_tune_entry_pending = false;
        } else if (ui_fm_tune_begin(&s_fm_tune, snapshot->fm_khz, ui_tick_get_ms())) {
            s_fm_tune_following = false;
            ui_fm_tune_paint(true);
            s_fm_tune_entry_pending = false;
        }
    }
    if (ui_seek_is_active(&s_player_seek) &&
        ((!audio_source_is_files(snapshot->active_source) &&
          snapshot->active_source != AUDIO_SOURCE_DLNA) ||
         snapshot->playback_state == PLAYER_PLAYBACK_STOPPED ||
         snapshot->playback_state == PLAYER_PLAYBACK_ERROR)) {
        ui_end_seek();
    }
    /* The card was tried and not found while another source played, and that
     * source plays on: the drive's "unavailable" screen, as if the card's
     * absence had been known before the press - the only difference left
     * between the two volumes. */
    const unsigned int sd_refusals = player_control_sd_refusals();
    if (sd_refusals != s_sd_refusals_seen) {
        s_sd_refusals_seen = sd_refusals;
        if (ui_player_state_refuse_select(&s_player_ui, AUDIO_SOURCE_SD)) {
            s_files_list_open_requested = false;
            if (s_autoplay_target == AUDIO_SOURCE_SD) {
                s_autoplay_pending = false;
                s_autoplay_target = AUDIO_SOURCE_NONE;
            }
            s_files_unavailable = true;
            s_files_unavailable_source = AUDIO_SOURCE_SD;
            s_player_ui.source = AUDIO_SOURCE_SD;
            ui_show_station_list();
        }
    }
    ui_player_state_apply_snapshot(&s_player_ui, snapshot, ui_tick_get_ms());
    if (old_view != ui_player_state_view(&s_player_ui) ||
        old_source != ui_player_state_source(&s_player_ui)) {
        // The player screen went away on its own - a station finished
        // connecting, the source stopped - so a click waiting on it is stale.
        ui_click_gesture_cancel(&s_player_click);
        ui_click_gesture_cancel(&s_like_click);
        ui_click_gesture_cancel(&s_list_click);
        ui_render_player_state();
    }

    if (s_files_list_open_requested &&
        (audio_source_is_files(ui_player_state_source(&s_player_ui)) ||
         ui_list_shows_dlna()) &&
        ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_SOURCE &&
        player_control_listing_revision() != s_files_list_open_revision) {
        s_files_list_open_requested = false;
        ui_show_station_list();
    }

    /* No server, or one that stopped answering, with something playing
     * before it: the notice for a moment, then that source again. Ahead of
     * the resume wait below, whose answer to the same nothing is the
     * browser, left up for good. */
    const ui_dlna_fallback_failure_t dlna_failure = ui_dlna_fallback_note(
        &s_dlna_fallback, snapshot->active_source, player_control_listing_revision(),
        dlna_source_is_searching(), dlna_source_is_open(), dlna_source_at_root(),
        dlna_source_entry_count(), ui_tick_get_ms());
    if (dlna_failure != UI_DLNA_FALLBACK_NOTHING) {
        ESP_LOGI(TAG, "media server %s; back to source %d in %u ms",
                 dlna_failure == UI_DLNA_FALLBACK_NOT_FOUND ? "not found" : "not answering",
                 (int)s_dlna_fallback.back_to, (unsigned)UI_DLNA_FALLBACK_MS);
        s_dlna_resume_waiting = false;
        if (lv_screen_active() != s_station_list_screen) ui_show_station_list();
    }
    const audio_source_t dlna_back_to =
        ui_dlna_fallback_due(&s_dlna_fallback, snapshot->active_source, ui_tick_get_ms());
    if (dlna_back_to != AUDIO_SOURCE_NONE) {
        // The way its own key would start it: its place, not its list.
        s_remote_source_waiting = dlna_back_to;
        s_remote_source_from_web = false;
        ui_remote_source_poll();
    }

    if (s_dlna_resume_waiting) {
        if (snapshot->active_source != AUDIO_SOURCE_DLNA) {
            /* The select is still in the queue: a snapshot read on the pass
             * after the command was posted is older than the command. Giving
             * up here is what made this never fire at all - waiting out the
             * select and the search that follows it is the whole job. */
            if ((uint32_t)(ui_tick_get_ms() - s_dlna_resume_started_ms) >=
                UI_DLNA_RESUME_GIVE_UP_MS) {
                s_dlna_resume_waiting = false;
            }
        } else if (ui_playback_running(snapshot)) {
            // It worked; the player screen is where this already is.
            s_dlna_resume_waiting = false;
        } else if (!dlna_source_is_searching()) {
            if (!s_dlna_resume_settled) {
                s_dlna_resume_settled = true;
                s_dlna_resume_settled_ms = ui_tick_get_ms();
            } else if ((uint32_t)(ui_tick_get_ms() - s_dlna_resume_settled_ms) >=
                       UI_DLNA_RESUME_LIST_DELAY_MS) {
                s_dlna_resume_waiting = false;
                ESP_LOGI(TAG, "the media server resumed nothing; opening the browser");
                ui_show_station_list();
            }
        }
    }

    /* Something was chosen - the wait is over. Left armed, it outlived the
     * station the web picked straight after the source, and fired on a
     * later switch from the web: between the old station's stop and the new
     * one's start the snapshot reads "nothing chosen, stopped" for a pass or
     * two, and the list flashed up over the player. */
    if (s_waiting_for_source_item && snapshot->active_item_index != PLAYER_ITEM_NONE) {
        s_waiting_for_source_item = false;
    }
    if (s_waiting_for_source_item &&
        ui_player_state_list_is_the_only_screen(snapshot->active_source,
                                                snapshot->active_item_index,
                                                snapshot->playback_state,
                                                ui_player_state_is_pending(&s_player_ui)) &&
        (uint32_t)(ui_tick_get_ms() - s_source_item_wait_started_ms) >=
            UI_RADIO_EMPTY_LIST_DELAY_MS) {
        s_waiting_for_source_item = false;
        /* Worth a line: this is the panel following a choice made somewhere
         * else, and when it did not happen the report was "the browser shows
         * the stations and the screen says Stopped". */
        ESP_LOGI(TAG, "source %d is open with nothing playing; showing its list",
                 (int)snapshot->active_source);
        ui_open_source_list(snapshot->active_source);
    }

    if (ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_STATION_LIST) {
        const unsigned int revision = player_control_listing_revision();
        /* A browse that never answered at all - no listing, and not even the
         * revision a refusal moves. The rows are unchanged and correct, so
         * they stay; the bar simply stops sweeping rather than running for the
         * rest of the session.
         *
         * Nothing is written to the notice line here. It is not ours: it
         * carries "Медиасервер не найден в сети" and the drive's messages, and
         * blanking it on the way out of a wait would take one of those with
         * it. */
        if (s_browse_waiting && revision == s_browse_waiting_revision &&
            (uint32_t)(ui_tick_get_ms() - s_browse_waiting_started_ms) >=
                UI_BROWSE_WAIT_TIMEOUT_MS) {
            s_browse_waiting = false;
        }
        const bool refused =
            ui_list_shows_dlna() && !s_browse_waiting && player_control_browse_failed();
        if (refused == lv_obj_has_flag(s_station_list_refused, LV_OBJ_FLAG_HIDDEN)) {
            if (refused) {
                lv_label_set_text(s_station_list_refused, ui_text(DEVICE_TEXT_ERROR_FOLDER_FAILED));
                lv_obj_clear_flag(s_station_list_refused, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_station_list_refused, LV_OBJ_FLAG_HIDDEN);
            }
        }
        /* Every pass, not only when the rows change: the sweeping bar is the
         * one thing on this screen that moves while nothing else does, and it
         * moves because this is called. The rest of the pass costs nothing
         * when the bar is idle - the widget only redraws on a new value. */
        ui_update_list_progress();
        if (ui_list_shows_files() && !s_files_unavailable &&
            !ui_files_media_present(
                ui_media_for_source(ui_player_state_source(&s_player_ui)))) {
            /* The drive left while its own listing was on screen. Nothing
             * refills the rows afterwards - the listing simply empties - so
             * without this the browser stays up as a blank screen. */
            s_files_unavailable = true;
            s_files_unavailable_source = ui_player_state_source(&s_player_ui);
            s_files_listing_revision = revision;
            ui_reset_list_from_snapshot(snapshot);
        } else if ((ui_list_shows_files() || ui_list_shows_dlna()) &&
                   revision != s_files_listing_revision) {
            // A directory or a container was opened or left: the rows now
            // describe different things, so the cursor cannot keep its
            // position.
            s_files_listing_revision = revision;
            ui_reset_list_from_snapshot(snapshot);
        } else if (!s_files_unavailable &&
                   station_list_sync_counts(&s_station_list,
                                            snapshot->item_count + ui_browser_row_offset(),
                                            snapshot->active_item_index == PLAYER_ITEM_NONE
                                                ? PLAYER_ITEM_NONE
                                                : snapshot->active_item_index +
                                                      ui_browser_row_offset())) {
            /* The playlist can be replaced from the web UI while this screen is
             * open, so the count captured at open time may be stale.
             *
             * Never on the notice screen, and that is the load-bearing part:
             * no source is selected there, so the snapshot still describes the
             * radio catalogue. Syncing to its count filled the screen with as
             * many blank rows as there are stations, cursor bar and all, and
             * drew them over the message the screen exists for. */
            ui_update_station_list();
        }
        if (ui_playback_running(snapshot) &&
            station_list_idle_timeout_elapsed(&s_station_list, ui_tick_get_ms(),
                                              s_files_unavailable
                                                  ? UI_FILES_NOTICE_TIMEOUT_MS
                                                  : UI_STATION_LIST_IDLE_TIMEOUT_MS)) {
            ui_close_station_list_to_source();
        }
    }
    ui_update_radio_status(snapshot);
    ui_update_minimal(snapshot);
}

/* Coming back to the phone's screen, which is a handover rather than a start:
 * nothing is played - the phone decides that - so what is waited for is the
 * module taking the I2S bus, and that is read back from the snapshot. */
static void ui_autoplay_bluetooth_step(const player_snapshot_t *snapshot, bool waited)
{
    if (snapshot->active_source == AUDIO_SOURCE_BLUETOOTH) {
        s_autoplay_pending = false;
        ESP_LOGI(TAG, "autoplay: back to the Bluetooth screen after %u ask%s",
                 (unsigned)s_autoplay_bt_attempts, s_autoplay_bt_attempts == 1U ? "" : "s");
        return;
    }
    if ((snapshot->capabilities & PLAYER_CAP_BLUETOOTH) == 0U) {
        /* The module answers about ten seconds after the board does, so a
         * missing capability is not yet an answer. Once the wait is out it is:
         * unplugged, or powered from a rail this board does not control. */
        if (!waited) return;
        s_autoplay_pending = false;
        ESP_LOGW(TAG, "autoplay: the Bluetooth module is not answering");
        ui_show_menu();
        return;
    }
    if (s_autoplay_bt_attempts != 0U &&
        (uint32_t)(ui_tick_get_ms() - s_autoplay_bt_asked_ms) < UI_AUTOPLAY_BT_RETRY_MS) {
        return;
    }
    if (s_autoplay_bt_attempts >= UI_AUTOPLAY_BT_ATTEMPTS) {
        s_autoplay_pending = false;
        ESP_LOGW(TAG, "autoplay: the module would not take the bus; the home screen instead");
        ui_show_menu();
        return;
    }
    (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_BLUETOOTH);
    const player_command_t select = {
        .kind = PLAYER_COMMAND_SELECT_SOURCE,
        .source = AUDIO_SOURCE_BLUETOOTH,
        .item_index = PLAYER_ITEM_NONE,
    };
    /* Straight to the queue, not through ui_submit_player_command(): that gate
     * refuses a second command while the first is unconfirmed, and a select the
     * module refused is never confirmed - so every retry was swallowed by the
     * gate rather than reaching the module, and the count ran out without a
     * single further ask. The same trap the alarm's station fell into. */
    if (!player_control_post(&select)) return;
    ++s_autoplay_bt_attempts;
    s_autoplay_bt_asked_ms = ui_tick_get_ms();
    /* No PLAY after it, unlike every other source: the phone is what starts,
     * and asking it to would have this device deciding for one somebody is
     * holding. The screen goes up on the first ask - it is where the answer
     * will be visible either way. */
    ui_load_source_screen(AUDIO_SOURCE_BLUETOOTH);
    s_waiting_for_source_item = false;
}

/* The volume a file action is about: the one the remote named, or the one
 * the remembered path is on. */
static audio_source_t ui_autoplay_target_source(void)
{
    return s_autoplay_target != AUDIO_SOURCE_NONE ? s_autoplay_target
                                                  : ui_autoplay_source(&s_device_settings);
}

/* Past the network's wait with the network still down. The station used to
 * be started anyway, failed with "could not connect" and was never tried
 * again: after a power cut that took the router down too, the radio sat on
 * that line until it was switched off and on (reported on the forum
 * 2026-11-15). Now its screen goes up saying what it waits for, and the start
 * goes out when the network arrives, however long the router takes.
 *
 * Leaving the screen is the listener taking over, and drops the wait - a
 * station starting by itself minutes after they went elsewhere would be the
 * surprise this is not meant to be. */
static void ui_autoplay_hold_for_network(ui_autoplay_action_t action)
{
    if (s_autoplay_network_held) {
        if (lv_screen_active() == s_source_screen) return;
        s_autoplay_pending = false;
        s_autoplay_network_held = false;
        ESP_LOGI(TAG, "autoplay: dropped, the player was left while waiting for the network");
        return;
    }
    const audio_source_t source = action == UI_AUTOPLAY_YANDEX ? AUDIO_SOURCE_YANDEX
                                  : action == UI_AUTOPLAY_DLNA ? AUDIO_SOURCE_DLNA
                                                               : AUDIO_SOURCE_INTERNET_RADIO;
    s_radio_home_pending = false;
    ui_load_source_screen(source);
    // Nothing has been asked to play, so the "nothing to play" fallback could
    // only take the screen away.
    s_waiting_for_source_item = false;
    ui_set_state_line(ui_text(DEVICE_TEXT_WAITING_NETWORK), "", false);
    s_autoplay_network_held = true;
    ESP_LOGI(TAG, "autoplay: no network yet; waiting for it on the player");
}

/* After autoplay has done its part: the start it sent, sent again while it
 * fails. The same PLAY - the radio's last station, the Yandex station handed
 * over before the first one, both still where autoplay left them. */
static void ui_autoplay_retry_step(const player_snapshot_t *snapshot)
{
    /* With the Wi-Fi gone again the play would only be refused; the wait for
     * the network on the player takes that case. */
    if (!snapshot->wifi_connected) return;
    const player_playback_state_t state = snapshot->playback_state;
    if (!ui_autoplay_retry_due(&s_autoplay_retry, snapshot->active_source,
                               ui_autoplay_retry_failed(snapshot),
                               state == PLAYER_PLAYBACK_PLAYING ||
                                   state == PLAYER_PLAYBACK_PAUSED,
                               ui_tick_get_ms())) {
        return;
    }
    ESP_LOGI(TAG, "autoplay: the start failed; trying again (%u)",
             (unsigned)s_autoplay_retry.attempts);
    const player_command_t play = {
        .kind = PLAYER_COMMAND_PLAY,
        .source = s_autoplay_retry.source,
        .item_index = PLAYER_ITEM_NONE,
    };
    s_autoplay_retry_failures = player_control_start_failures();
    s_autoplay_retry_sending = true;
    (void)ui_submit_player_command(&play);
    s_autoplay_retry_sending = false;
}

static void ui_autoplay_step(const player_snapshot_t *snapshot)
{
    if (!s_autoplay_pending) {
        s_autoplay_for_alarm = false;
        s_autoplay_target = AUDIO_SOURCE_NONE;
        s_autoplay_network_held = false;
        return;
    }
    const ui_autoplay_action_t action =
        s_autoplay_target != AUDIO_SOURCE_NONE
            ? ui_autoplay_decide_for(&s_device_settings, s_autoplay_target,
                                     s_autoplay_volume_has_file, snapshot->usb_media,
                                     snapshot->sd_media, false, BOARD_HAS_YANDEX_MUSIC,
                                     BOARD_HAS_DLNA, board_has_bluetooth(), ui_fm_tuner_answered())
            : (s_autoplay_for_alarm ? ui_autoplay_decide_resume : ui_autoplay_decide)(
                  &s_device_settings, snapshot->usb_media, snapshot->sd_media, false,
                  BOARD_HAS_YANDEX_MUSIC, BOARD_HAS_DLNA, board_has_bluetooth(),
                  ui_fm_tuner_answered());
    const bool waited =
        (uint32_t)(ui_tick_get_ms() - s_autoplay_started_ms) >= UI_AUTOPLAY_WAIT_MS;
    // Hold off only while the answer could still change: a drive that has not
    // shown up yet may still mount.
    if (action == UI_AUTOPLAY_FILE_UNAVAILABLE && !waited) return;
    /* And the Bluetooth module answers about ten seconds after the board does,
     * which is what puts the capability in the snapshot. Selecting the source
     * before that is refused by player_control_decide() - the capability is
     * what it checks - so this waits for it exactly as the drive is waited
     * for. */
    if (action == UI_AUTOPLAY_BLUETOOTH &&
        (snapshot->capabilities & PLAYER_CAP_BLUETOOTH) == 0U && !waited) {
        return;
    }
    /* And a station cannot be selected before there is a network to reach it
     * over. player_control_decide() answers INVALID for a network source while
     * the Wi-Fi is down, which is what "invalid player command kind=0" in the
     * boot log was - kind 0 being SELECT_SOURCE, the first enumerator.
     *
     * That the radio started anyway was luck, not design: the two commands
     * queued below are gated on different fields - the select on the source it
     * names, the play on whatever source is already active - so the play only
     * got through *because* the select had failed and left the active source
     * at none. Half a second's difference in the DHCP lease and it would have
     * been the other way round. Waiting here settles it before either command
     * is written, and takes the failed DNS lookup and its retry with it. */
    const bool waited_for_network =
        (uint32_t)(ui_tick_get_ms() - s_autoplay_started_ms) >= UI_AUTOPLAY_NETWORK_WAIT_MS;
    if ((action == UI_AUTOPLAY_RADIO || action == UI_AUTOPLAY_YANDEX ||
         action == UI_AUTOPLAY_DLNA) &&
        !snapshot->wifi_connected) {
        if (waited_for_network) ui_autoplay_hold_for_network(action);
        return;
    }
    s_autoplay_network_held = false;
    /* The only action that is not settled in one pass: it is confirmed by the
     * snapshot, and until then it keeps its place in the queue. */
    if (action == UI_AUTOPLAY_BLUETOOTH) {
        ui_autoplay_bluetooth_step(snapshot, waited);
        return;
    }
    /* A file from the remote is resumed only once the controller says the
     * volume is the source. The resume reads the file's directory into the
     * one shared listing from this task, and the select - with another
     * source to stop first - reads the volume's root into the same listing
     * from the player's: on the bench the root landed between the reading and
     * the search, and the file was not found (2026-10-29). At power-on there
     * is nothing to stop and the race was never seen; this is the remote's
     * case only. */
    /* And once the select is over, not only once it names the volume: the
     * source is published before the card is mounted and its root read, and
     * resuming in that gap lost the file the same way (seen on the bench
     * 2026-10-31: the file's folder read back as the root's seven entries). */
    if (s_autoplay_target != AUDIO_SOURCE_NONE &&
        (action == UI_AUTOPLAY_FILE || action == UI_AUTOPLAY_FILE_BROWSER) &&
        (snapshot->active_source != s_autoplay_target || player_control_selecting())) {
        if (!s_autoplay_select_sent) {
            const player_command_t select = {
                .kind = PLAYER_COMMAND_SELECT_SOURCE,
                .source = s_autoplay_target,
                .item_index = PLAYER_ITEM_NONE,
            };
            s_autoplay_select_sent = ui_submit_player_command(&select);
        }
        if (!waited) return;
        // Never confirmed: the list, the way the key used to open.
        s_autoplay_pending = false;
        ui_show_source();
        return;
    }
    s_autoplay_pending = false;
    // Autoplay opens what it resumes; the held-back radio home is not wanted.
    if (action != UI_AUTOPLAY_HOME) s_radio_home_pending = false;

    switch (action) {
    case UI_AUTOPLAY_RADIO: {
        // Not ui_show_source(): that opens the list, which is right when the
        // user is picking something and wrong here - autoplay already knows
        // what plays, so the player screen is the answer.
        (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_INTERNET_RADIO);
        const player_command_t select = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = AUDIO_SOURCE_INTERNET_RADIO,
            .item_index = PLAYER_ITEM_NONE,
        };
        // Before either command: the player may refuse the play at once.
        s_autoplay_retry_failures = player_control_start_failures();
        if (!ui_submit_player_command(&select)) return;
        /* Selecting the source only opens it; starting the last station is a
         * separate ask, and autoplay is the only thing that makes it. The two
         * are queued in order, so the start lands on a snapshot that already
         * names the radio as the active source. */
        const player_command_t play = {
            .kind = PLAYER_COMMAND_PLAY,
            .source = AUDIO_SOURCE_INTERNET_RADIO,
            .item_index = PLAYER_ITEM_NONE,
        };
        (void)ui_submit_player_command(&play);
        ui_autoplay_retry_arm(&s_autoplay_retry, AUDIO_SOURCE_INTERNET_RADIO);
        ui_load_source_screen(AUDIO_SOURCE_INTERNET_RADIO);
        // That screen arms the "no station to play" fallback, which opens the
        // list after a moment. Autoplay has a station, so the only thing that
        // fallback could do here is flip away from the screen just loaded.
        s_waiting_for_source_item = false;
        return;
    }
    case UI_AUTOPLAY_DLNA: {
        /* The same two commands, in the same order, and the place handed over
         * before either of them: the search that SELECT_SOURCE runs is where
         * the resume point has to be in hand, because that is the moment the
         * server is picked out of the ones that answered and its container
         * read. */
        dlna_source_set_resume(s_device_settings.last_dlna_server,
                               s_device_settings.last_dlna_container,
                               s_device_settings.last_dlna_title,
                               s_device_settings.last_dlna_track);
        (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_DLNA);
        const player_command_t select = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = AUDIO_SOURCE_DLNA,
            .item_index = PLAYER_ITEM_NONE,
        };
        ui_dlna_fallback_arm_now();
        if (!ui_submit_player_command(&select)) return;
        const player_command_t play = {
            .kind = PLAYER_COMMAND_PLAY,
            .source = AUDIO_SOURCE_DLNA,
            .item_index = PLAYER_ITEM_NONE,
        };
        (void)ui_submit_player_command(&play);
        ui_load_source_screen(AUDIO_SOURCE_DLNA);
        s_dlna_resume_waiting = true;
        s_dlna_resume_settled = false;
        s_dlna_resume_started_ms = ui_tick_get_ms();
        return;
    }
    case UI_AUTOPLAY_YANDEX: {
        /* The same two commands the radio is resumed with, and in the same
         * order. What differs is the station: the radio keeps its own last URL
         * down in station_resume, while a Yandex station is three strings that
         * only settings.csv has at boot - so they are handed over before the
         * play, and the controller starts what it was given. */
        player_control_set_yandex_station(s_device_settings.last_yandex_id,
                                          s_device_settings.last_yandex_name,
                                          s_device_settings.last_yandex_from);
        (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_YANDEX);
        const player_command_t select = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = AUDIO_SOURCE_YANDEX,
            .item_index = PLAYER_ITEM_NONE,
        };
        // Before either command: the player may refuse the play at once.
        s_autoplay_retry_failures = player_control_start_failures();
        if (!ui_submit_player_command(&select)) return;
        const player_command_t play = {
            .kind = PLAYER_COMMAND_PLAY,
            .source = AUDIO_SOURCE_YANDEX,
            .item_index = PLAYER_ITEM_NONE,
        };
        (void)ui_submit_player_command(&play);
        ui_autoplay_retry_arm(&s_autoplay_retry, AUDIO_SOURCE_YANDEX);
        ui_load_source_screen(AUDIO_SOURCE_YANDEX);
        // As for the radio: that screen arms the "nothing to play" fallback,
        // and autoplay has a station, so it could only flip away from the
        // screen just loaded.
        s_waiting_for_source_item = false;
        return;
    }
    case UI_AUTOPLAY_BLUETOOTH:
        // Handled above: it is the one action that outlives a single pass.
        return;
    case UI_AUTOPLAY_FM: {
        /* One command, not the select-then-play pair: choosing the tuner is
         * what starts it. */
        (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_FM);
        const player_command_t select = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = AUDIO_SOURCE_FM,
            .item_index = PLAYER_ITEM_NONE,
        };
        if (!ui_submit_player_command(&select)) return;
        ui_load_source_screen(AUDIO_SOURCE_FM);
        s_waiting_for_source_item = false;
        return;
    }
    case UI_AUTOPLAY_FILE_UNAVAILABLE:
        (void)ui_menu_select_source(&s_menu, ui_autoplay_target_source());
        ui_show_source();
        return;
    case UI_AUTOPLAY_FILE:
    case UI_AUTOPLAY_FILE_BROWSER: {
        const audio_source_t source = ui_autoplay_target_source();
        const player_command_t select = {
            .kind = PLAYER_COMMAND_SELECT_SOURCE,
            .source = source,
            .item_index = PLAYER_ITEM_NONE,
        };
        // The remote's volume is already selected and confirmed - above.
        if (s_autoplay_target == AUDIO_SOURCE_NONE && !ui_submit_player_command(&select)) return;
        // Whether the remembered file is still there is only knowable by
        // looking, so the attempt itself is the test: it opens the file's
        // directory either way, leaving the browser somewhere useful.
        /* The remote's volume resumes its own file, which is the latest one
         * only if the last file played was on it. */
        char path[DEVICE_LAST_FILE_MAX];
        if (s_autoplay_target == AUDIO_SOURCE_NONE) {
            snprintf(path, sizeof(path), "%s", s_device_settings.last_file);
        } else {
            (void)ui_volume_resume_file(source, path, sizeof(path));
        }
        if (path[0] != '\0' && player_control_file_resume_path(path)) {
            ui_load_source_screen(source);
            return;
        }
        s_files_list_open_revision = player_control_listing_revision();
        s_files_list_open_requested = true;
        ui_show_station_list();
        return;
    }
    case UI_AUTOPLAY_HOME:
    default:
        return;
    }
}

/* Is this the alarm's minute? Asked once a second rather than on every pass:
 * the question is about a minute on a wall clock, and reading the clock a
 * hundred times a second to answer it is work for nothing. */
#define UI_ALARM_CHECK_MS 1000U
static uint32_t s_alarm_checked_ms;
static void ui_alarm_poll(uint32_t now_ms)
{
    if ((uint32_t)(now_ms - s_alarm_checked_ms) < UI_ALARM_CHECK_MS) return;
    s_alarm_checked_ms = now_ms;
    int weekday = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (!device_clock_moment(&weekday, &hour, &minute, &second)) return;
    if (!alarm_guard_take_due(&s_alarm_guard, &s_device_settings.alarm, weekday, hour,
                              minute)) {
        return;
    }
    const alarm_source_t source = alarm_play_source(
        &s_device_settings.alarm,
        ui_fm_tuner_answered() && player_control_fm_preset_count() > 0U);
    const bool fm = source == ALARM_SOURCE_FM;
    if (source == ALARM_SOURCE_LAST) {
        ESP_LOGI(TAG, "alarm: %02d:%02d, the last source at volume %u", hour, minute,
                 (unsigned int)s_device_settings.alarm.volume);
    } else {
        ESP_LOGI(TAG, "alarm: %02d:%02d, %s %u at volume %u", hour, minute,
                 fm ? "FM preset" : "station",
                 (unsigned int)(fm ? s_device_settings.alarm.fm_station
                                   : s_device_settings.alarm.station),
                 (unsigned int)s_device_settings.alarm.volume);
    }
    s_alarm_ring_pending = true;
    s_alarm_ring_started_ms = now_ms;
}

/* One step of the alarm's rise. Anything that moves the volume off the
 * alarm's level - the knob, the page, a phone - ends the rise where it is:
 * the level is theirs from then on, as the hold already says. */
static void ui_alarm_rise_step(const player_snapshot_t *snapshot, uint32_t now_ms)
{
    if (!s_alarm_rising) return;
    if (!s_alarm_volume_held || board_audio_volume() != s_alarm_volume) {
        s_alarm_rising = false;
        return;
    }
    if (!s_alarm_rise_started) {
        if (snapshot->playback_state != PLAYER_PLAYBACK_PLAYING &&
            (uint32_t)(now_ms - s_alarm_rang_ms) < UI_ALARM_RISE_WAIT_MS) {
            return;
        }
        s_alarm_rise_started = true;
        s_alarm_rise_started_ms = now_ms;
    }
    const uint8_t target = s_device_settings.alarm.volume;
    const uint8_t level = alarm_rise_volume(target, now_ms - s_alarm_rise_started_ms);
    if (level != s_alarm_volume) {
        board_audio_set_volume(level);
        s_alarm_volume = level;
    }
    if (level == target) s_alarm_rising = false;
}

/* The alarm going off. Held back until there is a network, the way autoplay
 * is and for the same reason: player_control_decide() answers INVALID for a
 * network source while the Wi-Fi is down, and the command would be dropped
 * with nothing on screen to say why. */
static void ui_alarm_ring_step(const player_snapshot_t *snapshot)
{
    if (!s_alarm_ring_pending) return;
    /* FM needs no network, so it rings at the minute; the radio waits for
     * one, the way autoplay does. */
    const bool fm_present = ui_fm_tuner_answered() && player_control_fm_preset_count() > 0U;
    const alarm_source_t source = alarm_play_source(&s_device_settings.alarm, fm_present);
    const bool waited =
        (uint32_t)(ui_tick_get_ms() - s_alarm_ring_started_ms) >= UI_ALARM_NETWORK_WAIT_MS;
    /* The last source is resumed through autoplay's own steps, which wait for
     * whatever that source needs - the network, the drive, the module - so
     * only the radio's station waits here. A last source with nothing to
     * resume rings the alarm's station, if one was ever chosen. */
    const bool resume = source == ALARM_SOURCE_LAST &&
                        ui_autoplay_decide_resume(&s_device_settings, FILE_BROWSER_MEDIA_READY,
                                                  FILE_BROWSER_MEDIA_READY, true,
                                                  BOARD_HAS_YANDEX_MUSIC, BOARD_HAS_DLNA,
                                                  board_has_bluetooth(),
                                                  ui_fm_tuner_answered()) != UI_AUTOPLAY_HOME;
    if (source != ALARM_SOURCE_FM && !resume && !snapshot->wifi_connected && !waited) return;
    s_alarm_ring_pending = false;

    /* The panel first, whatever else follows: the light is half of what an
     * alarm is, and it has been held down since this boot began. */
    s_alarm_boot_dark = false;
    ui_backlight_apply(s_device_settings.brightness);
    (void)ui_screensaver_wake(&s_saver, s_device_settings.screensaver, ui_tick_get_ms());

    /* Applied, never saved - the poll loop only writes a volume that a knob
     * made pending. Waking quietly must not cost the listener the level they
     * set last night, and a reboot has to come back to theirs and not to
     * this one. */
    board_audio_set_volume(0U);
    s_alarm_volume = 0U;
    s_alarm_volume_held = true;
    s_alarm_rising = true;
    s_alarm_rise_started = false;
    s_alarm_rang_ms = ui_tick_get_ms();

    /* Nothing else may start on top of it: autoplay is still waiting for the
     * network at this point on an alarm boot, and would resume last night's
     * source over this morning's station. */
    s_autoplay_pending = false;

    if (resume) {
        s_autoplay_for_alarm = true;
        s_autoplay_pending = true;
        s_autoplay_started_ms = ui_tick_get_ms();
        return;
    }
    if (source == ALARM_SOURCE_LAST && s_device_settings.alarm.station == 0U) {
        ESP_LOGW(TAG, "alarm: no last source to resume and no station chosen");
        return;
    }

    const size_t index = (size_t)alarm_play_station(&s_device_settings.alarm, fm_present) - 1U;
    if (source == ALARM_SOURCE_FM) {
        fm_preset_t preset;
        if (player_control_fm_preset_at(index, &preset)) {
            /* The tuner, then its preset, straight to the controller for the
             * reason the radio's two below go that way. Choosing the tuner
             * starts it on the last frequency; the preset follows at once. */
            (void)ui_menu_select_source(&s_menu, AUDIO_SOURCE_FM);
            const player_command_t select = {
                .kind = PLAYER_COMMAND_SELECT_SOURCE,
                .source = AUDIO_SOURCE_FM,
                .item_index = PLAYER_ITEM_NONE,
            };
            const player_command_t tune = {
                .kind = PLAYER_COMMAND_SELECT_ITEM,
                .source = AUDIO_SOURCE_FM,
                .item_index = index,
            };
            if (!player_control_post(&select) || !player_control_post(&tune)) {
                ESP_LOGW(TAG, "alarm: the player queue is full");
                return;
            }
            ui_load_source_screen(AUDIO_SOURCE_FM);
            s_waiting_for_source_item = false;
            return;
        }
        /* The presets were edited down since the alarm was set; the radio's
         * station is the other thing the alarm knows how to play. */
        ESP_LOGW(TAG, "alarm: FM preset %u is not in the list; the radio instead",
                 (unsigned int)s_device_settings.alarm.fm_station);
    }
    const size_t radio_index = (size_t)s_device_settings.alarm.station - 1U;
    if (player_control_station_at(radio_index) == NULL) {
        /* The playlist was edited down since the alarm was set. The screen is
         * lit and the volume is up, which is as much of an alarm as there is
         * to give. */
        ESP_LOGW(TAG, "alarm: station %u is not in the catalogue",
                 (unsigned int)s_device_settings.alarm.station);
        return;
    }
    /* Both commands straight to the controller, past ui_submit_player_command:
     * its view machine refuses a second command while the first is still
     * unconfirmed by a snapshot, and these two are inseparable - the source,
     * then the row inside it. Sent through the gate, the select went and the
     * row was answered with "player command rejected: busy or invalid; kind=5",
     * which on the bench was a device that switched to the radio at the right
     * minute and then sat there silent. The remote's digits take the same
     * route, so it lives in ui_start_station_index(). The station by its row,
     * not PLAYER_COMMAND_PLAY: play resumes whatever was last on, and the
     * alarm names its own. */
    if (!ui_start_station_index(radio_index)) {
        ESP_LOGW(TAG, "alarm: the player queue is full");
        return;
    }
    ui_load_source_screen(AUDIO_SOURCE_INTERNET_RADIO);
    /* That screen arms the "no station to play" fallback, which opens the list
     * after a moment; the alarm has a station. */
    s_waiting_for_source_item = false;
}

/* The switch-off alarm: at its minute, on its days, whatever is playing and
 * however the radio was turned on - paused or in a menu, it goes too. It
 * ends the way the sleep timer does - ten seconds of fading, then the deep
 * sleep the next alarm wakes the board from, and a key pressed in those
 * seconds keeps the radio on. A board with no way to wake has no sleep to go
 * to, and its sound is stopped instead. */
#define UI_ALARM_OFF_CHECK_MS 1000U
static uint32_t s_alarm_off_checked_ms;
static void ui_alarm_stop_poll(uint32_t now_ms)
{
    if ((uint32_t)(now_ms - s_alarm_off_checked_ms) < UI_ALARM_OFF_CHECK_MS) return;
    s_alarm_off_checked_ms = now_ms;
    int weekday = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    if (!device_clock_moment(&weekday, &hour, &minute, &second)) return;
    if (!alarm_off_guard_take_due(&s_alarm_off_guard, &s_device_settings.alarm_off, weekday,
                                  hour, minute)) {
        return;
    }
    if (s_sleep_fading) return;
    ESP_LOGI(TAG, "alarm: switch-off time; fading out");
    ui_sleep_fade_begin(now_ms);
}

/* Runs every poll, not only when something changed: the meter is an animation,
 * and its whole job is to keep moving between PCM blocks - 26 ms of MP3, 93 ms
 * of FLAC, against a 10 ms loop. */
static void ui_update_vu(void)
{
    if (lv_screen_active() != s_source_screen) return;
    const uint32_t now = ui_tick_get_ms();
    const uint32_t elapsed = now - s_vu_updated_ms;
    s_vu_updated_ms = now;

    uint16_t peak[2] = {0U, 0U};
    const bool fresh = board_audio_level_take(&peak[0], &peak[1]);
    for (size_t channel = 0; channel < 2U; ++channel) {
        const uint8_t value =
            ui_vu_meter_advance(&s_vu_state[channel], fresh, peak[channel], elapsed);
        const uint8_t lit = ui_vu_lit_segments(value, UI_VU_SEGMENTS);
        for (uint8_t segment = 0U; segment < UI_VU_SEGMENTS; ++segment) {
            // Unlit blocks stay visible in a dim shade rather than hiding, so
            // the meter reads as a scale at rest instead of an empty strip.
            const uint32_t colour =
                segment >= lit ? ui_hex(UI_ROLE_VU_OFF)
                : ui_vu_segment_is_red(segment, UI_VU_SEGMENTS) ? 0xE53935U
                                                                : 0x43A047U;
            /* Only touch a block whose colour actually changed.
             *
             * lv_obj_set_style_bg_color() does not compare against the current
             * value - it refreshes the style and invalidates the object every
             * time. Forty blocks meant forty invalid areas per pass against
             * LVGL's LV_INV_BUF_SIZE of 32, and on overflow it throws the list
             * away and repaints the whole display instead. That is what made
             * every pass repaint all 76800 pixels and took the loop from the
             * ~10 ms it is meant to run at to 222 ms: input arrived in bursts,
             * and the meter itself updated four times a second. In steady state
             * only a block or two changes here. */
            if (s_vu_colour[channel][segment] == colour) continue;
            s_vu_colour[channel][segment] = colour;
            lv_obj_set_style_bg_color(s_source_vu[channel][segment],
                                      lv_color_hex(colour), 0);
        }
    }
}

/* The touch panel, on the home screens and the lists. It works them through
 * ui_handle_input() with the encoder's own actions, so a screen has one way of
 * being worked: a drag is the knob turned, a touch on a row is the cursor put
 * there and the knob pressed. */
typedef enum {
    UI_TOUCH_TARGET_NONE = 0,
    UI_TOUCH_TARGET_FEED,
    UI_TOUCH_TARGET_MENU,
    UI_TOUCH_TARGET_STATIONS,
    UI_TOUCH_TARGET_YANDEX,
    UI_TOUCH_TARGET_SETTINGS,
    // The address's code or About over the settings: a touch only closes them.
    UI_TOUCH_TARGET_OVERLAY,
    UI_TOUCH_TARGET_OTA,
    UI_TOUCH_TARGET_PLAYER,
    UI_TOUCH_TARGET_QUICK,
    UI_TOUCH_TARGET_STRIP,
} ui_touch_target_t;

// A carousel has no rows to set a pitch; this is a short push of the finger.
#define UI_TOUCH_FEED_STEP_PX 60
/* A finger lands below what its owner is looking at: 34 touches aimed at the
 * middle of 36 px rows on the bench came in 12 px low on average, and six of them
 * on the row beneath. Found by aiming, so it says nothing of whether the panel
 * or the finger is the one that is off. */
#define UI_TOUCH_AIM_Y_PX 12
// A number moved sideways: the width of the panel covers a brightness end to end.
#define UI_TOUCH_VALUE_STEP_PX 16
/* The scrubber's: fine enough that the bar moves with the finger rather than
 * in jumps of a value step - see ui_touch_drag_player(). */
#define UI_TOUCH_SEEK_STEP_PX 4
/* How long after a scrubbing finger leaves the jump is made: long enough to
 * put the finger back and adjust, short enough to read as the release doing
 * it. A tap to confirm on top of the drag was one touch too many (Ден,
 * 2026-11-24). */
#define UI_TOUCH_SEEK_COMMIT_MS 600U
/* The settings' arrows, wider than they are drawn and two rows tall each: a
 * finger aimed at one 20 px mark lands anywhere over 44 px. Repeating no faster
 * than the list can be redrawn, or a release would leave steps still to come. */
#define UI_TOUCH_ARROW_W 56
#define UI_TOUCH_ARROW_REPEAT_MS 180U
// The length of a swipe on the player screen, and of a click of volume under it.
#define UI_TOUCH_SWIPE_PX 60
#define UI_TOUCH_VOLUME_STEP_PX 12
/* The quick panel's scrollbar under a finger, from a little inside the window to
 * the screen's edge: the bar is 4 px and the switches stand just left of it. */
#define UI_TOUCH_QUICK_BAR_INSIDE_PX 14
/* The list's scrollbar under a finger: a fingertip's width in from the edge.
 * The rows' right ends under it give up their tap while the bar is shown. */
#define UI_TOUCH_LIST_BAR_INSIDE_PX 36

static ui_touch_gesture_t s_touch;
// The arrow held down, -1 up or 1 down, and when it last moved the list.
static int s_touch_arrow;
static uint32_t s_touch_arrow_ms;
// The finger came down on the quick panel's scrollbar and is working it.
static bool s_touch_quick_bar;
// And on a list's: the station and file list's, or the Yandex one's.
static bool s_touch_list_bar;

/* The action strip over the bottom of the player. Built at init, like the quick
 * panel, for the same reason: an allocation that runs the LVGL pool out is a
 * silent hang, and on a gesture it would come on some random evening. */
#define UI_TOUCH_STRIP_H 60
#define UI_TOUCH_STRIP_IDLE_MS 5000U
/* The heart's own strip: Like and Dislike only, a cell a quarter of the panel
 * wide each, standing over the heart. The likes were the strip's two cells
 * nobody went to it for, and a finger on the heart is where one looks for
 * them (Ден, 2026-12-06). Shorter-lived than the full strip: two answers,
 * nothing to read. */
#define UI_TOUCH_RATE_CELL_W (TFT_WIDTH / 4)
#define UI_TOUCH_RATE_IDLE_MS 3000U
// Around the 16 px heart: a finger aimed at a mark that small lands wide of it.
#define UI_TOUCH_HEART_SLACK_PX 24
static lv_obj_t *s_strip;
static lv_obj_t *s_strip_label[UI_TOUCH_STRIP_MAX_ITEMS];
// The two marks the footer already shows for a track, in place of a word.
static lv_obj_t *s_strip_icon[UI_TOUCH_STRIP_MAX_ITEMS];
static lv_obj_t *s_strip_divider[UI_TOUCH_STRIP_MAX_ITEMS - 1U];
static ui_touch_strip_item_t s_strip_items[UI_TOUCH_STRIP_MAX_ITEMS];
// The source each UI_TOUCH_STRIP_SOURCE cell stands for.
static audio_source_t s_strip_source[UI_TOUCH_STRIP_MAX_ITEMS];
static const lv_image_dsc_t *s_strip_source_icon[UI_TOUCH_STRIP_MAX_ITEMS];
static unsigned s_strip_count;
static uint32_t s_strip_opened_ms;
static int s_strip_x;
static int s_strip_y = TFT_HEIGHT - UI_TOUCH_STRIP_H;
static int s_strip_w = TFT_WIDTH;
static uint32_t s_strip_idle_ms = UI_TOUCH_STRIP_IDLE_MS;

static void ui_strip_create(void)
{
    s_strip = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_strip);
    lv_obj_remove_flag(s_strip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_strip, TFT_WIDTH, UI_TOUCH_STRIP_H);
    lv_obj_set_pos(s_strip, 0, TFT_HEIGHT - UI_TOUCH_STRIP_H);
    ui_paint(s_strip, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_strip, LV_OPA_COVER, 0);
    ui_paint(s_strip, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_strip, 1, 0);
    lv_obj_set_style_border_side(s_strip, LV_BORDER_SIDE_TOP, 0);
    lv_obj_add_flag(s_strip, LV_OBJ_FLAG_HIDDEN);
    for (unsigned index = 0U; index < UI_TOUCH_STRIP_MAX_ITEMS; ++index) {
        s_strip_label[index] = lv_label_create(s_strip);
        lv_obj_set_style_text_font(s_strip_label[index], UI_FONT_BODY, 0);
        lv_obj_set_style_text_align(s_strip_label[index], LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(s_strip_label[index], LV_LABEL_LONG_CLIP);
        ui_paint(s_strip_label[index], UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
        lv_label_set_text(s_strip_label[index], "");

        s_strip_icon[index] = lv_image_create(s_strip);
        lv_obj_remove_style_all(s_strip_icon[index]);
        lv_image_set_src(s_strip_icon[index], &ui_feed_icon_heart_16);
        lv_obj_set_size(s_strip_icon[index], 16, 16);
        lv_image_set_scale(s_strip_icon[index], 512);
        ui_paint(s_strip_icon[index], UI_PAINT_RECOLOR, UI_ROLE_TEXT, 0);
        lv_obj_set_style_image_recolor_opa(s_strip_icon[index], LV_OPA_COVER, 0);
        lv_obj_add_flag(s_strip_icon[index], LV_OBJ_FLAG_HIDDEN);
    }
    for (unsigned index = 0U; index + 1U < UI_TOUCH_STRIP_MAX_ITEMS; ++index) {
        s_strip_divider[index] = lv_obj_create(s_strip);
        lv_obj_remove_style_all(s_strip_divider[index]);
        lv_obj_set_size(s_strip_divider[index], 1, UI_TOUCH_STRIP_H - 20);
        ui_paint(s_strip_divider[index], UI_PAINT_BG, UI_ROLE_DIVIDER, 0);
        lv_obj_set_style_bg_opa(s_strip_divider[index], LV_OPA_COVER, 0);
    }
}

static bool ui_strip_is_open(void)
{
    return s_strip != NULL && !lv_obj_has_flag(s_strip, LV_OBJ_FLAG_HIDDEN);
}

static void ui_strip_close(void)
{
    if (ui_strip_is_open()) lv_obj_add_flag(s_strip, LV_OBJ_FLAG_HIDDEN);
}

static device_text_id_t ui_strip_text(ui_touch_strip_item_t item)
{
    switch (item) {
    case UI_TOUCH_STRIP_LIST: return DEVICE_TEXT_STRIP_LIST;
    case UI_TOUCH_STRIP_SEEK: return DEVICE_TEXT_STRIP_SEEK;
    case UI_TOUCH_STRIP_TUNE: return DEVICE_TEXT_STRIP_TUNE;
    default: return DEVICE_TEXT_STRIP_EXIT;
    }
}

static void ui_strip_show(int x, int y, int width, uint32_t idle_ms);

static void ui_strip_open(void)
{
    const audio_source_t source = ui_player_state_source(&s_player_ui);
    const player_playback_state_t playback = ui_player_state_playback(&s_player_ui);
    /* The same questions the encoder's presses ask on this screen, so the strip
     * offers what they would do. */
    const bool has_list = audio_source_is_stations(source) || audio_source_is_files(source) ||
                          source == AUDIO_SOURCE_DLNA || source == AUDIO_SOURCE_FM;
    const bool fm = source == AUDIO_SOURCE_FM;
    const bool tunable =
        fm && (playback == PLAYER_PLAYBACK_PLAYING || playback == PLAYER_PLAYBACK_PAUSED);
    s_strip_count = ui_touch_strip_items(has_list, !fm && ui_seek_available(), tunable,
                                         s_strip_items);
    ui_strip_show(0, TFT_HEIGHT - UI_TOUCH_STRIP_H, TFT_WIDTH, UI_TOUCH_STRIP_IDLE_MS);
}

/* The heart's strip, centred over it as far as the panel's edges let it. The
 * classic heart is on the bottom row and the strip covers it; the minimal one
 * is near the top, and the strip opens just under it rather than at the
 * bottom of the panel, away from the finger (Ден, 2026-12-17). */
#define UI_TOUCH_RATE_BELOW_PX 6
static void ui_rate_open(void)
{
    s_strip_items[0] = UI_TOUCH_STRIP_LIKE;
    s_strip_items[1] = UI_TOUCH_STRIP_DISLIKE;
    s_strip_count = 2U;
    const int width = 2 * UI_TOUCH_RATE_CELL_W;
    int centre = UI_SRC_LIKE_X + 8;
    int y = TFT_HEIGHT - UI_TOUCH_STRIP_H;
    if (ui_minimal_active()) {
        lv_area_t heart;
        lv_obj_get_coords(ui_minimal_like(), &heart);
        centre = (heart.x1 + heart.x2) / 2;
        y = heart.y2 + UI_TOUCH_RATE_BELOW_PX;
        if (y > TFT_HEIGHT - UI_TOUCH_STRIP_H) y = TFT_HEIGHT - UI_TOUCH_STRIP_H;
    }
    int x = centre - width / 2;
    if (x < 0) x = 0;
    if (x > TFT_WIDTH - width) x = TFT_WIDTH - width;
    ui_strip_show(x, y, width, UI_TOUCH_RATE_IDLE_MS);
}

/* The minimal player's other sources, from a tap on its name: the carousel's
 * small pictures in the carousel's order, under the name, in square cells
 * as tall as the strip (Ден, 2026-12-17). The classic player has its row of
 * sources on the screen and needs none of this. */
static bool ui_sources_open(void)
{
    const ui_menu_visible_mask_t mask = ui_feed_model_visible_mask(&s_feed_model);
    const audio_source_t playing = ui_player_state_source(&s_player_ui);
    unsigned count = 0U;
    for (unsigned rank = 0U; rank < UI_FEED_ITEM_COUNT && count < UI_TOUCH_STRIP_MAX_ITEMS;
         ++rank) {
        const unsigned item = (unsigned)ui_menu_item_in_order((uint8_t)rank);
        if (!ui_menu_item_is_visible((ui_menu_item_t)item, mask)) continue;
        // Yandex by name, as on the classic row: activation opens its list instead.
        audio_source_t source = AUDIO_SOURCE_NONE;
        if (item == UI_FEED_YANDEX) {
            source = AUDIO_SOURCE_YANDEX;
        } else if (!ui_feed_model_activate((ui_feed_item_t)item, &source)) {
            continue;
        }
        if (source == playing) continue;
        s_strip_items[count] = UI_TOUCH_STRIP_SOURCE;
        s_strip_source[count] = source;
        s_strip_source_icon[count] = ui_feed_icon_image((ui_feed_item_t)item, UI_FEED_ICON_SMALL);
        ++count;
    }
    if (count == 0U) return false;
    s_strip_count = count;
    int cell = UI_TOUCH_STRIP_H;
    if ((int)count * cell > TFT_WIDTH) cell = TFT_WIDTH / (int)count;
    const int width = (int)count * cell;
    int x = UI_MIN_PAD_X - (cell - UI_FEED_ICON_SMALL_PX) / 2;
    if (x < 0) x = 0;
    if (x > TFT_WIDTH - width) x = TFT_WIDTH - width;
    /* Down to where the name's first line ends, past its descenders: ended
     * higher, the strip left the feet of the letters showing under it (Ден,
     * 2026-12-17). Never up into the status row. */
    int y = UI_MIN_TITLE_Y + UI_MIN_TITLE_LINE_H + 1 - UI_TOUCH_STRIP_H;
    if (y < UI_MIN_STATUS_Y + UI_MIN_STATUS_H + UI_TOUCH_RATE_BELOW_PX) {
        y = UI_MIN_STATUS_Y + UI_MIN_STATUS_H + UI_TOUCH_RATE_BELOW_PX;
    }
    ui_strip_show(x, y, width, UI_TOUCH_STRIP_IDLE_MS);
    return true;
}

static void ui_strip_show(int x, int y, int width, uint32_t idle_ms)
{
    s_strip_x = x;
    s_strip_y = y;
    s_strip_w = width;
    s_strip_idle_ms = idle_ms;
    lv_obj_set_size(s_strip, width, UI_TOUCH_STRIP_H);
    lv_obj_set_pos(s_strip, x, y);
    // An edge on every side the panel's own edge does not close.
    const bool on_bottom = y + UI_TOUCH_STRIP_H >= TFT_HEIGHT;
    lv_obj_set_style_border_side(
        s_strip,
        !on_bottom           ? LV_BORDER_SIDE_FULL
        : width < TFT_WIDTH ? LV_BORDER_SIDE_TOP | LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_RIGHT
                             : LV_BORDER_SIDE_TOP,
        0);
    const int cell = width / (int)s_strip_count;
    for (unsigned index = 0U; index < UI_TOUCH_STRIP_MAX_ITEMS; ++index) {
        lv_obj_t *label = s_strip_label[index];
        lv_obj_t *icon = s_strip_icon[index];
        const bool source = index < s_strip_count && s_strip_items[index] == UI_TOUCH_STRIP_SOURCE &&
                            s_strip_source_icon[index] != NULL;
        const bool has_icon =
            source || (index < s_strip_count && (s_strip_items[index] == UI_TOUCH_STRIP_LIKE ||
                                                 s_strip_items[index] == UI_TOUCH_STRIP_DISLIKE));
        if (source) {
            // At its own size: a 16 px mark doubled reads as blocks at this size.
            const int side = (int)s_strip_source_icon[index]->header.w;
            lv_image_set_src(icon, s_strip_source_icon[index]);
            lv_image_set_scale(icon, LV_SCALE_NONE);
            lv_obj_set_size(icon, side, side);
            lv_obj_set_pos(icon, (int)index * cell + (cell - side) / 2,
                           (UI_TOUCH_STRIP_H - side) / 2);
            lv_obj_remove_flag(icon, LV_OBJ_FLAG_HIDDEN);
        } else if (has_icon) {
            lv_image_set_src(icon, s_strip_items[index] == UI_TOUCH_STRIP_LIKE
                                       ? &ui_feed_icon_heart_16
                                       : &ui_feed_icon_heart_slash_16);
            lv_image_set_scale(icon, 512);
            lv_obj_set_size(icon, 16, 16);
            lv_obj_set_pos(icon, (int)index * cell + (cell - 16) / 2, (UI_TOUCH_STRIP_H - 16) / 2);
            lv_obj_remove_flag(icon, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(icon, LV_OBJ_FLAG_HIDDEN);
        }
        if (index >= s_strip_count || has_icon) {
            lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
        } else {
            ui_set_label_text_if_changed(label, ui_text(ui_strip_text(s_strip_items[index])));
            lv_obj_set_width(label, cell - 4);
            lv_obj_set_pos(label, (int)index * cell + 2, (UI_TOUCH_STRIP_H - UI_FONT_BODY_LINE_H) / 2);
            lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
        }
        if (index + 1U < UI_TOUCH_STRIP_MAX_ITEMS) {
            lv_obj_t *divider = s_strip_divider[index];
            if (index + 1U < s_strip_count) {
                lv_obj_set_pos(divider, (int)(index + 1U) * cell, 10);
                lv_obj_remove_flag(divider, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(divider, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    s_strip_opened_ms = ui_tick_get_ms();
    lv_obj_remove_flag(s_strip, LV_OBJ_FLAG_HIDDEN);
}

/* Where a finger lands is asked of the objects as they stand, not of the
 * layout's numbers: those describe the standard style's screens, and the
 * minimal one places the same objects elsewhere. */
typedef struct {
    int first_y;
    int pitch;
} ui_touch_rows_t;

// A column of rows, read off its first two.
static ui_touch_rows_t ui_touch_rows(const lv_obj_t *first, const lv_obj_t *second)
{
    const int first_y = (int)lv_obj_get_y(first);
    return (ui_touch_rows_t){first_y, (int)lv_obj_get_y(second) - first_y};
}

static ui_touch_rows_t ui_touch_menu_rows(void)
{
    if (ui_min_list_active(&s_min_menu)) {
        return ui_touch_rows(ui_min_list_row(&s_min_menu, 0), ui_min_list_row(&s_min_menu, 1));
    }
    return ui_touch_rows(s_menu_rows[0], s_menu_rows[1]);
}

static ui_touch_rows_t ui_touch_settings_rows(void)
{
    if (ui_min_list_active(&s_min_settings)) {
        return ui_touch_rows(ui_min_list_row(&s_min_settings, 0),
                             ui_min_list_row(&s_min_settings, 1));
    }
    return ui_touch_rows(s_settings_rows[0], s_settings_rows[1]);
}

static ui_touch_rows_t ui_touch_list_rows(const station_list_state_t *list)
{
    if (list == &s_station_list && ui_min_list_active(&s_min_stations)) {
        return ui_touch_rows(ui_min_list_row(&s_min_stations, 0),
                             ui_min_list_row(&s_min_stations, 1));
    }
    if (list == &s_yandex_list && ui_min_list_active(&s_min_yandex)) {
        return ui_touch_rows(ui_min_list_row(&s_min_yandex, 0), ui_min_list_row(&s_min_yandex, 1));
    }
    const ui_scroller_t *rows = list == &s_yandex_list ? s_yandex_rows : s_station_list_rows;
    return ui_touch_rows(rows[0].box, rows[1].box);
}

/* The weather's picture and reading at the strip's left end, a little wider
 * and taller than drawn: the face with the forecast for three seconds. */
#define UI_TOUCH_WEATHER_SLACK_PX 10
#define UI_TOUCH_WEATHER_PEEK_MS 3000U
static bool ui_touch_tap_weather(ui_touch_target_t target, int x, int y)
{
    const ui_status_strip_t *strip = target == UI_TOUCH_TARGET_PLAYER ? &s_source_strip
                                     : target == UI_TOUCH_TARGET_MENU ? &s_menu_strip
                                     : target == UI_TOUCH_TARGET_FEED ? &s_feed_strip
                                                                      : NULL;
    if (strip == NULL) return false;
    if (ui_minimal_active()) {
        /* The minimal style draws its reading at the right of the status row,
         * over the classic strip hidden under it: the tap belongs to what is
         * drawn, not to the corner the classic picture sits in. */
        lv_obj_t *const reading = target == UI_TOUCH_TARGET_PLAYER ? ui_minimal_temperature()
                                  : target == UI_TOUCH_TARGET_FEED ? ui_min_feed_temperature()
                                                                   : s_min_menu.status.temperature;
        if (reading == NULL || lv_obj_has_flag(reading, LV_OBJ_FLAG_HIDDEN)) return false;
        lv_area_t text;
        lv_obj_get_coords(reading, &text);
        if (x < text.x1 - UI_TOUCH_WEATHER_SLACK_PX || x > text.x2 + UI_TOUCH_WEATHER_SLACK_PX ||
            y > text.y2 + UI_TOUCH_WEATHER_SLACK_PX) {
            return false;
        }
    } else {
        if (!strip->weather_shown) return false;
        lv_area_t text;
        lv_obj_get_coords(strip->weather_text, &text);
        if (x > text.x2 + UI_TOUCH_WEATHER_SLACK_PX ||
            y >= (int)lv_obj_get_height(strip->band) + UI_TOUCH_WEATHER_SLACK_PX) {
            return false;
        }
    }
    weather_report_t report;
    if (!weather_current(&report)) return false;
    ui_peek_show(&s_peek, UI_PEEK_WEATHER, UI_TOUCH_WEATHER_PEEK_MS, ui_tick_get_ms());
    return true;
}

// The heart under the player, while the track can carry a mark.
static bool ui_touch_on_heart(int x, int y)
{
    // The minimal style draws its own over the classic one, somewhere else.
    lv_obj_t *const like = ui_minimal_active() ? ui_minimal_like() : s_source_like;
    if (lv_obj_has_flag(like, LV_OBJ_FLAG_HIDDEN)) return false;
    lv_area_t heart;
    lv_obj_get_coords(like, &heart);
    /* The classic heart sits on the bottom row, so everything under it is
     * still it; the minimal one is near the top, with the player below. */
    const bool below = ui_minimal_active() ? y <= heart.y2 + UI_TOUCH_HEART_SLACK_PX : true;
    return x >= heart.x1 - UI_TOUCH_HEART_SLACK_PX && x <= heart.x2 + UI_TOUCH_HEART_SLACK_PX &&
           y >= heart.y1 - UI_TOUCH_HEART_SLACK_PX && below;
}

/* The minimal player's source name at the top left, a little past its ends:
 * a short name such as "SD" is a small target for a finger. */
static bool ui_touch_on_min_source(int x, int y)
{
    if (!ui_minimal_active()) return false;
    lv_obj_t *const title = ui_minimal_source_title();
    if (title == NULL || lv_obj_has_flag(title, LV_OBJ_FLAG_HIDDEN)) return false;
    lv_area_t name;
    lv_obj_get_coords(title, &name);
    return x <= name.x2 + UI_TOUCH_HEART_SLACK_PX &&
           y <= name.y2 + UI_TOUCH_WEATHER_SLACK_PX;
}

// The footer's speaker, level and number, from a little left of the speaker.
static bool ui_touch_on_footer_volume(int x, int y)
{
    lv_area_t speaker;
    lv_obj_get_coords(ui_minimal_active() ? ui_minimal_volume_icon() : s_source_volume_icon,
                      &speaker);
    // The minimal speaker has the line and its captions under it, which are not the volume.
    const bool above = ui_minimal_active() ? y <= speaker.y2 + UI_TOUCH_HEART_SLACK_PX : true;
    return x >= speaker.x1 - UI_TOUCH_HEART_SLACK_PX && y >= speaker.y1 - UI_TOUCH_HEART_SLACK_PX &&
           above;
}

static void ui_touch_tap_strip(int x, int y)
{
    const int cell = y >= s_strip_y && y < s_strip_y + UI_TOUCH_STRIP_H
                         ? ui_touch_strip_cell(x - s_strip_x, s_strip_w, s_strip_count)
                         : -1;
    ui_strip_close();
    if (cell < 0) return;
    switch (s_strip_items[cell]) {
    case UI_TOUCH_STRIP_LIST:
        ui_open_source_list(ui_player_state_source(&s_player_ui));
        break;
    case UI_TOUCH_STRIP_SEEK:
        ui_begin_seek();
        break;
    case UI_TOUCH_STRIP_TUNE:
        ui_begin_fm_tune();
        break;
    case UI_TOUCH_STRIP_LIKE:
        ui_submit_rating(PLAYER_COMMAND_TOGGLE_LIKE);
        break;
    case UI_TOUCH_STRIP_DISLIKE:
        ui_submit_rating(PLAYER_COMMAND_TOGGLE_DISLIKE);
        break;
    case UI_TOUCH_STRIP_SOURCE:
        // The remote's key for that source: the same queue, the same resume.
        s_remote_source_waiting = s_strip_source[cell];
        break;
    case UI_TOUCH_STRIP_EXIT:
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_LONG);
        break;
    }
}

/* Who the finger is talking to. Nobody, on anything that sits over a screen:
 * the update's question above all, where the press this would send is a yes. */
static ui_touch_target_t ui_touch_target(void)
{
    if (s_ota_visible) return UI_TOUCH_TARGET_OTA;
    if (s_quick.open) return UI_TOUCH_TARGET_QUICK;
    if (s_yandex_open) return UI_TOUCH_TARGET_YANDEX;
    if (s_settings_open) {
        return s_about_open || s_qr_open ? UI_TOUCH_TARGET_OVERLAY : UI_TOUCH_TARGET_SETTINGS;
    }
    const ui_player_view_t view = ui_player_state_view(&s_player_ui);
    if (view == UI_PLAYER_VIEW_STATION_LIST) return UI_TOUCH_TARGET_STATIONS;
    if (view == UI_PLAYER_VIEW_SOURCE) {
        if (lv_screen_active() != s_source_screen) return UI_TOUCH_TARGET_NONE;
        return ui_strip_is_open() ? UI_TOUCH_TARGET_STRIP : UI_TOUCH_TARGET_PLAYER;
    }
    if (view != UI_PLAYER_VIEW_MENU) return UI_TOUCH_TARGET_NONE;
    if (s_device_settings.home_screen == DEVICE_HOME_SCREEN_FEED &&
        lv_screen_active() == s_feed_screen) {
        return UI_TOUCH_TARGET_FEED;
    }
    return lv_screen_active() == s_menu_screen ? UI_TOUCH_TARGET_MENU : UI_TOUCH_TARGET_NONE;
}

static void ui_touch_turn(int steps, board_input_action_t positive, board_input_action_t negative)
{
    for (int count = steps > 0 ? steps : -steps; count > 0; --count) {
        ui_handle_input(steps > 0 ? positive : negative);
    }
}

/* Positive steps bring the tile on the left to the middle. The finger moves
 * the ring itself, so the reversed setting - which is about which way the
 * encoder turns it - must not turn it against the finger: the actions are
 * swapped here to undo the swap the feed's handler makes. */
static void ui_touch_turn_feed(int steps)
{
    if (s_device_settings.feed_reverse) steps = -steps;
    ui_touch_turn(steps, BOARD_INPUT_ACTION_ENCODER_LEFT, BOARD_INPUT_ACTION_ENCODER_RIGHT);
}

/* A sideways drag on a number. The row under where the finger came down, armed
 * or not, since the press that arms it is only the knob's way of saying which
 * row it means and the finger has already said. */
static void ui_touch_settings_value(int steps)
{
    if (!ui_settings_model_is_editing(&s_settings_model)) {
        const ui_touch_rows_t rows = ui_touch_settings_rows();
        const int row = ui_touch_row_at(s_touch.start_y, rows.first_y, rows.pitch,
                                        (int)ui_settings_rows());
        if (row < 0) return;
        const size_t target = s_settings_model.window_top + (size_t)row;
        if (!ui_settings_row_is_number(ui_settings_model_row_at(&s_settings_model, target).id)) {
            return;
        }
        while (s_settings_model.cursor != target) {
            if (ui_settings_model_move(&s_settings_model,
                                       s_settings_model.cursor < target ? 1 : -1) ==
                UI_SETTINGS_MODEL_NO_CHANGE) {
                return;
            }
        }
    }
    for (int count = steps > 0 ? steps : -steps; count > 0; --count) {
        ui_settings_change_number(steps > 0 ? 1 : -1);
    }
    ui_update_settings();
}

// Which arrow is under the finger, if one is showing: -1 up, 1 down, otherwise 0.
static int ui_touch_settings_arrow(int x, int y)
{
    const ui_touch_rows_t rows = ui_touch_settings_rows();
    if (x < TFT_WIDTH - UI_TOUCH_ARROW_W || y < rows.first_y) return 0;
    if (y < rows.first_y + 2 * rows.pitch && ui_settings_model_has_rows_above(&s_settings_model)) {
        return -1;
    }
    const int end = rows.first_y + (int)ui_settings_rows() * rows.pitch;
    if (y >= end - 2 * rows.pitch && y < end &&
        ui_settings_model_has_rows_below(&s_settings_model, ui_settings_rows())) {
        return 1;
    }
    return 0;
}

static void ui_touch_arrow_step(uint32_t now_ms)
{
    s_touch_arrow_ms = now_ms;
    if (ui_settings_model_scroll(&s_settings_model, s_touch_arrow, ui_settings_rows()) ==
        UI_SETTINGS_MODEL_CHANGED) {
        ui_update_settings();
    }
}

/* Tuning by hand, a tap ends it and two search the air for the next station, the
 * way that side of the screen goes. So the one tap has to wait out the second,
 * which it need not anywhere else. */
static ui_click_gesture_t s_touch_fm_click;

static void ui_touch_tap_fm_tune(int x)
{
    if (ui_click_gesture_press(&s_touch_fm_click, ui_tick_get_ms(), false) == UI_CLICK_DOUBLE) {
        ui_handle_input(x >= TFT_WIDTH / 2 ? BOARD_INPUT_ACTION_BTN_NEXT
                                           : BOARD_INPUT_ACTION_BTN_PREV);
    }
}

// A position or a frequency under the finger: a mode that owns the whole screen.
static bool ui_touch_player_in_mode(void)
{
    return ui_seek_is_active(&s_player_seek) || ui_fm_tune_is_active(&s_fm_tune);
}

/* Where a drag in the scrubber began: the target when the finger came down,
 * and how far it has gone since. Armed again on every press. */
static bool s_seek_drag_armed;
static uint32_t s_seek_drag_from;
static int s_seek_drag_px;

static void ui_touch_drag_player(const ui_touch_event_t *event)
{
    const int steps = event->steps;
    if (event->coasting) {
        ui_touch_gesture_stop_coast(&s_touch);
        return;
    }
    const bool sideways = event->axis == UI_TOUCH_AXIS_HORIZONTAL;
    if (ui_touch_player_in_mode()) {
        if (sideways && ui_seek_is_active(&s_player_seek)) {
            /* The bar under the finger rather than a click per step: the
             * encoder's step is a sixtieth of the track, which drawn by a
             * finger left the bar halfway when the finger reached the edge. */
            if (!s_seek_drag_armed) {
                s_seek_drag_armed = true;
                s_seek_drag_from = ui_seek_target(&s_player_seek);
                s_seek_drag_px = 0;
            }
            s_seek_drag_px += steps * UI_TOUCH_SEEK_STEP_PX;
            const int bar_w = ui_minimal_active() ? UI_MIN_W
                                                  : (int)lv_obj_get_width(s_source_progress);
            if (ui_seek_drag(&s_player_seek, s_seek_drag_from, s_seek_drag_px, bar_w)) {
                ui_update_footer();
            }
        } else if (sideways) {
            ui_touch_turn(steps, BOARD_INPUT_ACTION_ENCODER_RIGHT, BOARD_INPUT_ACTION_ENCODER_LEFT);
        } else if (steps < 0 && ui_touch_player_drag(s_touch.start_x, s_touch.start_y, event->axis,
                                                     TFT_WIDTH, TFT_HEIGHT) ==
                                    UI_TOUCH_PLAYER_ACTION_STRIP) {
            // Up from the bottom edge, where the strip comes from: leave it all as it was.
            ui_touch_gesture_ignore(&s_touch);
            ui_end_seek();
            ui_end_fm_tune(false);
        }
        return;
    }
    switch (ui_touch_player_drag(s_touch.start_x, s_touch.start_y, event->axis, TFT_WIDTH,
                                 TFT_HEIGHT)) {
    case UI_TOUCH_PLAYER_SKIP:
        ui_touch_gesture_ignore(&s_touch);
        /* Back is not a way on Yandex, where that button carries the like: a
         * finger that only wanted the previous track would have marked this
         * one. */
        if (steps < 0) {
            ui_handle_input(BOARD_INPUT_ACTION_BTN_NEXT);
        } else if (ui_player_state_source(&s_player_ui) != AUDIO_SOURCE_YANDEX) {
            ui_handle_input(BOARD_INPUT_ACTION_BTN_PREV);
        }
        break;
    case UI_TOUCH_PLAYER_VOLUME:
        // Up is louder, against the way a list follows the finger.
        ui_touch_turn(steps, BOARD_INPUT_ACTION_ENCODER_LEFT, BOARD_INPUT_ACTION_ENCODER_RIGHT);
        ui_volume_overlay_show();
        break;
    case UI_TOUCH_PLAYER_QUICK_PANEL:
        ui_touch_gesture_ignore(&s_touch);
        if (steps > 0) ui_handle_input(BOARD_INPUT_ACTION_QUICK_MENU);
        break;
    case UI_TOUCH_PLAYER_ACTION_STRIP:
        ui_touch_gesture_ignore(&s_touch);
        if (steps < 0) ui_strip_open();
        break;
    default:
        break;
    }
}

static bool s_touch_quick_scrolled;

static void ui_touch_drag_quick(const ui_touch_event_t *event)
{
    /* Back the way it came. Not a drag that has been walking the cursor up the
     * list, which would run on through the first row and shut the window. */
    if (event->axis != UI_TOUCH_AXIS_HORIZONTAL && event->steps < 0 && !s_touch_quick_scrolled &&
        ui_quick_menu_up_closes(&s_quick)) {
        if (event->coasting) ui_touch_gesture_stop_coast(&s_touch);
        else ui_touch_gesture_ignore(&s_touch);
        ui_handle_input(BOARD_INPUT_ACTION_QUICK_MENU);
        return;
    }
    if (event->coasting) {
        ui_touch_gesture_stop_coast(&s_touch);
        return;
    }
    if (event->axis == UI_TOUCH_AXIS_HORIZONTAL) {
        if (!s_quick.editing && !ui_quick_item_is_switch(s_quick.item)) {
            ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
        }
        if (s_quick.editing) {
            ui_touch_turn(event->steps, BOARD_INPUT_ACTION_ENCODER_RIGHT,
                          BOARD_INPUT_ACTION_ENCODER_LEFT);
        }
    } else if (!s_quick.editing) {
        s_touch_quick_scrolled = true;
        ui_touch_turn(event->steps, BOARD_INPUT_ACTION_ENCODER_RIGHT,
                      BOARD_INPUT_ACTION_ENCODER_LEFT);
    }
}

static void ui_touch_drag(ui_touch_target_t target, const ui_touch_event_t *event)
{
    // The update's question takes taps on its buttons and nothing else.
    if (target == UI_TOUCH_TARGET_OTA) return;
    if (target == UI_TOUCH_TARGET_PLAYER) {
        ui_touch_drag_player(event);
        return;
    }
    if (target == UI_TOUCH_TARGET_QUICK) {
        ui_touch_drag_quick(event);
        return;
    }
    if (target == UI_TOUCH_TARGET_STRIP) {
        // Back the way it came, and only that: up has nowhere further to take it.
        if (event->coasting) ui_touch_gesture_stop_coast(&s_touch);
        if (event->steps > 0) {
            if (!event->coasting) ui_touch_gesture_ignore(&s_touch);
            ui_strip_close();
        }
        return;
    }
    const int steps = event->steps;
    const bool menu_fits = target == UI_TOUCH_TARGET_MENU &&
                           ui_menu_visible_count(ui_menu_visible_mask(&s_menu)) <= ui_menu_rows_fit();
    const bool settings = target == UI_TOUCH_TARGET_SETTINGS;
    /* Rolling on is for a list whose rows move under a fixed cursor. A number
     * being edited would run off by however hard the finger left, and where the
     * rows stand still the cursor would only run away down them. */
    if (event->coasting && (menu_fits || settings)) {
        ui_touch_gesture_stop_coast(&s_touch);
        return;
    }
    if (settings && event->axis == UI_TOUCH_AXIS_HORIZONTAL) {
        ui_touch_settings_value(steps);
        return;
    }
    // Up and down have nothing to do with a number: it moves sideways.
    if (settings && ui_settings_model_is_editing(&s_settings_model)) return;
    /* The settings window moves only once the cursor reaches its edge, so there
     * as on a menu that fits it is the cursor that goes with the finger. Pushed
     * up the other way it ran down the screen against the finger. */
    if (menu_fits || settings) {
        ui_touch_turn(steps, BOARD_INPUT_ACTION_ENCODER_RIGHT, BOARD_INPUT_ACTION_ENCODER_LEFT);
        return;
    }
    /* The ring's tiles are the whole choice on that screen, and a flick that
     * carried it past several of them lost the place: one more, then it stops. */
    if (event->coasting && target == UI_TOUCH_TARGET_FEED) {
        ui_touch_gesture_stop_coast(&s_touch);
        ui_touch_turn_feed(steps > 0 ? 1 : -1);
        return;
    }
    switch (target) {
    case UI_TOUCH_TARGET_FEED:
        // The ring follows the finger: the tile on the left comes to the middle.
        ui_touch_turn_feed(steps);
        break;
    case UI_TOUCH_TARGET_MENU:
    case UI_TOUCH_TARGET_STATIONS:
    case UI_TOUCH_TARGET_YANDEX:
    case UI_TOUCH_TARGET_SETTINGS:
        // The list follows the finger: pushed up, the next rows come in.
        ui_touch_turn(steps, BOARD_INPUT_ACTION_ENCODER_LEFT, BOARD_INPUT_ACTION_ENCODER_RIGHT);
        break;
    default:
        break;
    }
}

// A slot's icon on the feed in view: the minimal one has three of them.
static lv_obj_t *ui_touch_feed_icon(int slot)
{
    return ui_min_feed_active() ? ui_min_feed_slot((size_t)slot) : s_feed_icons[slot];
}

static void ui_touch_tap_feed(int x, int y)
{
    const int slots = ui_min_feed_active() ? UI_MIN_FEED_SLOTS : UI_FEED_SLOTS;
    const int middle = slots / 2;
    lv_area_t tile;
    lv_obj_get_coords(ui_touch_feed_icon(middle), &tile);
    if (y < tile.y1 || y > tile.y2) return;
    // The slot whose icon's centre is nearest: halfway between two is the border.
    int nearest = middle;
    int nearest_distance = -1;
    for (int slot = 0; slot < slots; ++slot) {
        lv_area_t icon;
        lv_obj_get_coords(ui_touch_feed_icon(slot), &icon);
        const int dx = x - (icon.x1 + icon.x2) / 2;
        const int distance = dx < 0 ? -dx : dx;
        if (nearest_distance < 0 || distance < nearest_distance) {
            nearest = slot;
            nearest_distance = distance;
        }
    }
    if (nearest == middle) {
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
        return;
    }
    // A tile off to the side comes to the middle; it opens from there.
    ui_touch_turn_feed(middle - nearest);
}

static void ui_touch_tap_list(station_list_state_t *list, void (*update)(void), int y)
{
    const ui_touch_rows_t rows = ui_touch_list_rows(list);
    const size_t fit = list == &s_station_list ? ui_station_rows()
                       : ui_min_list_active(&s_min_yandex) ? (size_t)UI_MIN_LIST_ROWS
                                                           : UI_YANDEX_LIST_ROWS;
    const int row = ui_touch_row_at(y, rows.first_y, rows.pitch, (int)fit);
    if (row < 0) return;
    const int entry = station_list_window_top(list, fit, NULL) + row;
    if (entry < 0 || !station_list_select(list, (size_t)entry)) return;
    update();
    ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
}

static void ui_touch_tap_menu(int y)
{
    const ui_menu_visible_mask_t shown = ui_menu_visible_mask(&s_menu);
    const ui_touch_rows_t rows = ui_touch_menu_rows();
    const int row = ui_touch_row_at(y, rows.first_y, rows.pitch, (int)ui_menu_rows_fit());
    if (row < 0 || s_menu_window_top + row >= ui_menu_visible_count(shown)) return;
    const ui_menu_item_t item = ui_menu_visible_item_at((uint8_t)(s_menu_window_top + row), shown);
    if (!ui_menu_select_item(&s_menu, item)) return;
    ui_update_menu_highlight();
    ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
}

static void ui_touch_tap_settings(int y)
{
    // A number under the knob: the touch only lets go of it, as the press does.
    if (ui_settings_model_is_editing(&s_settings_model)) {
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
        return;
    }
    /* The band under the rows, and its code straight away. The cursor goes there
     * only with every group shut, which is the only way the model lets it; open,
     * it stays with its group and the code comes up over it just the same. */
    if (y >= (int)lv_obj_get_y(s_settings_web_band)) {
        if (s_settings_model.expanded_group < 0) {
            while (ui_settings_model_move(&s_settings_model, 1) == UI_SETTINGS_MODEL_CHANGED) {
            }
            ui_update_settings();
        }
        ui_show_qr();
        return;
    }
    const ui_touch_rows_t rows = ui_touch_settings_rows();
    const int row = ui_touch_row_at(y, rows.first_y, rows.pitch, (int)ui_settings_rows());
    if (row < 0) return;
    const size_t target = s_settings_model.window_top + (size_t)row;
    if (target >= ui_settings_model_row_count(&s_settings_model)) return;
    // By the model's own step, which knows where the cursor may not go.
    while (s_settings_model.cursor != target) {
        const int direction = s_settings_model.cursor < target ? 1 : -1;
        if (ui_settings_model_move(&s_settings_model, direction) == UI_SETTINGS_MODEL_NO_CHANGE) {
            return;
        }
    }
    ui_update_settings();
    ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
}

/* The panel is a window over the screen: a touch outside it closes it, as any
 * other key does, and goes no further. */
static void ui_touch_tap_quick(int x, int y)
{
    if (x < UI_QUICK_X || x >= UI_QUICK_X + UI_QUICK_W || y < UI_QUICK_Y) {
        ui_handle_input(BOARD_INPUT_ACTION_QUICK_MENU);
        return;
    }
    const int row = ui_touch_row_at(y, UI_QUICK_Y + UI_QUICK_PAD_Y, UI_QUICK_ROW_H, UI_QUICK_ROW_COUNT);
    if (row < 0 || ui_quick_menu_row_item(&s_quick, (uint8_t)row) == UI_QUICK_ITEM_COUNT) {
        if (y >= UI_QUICK_Y + UI_QUICK_H_FOR(s_quick_rows_shown)) {
            ui_handle_input(BOARD_INPUT_ACTION_QUICK_MENU);
        }
        return;
    }
    if (s_quick.editing) {
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
        return;
    }
    const int moves = row - (int)ui_quick_menu_cursor_row(&s_quick);
    ui_touch_turn(moves, BOARD_INPUT_ACTION_ENCODER_RIGHT, BOARD_INPUT_ACTION_ENCODER_LEFT);
    /* These two are rings, so a touch goes straight to the next value: arming
     * the row first would ask for a sideways drag to get through a short list
     * somebody can as well tap through. */
    if (s_quick.item == UI_QUICK_ITEM_SLEEP || s_quick.item == UI_QUICK_ITEM_LOUDNESS) {
        s_quick.last_input_ms = ui_tick_get_ms();
        ui_quick_apply_step(1);
        ui_quick_refresh();
        return;
    }
    ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
}

static bool ui_touch_on_quick_bar(int x, int y)
{
    const int top = UI_QUICK_Y + UI_QUICK_PAD_Y;
    return ui_quick_menu_visible_count(&s_quick) > (uint8_t)UI_QUICK_ROW_COUNT &&
           x >= UI_QUICK_X + UI_QUICK_W - UI_TOUCH_QUICK_BAR_INSIDE_PX && y >= top &&
           y < top + (int)UI_QUICK_ROW_COUNT * UI_QUICK_ROW_H;
}

// The cursor goes where the finger is on the bar, and the window goes with it.
static void ui_touch_quick_bar_move(int y)
{
    if (s_quick.editing) ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
    const int item = ui_touch_scrollbar_item(y, UI_QUICK_Y + UI_QUICK_PAD_Y,
                                             (int)UI_QUICK_ROW_COUNT * UI_QUICK_ROW_H,
                                             (int)ui_quick_menu_visible_count(&s_quick));
    ui_touch_turn(item - (int)ui_quick_menu_position(&s_quick), BOARD_INPUT_ACTION_ENCODER_RIGHT,
                  BOARD_INPUT_ACTION_ENCODER_LEFT);
}

/* The bar's track on show for a list target - the minimal list's own over
 * the classic station list. */
static lv_obj_t *ui_touch_list_track(ui_touch_target_t target)
{
    if (target == UI_TOUCH_TARGET_STATIONS && ui_min_list_active(&s_min_stations)) {
        return ui_min_list_bar(&s_min_stations);
    }
    if (target == UI_TOUCH_TARGET_YANDEX && ui_min_list_active(&s_min_yandex)) {
        return ui_min_list_bar(&s_min_yandex);
    }
    return target == UI_TOUCH_TARGET_STATIONS ? s_station_list_bar.track
           : target == UI_TOUCH_TARGET_YANDEX ? s_yandex_bar.track
                                              : NULL;
}

static bool ui_touch_on_list_bar(ui_touch_target_t target, int x, int y)
{
    lv_obj_t *track = ui_touch_list_track(target);
    return track != NULL && !lv_obj_has_flag(track, LV_OBJ_FLAG_HIDDEN) &&
           x >= TFT_WIDTH - UI_TOUCH_LIST_BAR_INSIDE_PX && y >= (int)lv_obj_get_y(track) &&
           y < (int)(lv_obj_get_y(track) + lv_obj_get_height(track));
}

/* The bubble beside the bar while a finger works it, level with the thumb, so
 * a long list can be crossed knowing where the finger has got to. Only on the
 * lists that number their rows: a name's first letter flickering by only
 * confused (Ден, 2026-12-11). */
#define UI_LIST_BUBBLE_W 72
#define UI_LIST_BUBBLE_H (UI_LIST_ROW_H + 8)
#define UI_LIST_BUBBLE_GAP 12
static lv_obj_t *s_list_bubble;
static lv_obj_t *s_list_bubble_text;

static void ui_list_bubble_create(void)
{
    if (!board_has_touch()) return;
    s_list_bubble = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_list_bubble);
    lv_obj_remove_flag(s_list_bubble, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_list_bubble, UI_LIST_BUBBLE_W, UI_LIST_BUBBLE_H);
    lv_obj_set_x(s_list_bubble, UI_LIST_BAR_X - UI_LIST_BUBBLE_GAP - UI_LIST_BUBBLE_W);
    ui_paint(s_list_bubble, UI_PAINT_BG, UI_ROLE_TILE, 0);
    lv_obj_set_style_bg_opa(s_list_bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_list_bubble, 8, 0);
    ui_paint(s_list_bubble, UI_PAINT_BORDER, UI_ROLE_TILE_EDGE, 0);
    lv_obj_set_style_border_width(s_list_bubble, 1, 0);
    lv_obj_add_flag(s_list_bubble, LV_OBJ_FLAG_HIDDEN);
    s_list_bubble_text = lv_label_create(s_list_bubble);
    lv_obj_set_style_text_font(s_list_bubble_text, UI_FONT_TITLE, 0);
    ui_paint(s_list_bubble_text, UI_PAINT_TEXT, UI_ROLE_TEXT, 0);
    lv_label_set_text(s_list_bubble_text, "");
    lv_obj_center(s_list_bubble_text);
}

static void ui_list_bubble_hide(void)
{
    if (s_list_bubble != NULL && !lv_obj_has_flag(s_list_bubble, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_add_flag(s_list_bubble, LV_OBJ_FLAG_HIDDEN);
    }
}

static void ui_list_bubble_show(const ui_list_bar_t *bar, size_t index)
{
    if (s_list_bubble == NULL) return;
    char text[12];
    snprintf(text, sizeof(text), "%u", (unsigned)(index + 1U));
    ui_set_label_text_if_changed(s_list_bubble_text, text);
    lv_obj_center(s_list_bubble_text);
    // The thumb's middle, kept on the screen at both ends.
    const int middle = (int)(lv_obj_get_y(bar->track) + lv_obj_get_y(bar->thumb) +
                             lv_obj_get_height(bar->thumb) / 2);
    const int y = LV_CLAMP(0, middle - UI_LIST_BUBBLE_H / 2, TFT_HEIGHT - UI_LIST_BUBBLE_H);
    lv_obj_set_y(s_list_bubble, y);
    if (lv_obj_has_flag(s_list_bubble, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_remove_flag(s_list_bubble, LV_OBJ_FLAG_HIDDEN);
    }
}

/* The cursor goes where the finger is on the bar; nothing plays until a row
 * is tapped or the encoder pressed, as after a turn. */
static void ui_touch_list_bar_move(ui_touch_target_t target, int y)
{
    const bool yandex = target == UI_TOUCH_TARGET_YANDEX;
    station_list_state_t *list = yandex ? &s_yandex_list : &s_station_list;
    ui_list_bar_t *bar = yandex ? &s_yandex_bar : &s_station_list_bar;
    lv_obj_t *track = ui_touch_list_track(target);
    const int item = ui_touch_scrollbar_item(y, (int)lv_obj_get_y(track),
                                             (int)lv_obj_get_height(track), (int)list->count);
    station_list_note_activity(list, ui_tick_get_ms());
    if ((size_t)item != list->selected_index && station_list_select(list, (size_t)item)) {
        if (yandex) {
            ui_update_yandex();
        } else {
            ui_update_station_list();
        }
    }
    // The same question the rows ask before drawing their numbers.
    // Not over the minimal list, whose bar is elsewhere: the number is on its rows.
    if (!yandex && !ui_list_shows_files() && !ui_list_shows_dlna() &&
        !ui_min_list_active(&s_min_stations)) {
        ui_list_bubble_show(bar, list->selected_index);
    }
}

static void ui_touch_long(ui_touch_target_t target)
{
    switch (target) {
    case UI_TOUCH_TARGET_STATIONS: {
        /* Not the encoder's way out, which stops the music: a finger rests
         * more easily than a thumb holds a knob down. With nothing playing
         * there is no music to keep, and the player would only say
         * "stopped" - a list opened from the home screen goes back there. */
        player_snapshot_t snapshot;
        player_control_get_snapshot(&snapshot);
        if (snapshot.playback_state == PLAYER_PLAYBACK_STOPPED && ui_home_screen_exists()) {
            ui_show_menu();
        } else {
            ui_close_station_list_to_source();
        }
        break;
    }
    case UI_TOUCH_TARGET_STRIP:
        ui_strip_close();
        break;
    case UI_TOUCH_TARGET_PLAYER:
        /* Scrubbing, it is the way out with the position left where it was:
         * stopping the music is not what somebody changing their mind is after.
         * Tuning, it keeps the frequency as a preset, as the encoder's does. */
        if (ui_seek_is_active(&s_player_seek)) {
            ui_end_seek();
            break;
        }
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_LONG);
        break;
    case UI_TOUCH_TARGET_YANDEX:
    case UI_TOUCH_TARGET_SETTINGS:
    case UI_TOUCH_TARGET_OVERLAY:
    case UI_TOUCH_TARGET_QUICK:
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_LONG);
        break;
    default:
        break;
    }
}

/* A scrub released and waiting out UI_TOUCH_SEEK_COMMIT_MS, and the edge
 * that starts it. */
static bool s_seek_release_pending;
static uint32_t s_seek_release_ms;
static bool s_touch_was_down;

static void ui_touch_poll(void)
{
    board_touch_point_t point = {0, 0};
    const bool down = board_touch_read(&point);
    {
        const uint32_t now = ui_tick_get_ms();
        if (down) {
            s_seek_release_pending = false;
        } else if (s_touch_was_down && s_seek_drag_armed && ui_seek_is_active(&s_player_seek)) {
            s_seek_release_pending = true;
            s_seek_release_ms = now;
        }
        s_touch_was_down = down;
        if (s_seek_release_pending &&
            (uint32_t)(now - s_seek_release_ms) >= UI_TOUCH_SEEK_COMMIT_MS) {
            s_seek_release_pending = false;
            // Not if the mode closed meanwhile - a key, or the track ended.
            if (ui_seek_is_active(&s_player_seek)) ui_commit_seek();
        }
    }
    // Unsigned: an unguarded touch at the very top would come out at the bottom.
    point.y = point.y > UI_TOUCH_AIM_Y_PX ? (uint16_t)(point.y - UI_TOUCH_AIM_Y_PX) : 0U;
    const ui_touch_target_t target = ui_touch_target();
    const bool feed = target == UI_TOUCH_TARGET_FEED;
    const bool settings = target == UI_TOUCH_TARGET_SETTINGS;
    const bool player = target == UI_TOUCH_TARGET_PLAYER;
    const bool quick = target == UI_TOUCH_TARGET_QUICK;
    // Gone the moment it stops being the screen it was opened over.
    if (ui_strip_is_open() &&
        (target != UI_TOUCH_TARGET_STRIP ||
         (uint32_t)(ui_tick_get_ms() - s_strip_opened_ms) >= s_strip_idle_ms)) {
        ui_strip_close();
    }
    const bool sideways = ui_touch_gesture_axis(&s_touch) == UI_TOUCH_AXIS_HORIZONTAL;
    const int player_step_px =
        sideways ? (ui_seek_is_active(&s_player_seek) ? UI_TOUCH_SEEK_STEP_PX
                    : ui_touch_player_in_mode()       ? UI_TOUCH_VALUE_STEP_PX
                                                      : UI_TOUCH_SWIPE_PX)
        : ui_touch_player_drag(s_touch.start_x, s_touch.start_y, UI_TOUCH_AXIS_VERTICAL, TFT_WIDTH,
                               TFT_HEIGHT) == UI_TOUCH_PLAYER_VOLUME
            ? UI_TOUCH_VOLUME_STEP_PX
            : UI_TOUCH_SWIPE_PX;
    const int step_px = feed                             ? UI_TOUCH_FEED_STEP_PX
                        : target == UI_TOUCH_TARGET_MENU ? ui_touch_menu_rows().pitch
                        : settings ? (sideways ? UI_TOUCH_VALUE_STEP_PX : ui_touch_settings_rows().pitch)
                        : player   ? player_step_px
                        : quick    ? (sideways ? UI_TOUCH_VALUE_STEP_PX : UI_QUICK_ROW_H)
                        // Short: a finger starting on the strip has only its height to go.
                        : target == UI_TOUCH_TARGET_STRIP ? UI_TOUCH_VALUE_STEP_PX
                                   : ui_touch_list_rows(target == UI_TOUCH_TARGET_YANDEX
                                                            ? &s_yandex_list
                                                            : &s_station_list)
                                         .pitch;
    const uint32_t now_ms = ui_tick_get_ms();
    if (!lv_obj_has_flag(s_volume_overlay, LV_OBJ_FLAG_HIDDEN) &&
        (!player || (uint32_t)(now_ms - s_volume_overlay_shown_ms) >= UI_VOLUME_OVERLAY_MS)) {
        lv_obj_add_flag(s_volume_overlay, LV_OBJ_FLAG_HIDDEN);
    }
    if (!lv_obj_has_flag(s_volume_hint, LV_OBJ_FLAG_HIDDEN) &&
        (!player || (uint32_t)(now_ms - s_volume_hint_shown_ms) >= UI_VOLUME_HINT_MS)) {
        lv_obj_add_flag(s_volume_hint, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui_click_gesture_poll(&s_touch_fm_click, now_ms) == UI_CLICK_SINGLE &&
        ui_fm_tune_is_active(&s_fm_tune)) {
        ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
    }
    const ui_touch_event_t event = ui_touch_gesture_step(
        &s_touch, down, point.x, point.y, now_ms,
        feed                ? UI_TOUCH_AXIS_HORIZONTAL
        : player            ? (ui_touch_player_in_mode()
                                   ? UI_TOUCH_AXIS_FREE
                                   : ui_touch_player_axis(s_touch.start_y, TFT_HEIGHT))
        : settings || quick ? UI_TOUCH_AXIS_FREE
                            : UI_TOUCH_AXIS_VERTICAL,
        step_px);
    if (!down || !quick) {
        s_touch_quick_bar = false;
    } else if (s_touch_quick_bar) {
        ui_touch_quick_bar_move(point.y);
    }
    if (!down ||
        (target != UI_TOUCH_TARGET_STATIONS && target != UI_TOUCH_TARGET_YANDEX)) {
        s_touch_list_bar = false;
    } else if (s_touch_list_bar) {
        ui_touch_list_bar_move(target, point.y);
    }
    if (!s_touch_list_bar) ui_list_bubble_hide();
    if (!down || !settings) {
        s_touch_arrow = 0;
    } else if (s_touch_arrow != 0 &&
               (uint32_t)(now_ms - s_touch_arrow_ms) >= UI_TOUCH_ARROW_REPEAT_MS) {
        ui_touch_arrow_step(now_ms);
    }
    switch (event.kind) {
    case UI_TOUCH_EVENT_PRESSED:
        s_touch_quick_scrolled = false;
        s_seek_drag_armed = false;
        /* A finger is somebody at the controls on any screen, and a press that
         * only brings a resting screen back goes no further - as a key's does,
         * which is the same two questions asked in ui_handle_input(). */
        const bool peeked = ui_peek_cancel(&s_peek);
        if (s_alarm_boot_dark ||
            ui_screensaver_wake(&s_saver, s_device_settings.screensaver, ui_tick_get_ms()) ||
            peeked) {
            ui_touch_gesture_ignore(&s_touch);
        } else if (settings && !ui_settings_model_is_editing(&s_settings_model)) {
            s_touch_arrow = ui_touch_settings_arrow(point.x, point.y);
            if (s_touch_arrow != 0) {
                ui_touch_gesture_ignore(&s_touch);
                ui_touch_arrow_step(now_ms);
            }
        } else if (quick && ui_touch_on_quick_bar(point.x, point.y)) {
            s_touch_quick_bar = true;
            ui_touch_gesture_ignore(&s_touch);
            ui_touch_quick_bar_move(point.y);
        } else if (ui_touch_on_list_bar(target, point.x, point.y)) {
            s_touch_list_bar = true;
            ui_touch_gesture_ignore(&s_touch);
            ui_touch_list_bar_move(target, point.y);
        }
        ui_handle_input(BOARD_INPUT_ACTION_NONE);
        break;
    case UI_TOUCH_EVENT_DRAG:
        ui_touch_drag(target, &event);
        break;
    case UI_TOUCH_EVENT_TAP:
        if (ui_touch_tap_weather(target, event.x, event.y)) break;
        switch (target) {
        case UI_TOUCH_TARGET_FEED:
            ui_touch_tap_feed(event.x, event.y);
            break;
        case UI_TOUCH_TARGET_MENU:
            ui_touch_tap_menu(event.y);
            break;
        case UI_TOUCH_TARGET_STATIONS:
            ui_touch_tap_list(&s_station_list, ui_update_station_list, event.y);
            break;
        case UI_TOUCH_TARGET_YANDEX:
            ui_touch_tap_list(&s_yandex_list, ui_update_yandex, event.y);
            break;
        case UI_TOUCH_TARGET_SETTINGS:
            ui_touch_tap_settings(event.y);
            break;
        case UI_TOUCH_TARGET_OVERLAY:
            ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
            break;
        case UI_TOUCH_TARGET_OTA:
            if (s_ota_state == OTA_STATE_CONFIRM) {
                const int button = ui_ota_button_at(event.x, event.y);
                if (button == 0) {
                    (void)ota_update_confirm();
                } else if (button == 1) {
                    ota_update_cancel();
                }
            }
            break;
        case UI_TOUCH_TARGET_PLAYER:
            /* At once, unlike the press: the press has to wait to tell itself
             * from a double and a triple, and nothing here looks like either. */
            if (ui_fm_tune_is_active(&s_fm_tune)) {
                ui_touch_tap_fm_tune(event.x);
            } else if (ui_touch_on_heart(event.x, event.y)) {
                ui_rate_open();
            } else if (ui_touch_on_min_source(event.x, event.y)) {
                (void)ui_sources_open();
            } else if (ui_touch_on_footer_volume(event.x, event.y)) {
                ui_volume_hint_show();
            } else if (ui_touch_player_in_mode()) {
                ui_handle_input(BOARD_INPUT_ACTION_ENCODER_BUTTON);
#if UI_SRC_SOURCE_ROW
            } else if (!ui_minimal_active() &&
                       ui_source_row_at(event.x, event.y) != AUDIO_SOURCE_NONE) {
                // Not under the minimal panel, which hides the row it would hit.
                /* A frame is the remote's key for its source: the same queue,
                 * so it resumes what that source last played the same way. */
                s_remote_source_waiting = ui_source_row_at(event.x, event.y);
                s_remote_source_from_web = false;
#endif
            } else if (ui_touch_player_tap_toggles(event.x, event.y, TFT_WIDTH, TFT_HEIGHT)) {
                ui_toggle_playback();
            }
            break;
        case UI_TOUCH_TARGET_QUICK:
            ui_touch_tap_quick(event.x, event.y);
            break;
        case UI_TOUCH_TARGET_STRIP:
            ui_touch_tap_strip(event.x, event.y);
            break;
        default:
            break;
        }
        break;
    case UI_TOUCH_EVENT_LONG:
        ui_touch_long(target);
        break;
    default:
        break;
    }
}

/* What the case's encoders mean on the screen in front of them, with two
 * wired (ui_knobs.h). Only the queue's actions: the touch panel speaks the
 * one encoder's language on purpose and goes straight to ui_handle_input(). */
static board_input_action_t ui_knob_action(board_input_action_t action)
{
    if (!s_two_knobs) return action;
    ui_knobs_screen_t screen = UI_KNOBS_SCREEN_OTHER;
    if (s_settings_open) {
        screen = UI_KNOBS_SCREEN_OTHER;
    } else if (s_quick.open) {
        screen = UI_KNOBS_SCREEN_QUICK;
    } else if (s_yandex_open) {
        screen = s_yandex_mode == UI_YANDEX_MODE_LIST ? UI_KNOBS_SCREEN_LIST : UI_KNOBS_SCREEN_OTHER;
    } else if (ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_STATION_LIST) {
        screen = UI_KNOBS_SCREEN_LIST;
    } else if (ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_SOURCE) {
        screen = ui_fm_tune_is_active(&s_fm_tune)      ? UI_KNOBS_SCREEN_TUNE
                 : ui_seek_is_active(&s_player_seek) ? UI_KNOBS_SCREEN_SEEK
                                                     : UI_KNOBS_SCREEN_PLAYER;
    }
    return ui_knobs_translate(action, screen);
}

static void ui_task(void *arg)
{
    (void)arg;
    ui_touch_gesture_init(&s_touch);
    ui_click_gesture_init(&s_touch_fm_click);
    while (true) {
        board_input_action_t action;
        if (xQueueReceive(s_input_queue, &action, pdMS_TO_TICKS(10)) == pdTRUE) {
            ui_handle_input(ui_knob_action(action));
            /* Drain whatever else is already queued before rendering.
             *
             * Taking one event per pass capped input at one event per loop
             * iteration, and an iteration also redraws the meter and runs
             * lv_timer_handler(). The encoder is polled every 5 ms, so a quick
             * turn produced events far faster than that cap and they drained
             * afterwards - the knob appeared to keep turning by itself. There
             * is nothing to gain from a redraw between two clicks of the same
             * gesture; the queue holds 16, so this cannot spin for long. */
            while (xQueueReceive(s_input_queue, &action, 0) == pdTRUE) {
                ui_handle_input(ui_knob_action(action));
            }
        }
        ui_touch_poll();
        if (ui_click_gesture_poll(&s_like_click, ui_tick_get_ms()) == UI_CLICK_SINGLE) {
            ui_submit_like_press(false);
        }
        ui_fm_tune_tick();
        if (ui_click_gesture_poll(&s_list_click, ui_tick_get_ms()) == UI_CLICK_SINGLE &&
            ui_player_state_view(&s_player_ui) == UI_PLAYER_VIEW_SOURCE) {
            ui_open_source_list(ui_player_state_source(&s_player_ui));
        }
        switch (ui_click_gesture_poll(&s_player_click, ui_tick_get_ms())) {
        case UI_CLICK_SINGLE:
            ui_toggle_playback();
            break;
        // Only reachable where a third press was worth waiting for: with
        // scrubbing available the double has to outlast its own window before
        // it can be told from the start of a triple.
        case UI_CLICK_DOUBLE:
            ui_open_source_list(ui_player_state_source(&s_player_ui));
            break;
        default:
            break;
        }
        /* The volume can change under this task: a phone over Bluetooth
         * sets it straight on the board. Treated exactly like a turn of the
         * knob - published, saved after it settles - or the next reload of
         * the settings put the file's old value back, and the phone and the
         * panel disagreed after every quick drag of the slider. */
        /* Somebody has moved the volume off the one the alarm set, so it is
         * an ordinary volume again and the adoption below may have it. */
        if (s_alarm_volume_held && board_audio_volume() != s_alarm_volume) {
            s_alarm_volume_held = false;
        }
        ui_dial_station(ui_station_dial_poll(&s_dial, ui_station_count(), ui_tick_get_ms()));
        ui_knob_dial_poll();
        if (!s_volume_save_pending && !s_sleep_fading && !s_alarm_volume_held && !s_muted &&
            board_audio_volume() != s_device_settings.volume) {
            s_device_settings.volume = board_audio_volume();
            s_volume_save_pending = true;
            s_volume_changed_ms = ui_tick_get_ms();
            device_settings_publish(&s_device_settings);
            ui_update_footer();
        }
        /* The speaker can change under this task too: a paired one that is
         * switched on calls the module itself, whichever was chosen. What is
         * playing is the speaker, so the choice follows it - the settings,
         * the module's memory and the page then name the same device. */
        ui_adopt_speaker();
        if (ui_volume_commit_due(s_volume_save_pending, s_volume_changed_ms,
                                 ui_tick_get_ms(), UI_VOLUME_SETTLE_MS)) {
            s_volume_save_pending = false;
            (void)device_settings_save_volume_later(&s_device_settings, board_audio_volume());
        }
        if (ui_volume_commit_due(s_brightness_save_pending, s_brightness_changed_ms,
                                 ui_tick_get_ms(), UI_BRIGHTNESS_SETTLE_MS)) {
            s_brightness_save_pending = false;
            (void)device_settings_save_brightness_later(&s_device_settings,
                                                        s_device_settings.brightness);
        }
        if (ui_volume_commit_due(s_tone_save_pending, s_tone_changed_ms, ui_tick_get_ms(),
                                 UI_BRIGHTNESS_SETTLE_MS)) {
            s_tone_save_pending = false;
            (void)device_settings_save_tone_later(&s_device_settings, s_device_settings.tone_bass,
                                                  s_device_settings.tone_treble);
        }
        // After the two commits above, so a change of our own is already on the
        // card and cannot be read back as if it were somebody else's.
        if (device_settings_take_changed()) {
            ui_reload_settings();
        }
        /* The sleep timer, in the same pass as everything else that watches a
         * clock. Taking the expiry is what disarms it, so this can only start
         * the fade once. */
        if (!s_sleep_fading && sleep_timer_service_take_expired()) {
            ui_sleep_fade_begin(ui_tick_get_ms());
            ESP_LOGI(TAG, "sleep timer expired; fading out");
        }
        if (s_sleep_fading) ui_sleep_fade_step(ui_tick_get_ms());
        /* The alarm watches the same clock in the same pass. Not while the
         * sleep timer is fading out: that ends in a deep sleep or a pause a
         * few seconds from now, and whatever the alarm started would be
         * stopped again. */
        if (!s_sleep_fading) ui_alarm_poll(ui_tick_get_ms());
        ui_alarm_stop_poll(ui_tick_get_ms());
        if (atomic_exchange_explicit(&s_web_activity, false, memory_order_acq_rel)) {
            (void)ui_peek_cancel(&s_peek);
            (void)ui_screensaver_wake(&s_saver, s_device_settings.screensaver, ui_tick_get_ms());
        }
        ui_auto_backlight_poll(ui_tick_get_ms());
        ui_remote_seek_poll(ui_tick_get_ms());
        ui_screensaver_poll(ui_tick_get_ms());
        ui_quick_poll(ui_tick_get_ms());
        ui_ota_poll(ui_tick_get_ms());
        player_snapshot_t snapshot;
        player_control_get_snapshot(&snapshot);
        ui_listen_overlay_sync(snapshot.listening);
        s_track_marks = !snapshot.track_likeable  ? -1
                        : snapshot.track_disliked ? 2
                        : snapshot.track_liked    ? 1
                                                  : 0;
        ui_autoplay_step(&snapshot);
        ui_autoplay_retry_step(&snapshot);
        ui_track_previous_source(&snapshot);
        ui_remote_source_poll();
        ui_alarm_ring_step(&snapshot);
        ui_alarm_rise_step(&snapshot, ui_tick_get_ms());
        if (s_power_mark_paused && snapshot.playback_state == PLAYER_PLAYBACK_PLAYING) {
            power_mark_write(POWER_MARK_AWAKE);
            s_power_mark_paused = false;
        }
        // Only the strip on screen: the others are on parents LVGL is not
        // drawing, so writing them would be work for nothing.
        {
            lv_obj_t *active = lv_screen_active();
            ui_status_strip_t *strip = active == s_source_screen         ? &s_source_strip
                                       : active == s_menu_screen         ? &s_menu_strip
                                       : active == s_feed_screen         ? &s_feed_strip
                                       : active == s_station_list_screen ? &s_list_strip
                                       : active == s_yandex_screen       ? &s_yandex_strip
                                                                         : NULL;
            ui_status_strip_update(strip, &snapshot);
            ui_min_list_t *min_list = active == s_station_list_screen ? &s_min_stations
                                      : active == s_yandex_screen       ? &s_min_yandex
                                      : active == s_settings_screen     ? &s_min_settings
                                                                        : NULL;
            if (ui_min_list_active(min_list)) {
                char clock_text[8];
                char temperature[16];
                const ui_minimal_status_t status = ui_minimal_status_now(
                    &snapshot, clock_text, sizeof(clock_text), temperature, sizeof(temperature));
                ui_min_list_update_status(min_list, &status);
            }
            if (active == s_feed_screen && ui_min_feed_active()) {
                char clock_text[8];
                char temperature[16];
                const ui_minimal_status_t status = ui_minimal_status_now(
                    &snapshot, clock_text, sizeof(clock_text), temperature, sizeof(temperature));
                ui_min_feed_update_status(&status);
                s_min_menu_playing = ui_playback_running(&snapshot) ? snapshot.active_source
                                                                    : AUDIO_SOURCE_NONE;
                // Every pass: the song at the bottom changes without a key.
                ui_update_min_feed();
            }
            if (active == s_menu_screen && ui_min_list_active(&s_min_menu)) {
                char clock_text[8];
                char temperature[16];
                const ui_minimal_status_t status = ui_minimal_status_now(
                    &snapshot, clock_text, sizeof(clock_text), temperature, sizeof(temperature));
                ui_min_list_update_status(&s_min_menu, &status);
                /* "ИГРАЕТ" follows what plays, which moves without a key -
                 * a station that stops, autoplay that starts one. */
                const audio_source_t playing = ui_playback_running(&snapshot)
                                                   ? snapshot.active_source
                                                   : AUDIO_SOURCE_NONE;
                if (playing != s_min_menu_playing) {
                    s_min_menu_playing = playing;
                    ui_update_min_menu();
                }
            }
        }
        ui_update_vu();
        ui_update_footer();
#if UI_SRC_SOURCE_ROW
        ui_update_source_row();
#endif
        ui_update_cover();
        if (s_settings_open) {
            /* Wrap-safe, the same subtraction the station list's idle close
             * uses: the tick is a 32-bit millisecond counter. */
            if (s_qr_open &&
                (uint32_t)(ui_tick_get_ms() - s_qr_opened_ms) >= UI_QR_IDLE_TIMEOUT_MS) {
                ui_hide_qr();
            }
            /* The same timeout, and the same reasoning: nothing on either
             * overlay changes, so one left up is one nobody is reading. */
            if (s_about_open &&
                (uint32_t)(ui_tick_get_ms() - s_about_opened_ms) >= UI_QR_IDLE_TIMEOUT_MS) {
                ui_hide_about();
            }
            /* Asked before the snapshot is applied, which is what moves the
             * mark it compares against. */
            const bool started_elsewhere =
                ui_player_state_started_elsewhere(&s_player_ui, &snapshot);
            /* The player's view follows the snapshot here too rather than
             * freezing until this screen closes. It has to: with no home
             * screen this screen is opened right after a stop is posted, and a
             * command whose confirmation is never read stays pending for ever
             * - which would also make every start below look like one of ours.
             * Nothing is drawn from the view while this screen is up; the way
             * out reads it. */
            ui_player_state_apply_snapshot(&s_player_ui, &snapshot, ui_tick_get_ms());
            if (started_elsewhere) {
                /* A start that came from somewhere else - the web pressed
                 * play, or picked a source - brings the player up here too.
                 * Without it the panel went on showing the settings list while
                 * the music played, with nothing on screen saying so. */
                ESP_LOGI(TAG, "playback started elsewhere; leaving settings for the player");
                ui_close_settings();
            } else {
                ui_update_settings();
            }
        } else if (s_yandex_open) {
            /* Asked before the snapshot is applied, which is what moves the
             * mark it compares against - and only when this screen is not in
             * the middle of starting a station itself, because between its two
             * steps nothing is pending and its own start would read as
             * somebody else's. */
            const bool started_elsewhere =
                s_yandex_start_row == PLAYER_ITEM_NONE &&
                ui_player_state_started_elsewhere(&s_player_ui, &snapshot);
            /* The player's own state still has to follow the snapshot: this
             * screen posts commands, and a command whose confirmation is never
             * read stays pending for ever - which is exactly what refused
             * every attempt to start a station from here. */
            ui_player_state_apply_snapshot(&s_player_ui, &snapshot, ui_tick_get_ms());
            if (started_elsewhere) {
                ESP_LOGI(TAG, "playback started elsewhere; leaving the Yandex screen");
                ui_close_yandex();
            } else {
                ui_yandex_step_start(&snapshot);
                // Polled rather than driven by input: the countdown ticks and
                // the confirmation arrives from the network, neither of which
                // is a button press.
                ui_update_yandex();
                /* The same return timer the station list has, on the same 10 s.
                 * Only over the list: a pairing code takes a minute to type on
                 * a phone, and closing that screen out from under someone doing
                 * it would be a fault, not a convenience. Nor while a station
                 * this screen asked for is still starting - the wait is the
                 * screen doing what it was told, not the user having wandered
                 * off. */
                if (s_yandex_open && s_yandex_mode == UI_YANDEX_MODE_LIST &&
                    s_yandex_start_row == PLAYER_ITEM_NONE &&
                    ui_playback_running(&snapshot) &&
                    station_list_idle_timeout_elapsed(&s_yandex_list, ui_tick_get_ms(),
                                                      UI_STATION_LIST_IDLE_TIMEOUT_MS)) {
                    ui_close_yandex();
                }
            }
        } else {
            ui_sync_player_snapshot(&snapshot);
            /* After the sync, not before: it is the snapshot that clears the
             * pending stop this is waiting on. */
            if (s_radio_home_pending && !s_autoplay_pending) {
                s_radio_home_pending = !ui_open_radio_home();
            }
        }
        ui_scroll_tick();
        /* Driven from here because this is the one task that is always
         * running and has stack to spare; it reports on its own schedule and
         * is a few comparisons in between. */
        system_report_tick(ui_tick_get_ms());
        /* A repaint this slow is a fault, not a slow frame: the loop is meant
         * to run in tens of milliseconds, and the display task holds a core
         * while it draws. Kept because the fault that motivated it - LVGL
         * looping forever inside one call - was invisible from the outside
         * except as a frozen screen. */
        {
            const int64_t started = esp_timer_get_time();
            lv_timer_handler();
            const int64_t took = (esp_timer_get_time() - started) / 1000;
            // A screen change legitimately repaints every pixel on the panel,
            // and what that costs is the panel's, not a constant: 200 ms on
            // the 320x240 screen this was written against, 442 on the
            // 480x320 one - which warned about the first draw of its player
            // screen every boot, for a frame that was doing exactly what it
            // had been asked to. The threshold is derived from the panel in
            // ui_layout.h and still comes out at the 400 ms that used to be
            // typed here on the first one.
            if (took > UI_REPAINT_WARN_MS) {
                lv_obj_t *active = lv_screen_active();
                ESP_LOGW(TAG, "slow repaint: %dms on %s", (int)took,
                         active == s_source_screen    ? "player"
                         : active == s_feed_screen    ? "feed"
                         : active == s_menu_screen    ? "menu"
                         : active == s_settings_screen ? "settings"
                         : active == s_yandex_screen  ? "yandex"
                         : active == s_station_list_screen ? "list"
                                                       : "other");
            }
        }
    }
}

/* Makes the screen show the theme the settings name. Nothing happens when it
 * is the one already shown, which is every settings reload but the one that
 * changed it.
 *
 * The shared styles carry every colour set when an object was built, and
 * LVGL repaints what uses them once told - the screens through
 * lv_obj_report_style_change(), the quick panel on the top layer, which that
 * walk does not reach, by hand. What remains are the colours that follow
 * state, set locally by the update that owns them: the three marks below
 * remember what they last showed and would skip the repaint, so they are made
 * to forget, and the rest are simply run again. The Wi-Fi bars and the VU
 * blocks remember the colour itself, so a new palette is already a change to
 * them. */
/* The minimal style's theme, from its own two settings. */
static void ui_min_palette_from_settings(ui_min_palette_t *palette)
{
    _Static_assert(DEVICE_MIN_THEME_COLORS == UI_MIN_THEME_BASE_ROLES,
                   "the stored colours are the minimal theme's base roles");
    if (s_device_settings.min_theme == DEVICE_THEME_CUSTOM) {
        ui_min_theme_derive(s_device_settings.min_theme_colors, palette);
    } else {
        ui_min_theme_standard(palette);
    }
}

/* The minimal screens and the classic objects dressed for them, in a new
 * theme: what each set locally by its state, set again. */
static void ui_min_repaint(void)
{
    ui_minimal_repaint();
    ui_min_feed_repaint();
    ui_min_list_repaint(&s_min_menu);
    ui_min_list_repaint(&s_min_stations);
    ui_min_list_repaint(&s_min_yandex);
    ui_min_list_repaint(&s_min_settings);
    ui_settings_paint_minimal();
    ui_about_paint_minimal();
    ui_yandex_paint_minimal();
    ui_quick_paint_minimal();
}

static void ui_apply_theme(void)
{
    /* Under the minimal style its own theme decides everything, the windows
     * over its screens and the screensavers included: the classic theme is
     * kept for the classic style and moves nothing here (Ден, 2026-12-16). */
    ui_palette_t palette;
    bool minimal_changed = false;
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_palette_t minimal;
        ui_min_palette_from_settings(&minimal);
        minimal_changed = ui_min_set_palette(&minimal);
        ui_min_theme_classic(&minimal, &palette);
    } else if (s_device_settings.theme == DEVICE_THEME_CUSTOM) {
        _Static_assert(DEVICE_THEME_COLORS == UI_THEME_BASE_ROLES,
                       "the stored colours are the theme's base roles");
        ui_theme_derive(s_device_settings.theme_colors, &palette);
    } else {
        ui_theme_preset(s_device_settings.theme == DEVICE_THEME_CONTRAST ? UI_THEME_CONTRAST
                                                                         : UI_THEME_STANDARD,
                        &palette);
    }
    if (minimal_changed) ui_min_repaint();
    if (memcmp(&palette, &s_palette, sizeof(palette)) == 0 && !minimal_changed) return;
    s_palette = palette;
    for (int paint = 0; paint < UI_PAINT_COUNT; ++paint) {
        for (int role = 0; role < UI_ROLE_COUNT; ++role) {
            if (s_role_style_made[paint][role]) {
                ui_role_style_fill((ui_paint_t)paint, (ui_role_t)role);
            }
        }
    }
    /* Colours only, so under the minimal style a redraw does - as in
     * ui_min_set_palette(), and for the same second this would cost. The
     * classic style keeps the full report it was released with. */
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_layer_top());
    } else {
        lv_obj_report_style_change(NULL);
        lv_obj_refresh_style(lv_layer_top(), LV_PART_ANY, LV_STYLE_PROP_ANY);
    }

    s_saver_recolour = true;
    s_source_like_shown = -2;
    s_fm_marks_stereo = -1;
    s_fm_marks_signal = -1;
    s_quick_cursor_shown = UI_QUICK_CURSOR_NONE;
    ui_fm_tune_paint(ui_fm_tune_is_active(&s_fm_tune));
    ui_update_menu_highlight();
    ui_update_feed_screen();
    ui_update_station_list();
    ui_update_yandex_rows();
    ui_update_settings();
    ui_quick_refresh();
}


/* The minimal style's faces carry Roboto's alphabet, which is narrower than
 * DejaVu's: a Cyrillic letter past 0x045F - Kazakh Ә, say - would come out as
 * a box. Each is pointed at the DejaVu face of about its size instead, so
 * the character is drawn - in the other face, which is the lesser harm. Set
 * here rather than in the generated files, which would link both DejaVu faces
 * into every build; these two are the ones this layout already uses. And
 * their line heights are checked against the copy the layout was compiled
 * with, as the standard faces' are. */
static void ui_fonts_init(void)
{
    lv_font_t *const faces[] = {
        UI_MIN_FONT_CAPTION, UI_MIN_FONT_SMALL, UI_MIN_FONT_BODY,
        UI_MIN_FONT_EMPH,    UI_MIN_FONT_TITLE,
    };
    for (size_t index = 0; index < sizeof(faces) / sizeof(faces[0]); ++index) {
        faces[index]->fallback = faces[index] == UI_MIN_FONT_TITLE ? UI_FONT_TITLE : UI_FONT_BODY;
    }
    const struct {
        const lv_font_t *face;
        int line_h;
    } checks[] = {
        {UI_MIN_FONT_CAPTION, UI_MIN_CAPTION_LINE_H}, {UI_MIN_FONT_SMALL, UI_MIN_SMALL_LINE_H},
        {UI_MIN_FONT_BODY, UI_MIN_BODY_LINE_H},       {UI_MIN_FONT_EMPH, UI_MIN_EMPH_LINE_H},
        {UI_MIN_FONT_TITLE, UI_MIN_TITLE_LINE_H},     {UI_MIN_FONT_FREQ, UI_MIN_FREQ_LINE_H},
    };
    for (size_t index = 0; index < sizeof(checks) / sizeof(checks[0]); ++index) {
        if (checks[index].face->line_height != checks[index].line_h) {
            ESP_LOGE(TAG, "minimal font %u: line height %d, layout says %d", (unsigned)index,
                     (int)checks[index].face->line_height, checks[index].line_h);
        }
    }
}

esp_err_t ui_init(void)
{
    if (s_input_queue != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "init memory: internal_free=%u internal_largest=%u dma_largest=%u draw_buffer=%u",
             (unsigned int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL),
             (unsigned int)UI_DRAW_BUFFER_SIZE);
    /* The layout was compiled against the line heights copied into
     * ui_font_metrics.h from the generated fonts. A face regenerated at another
     * size, or a line mistyped when a size was added for a new panel, moves
     * every row on every screen by a pixel or two - which shows up as text that
     * touches and points at nothing. The fonts know their own metrics, but only
     * now that LVGL is up, so this is the earliest the copy can be checked. */
    if (UI_FONT_BODY->line_height != UI_FONT_BODY_LINE_H ||
        UI_FONT_TITLE->line_height != UI_FONT_TITLE_LINE_H) {
        ESP_LOGE(TAG,
                 "font metrics disagree with the layout: body %d vs %d, title %d vs %d",
                 (int)UI_FONT_BODY->line_height, (int)UI_FONT_BODY_LINE_H,
                 (int)UI_FONT_TITLE->line_height, (int)UI_FONT_TITLE_LINE_H);
    }
    if (UI_FONT_LEVEL->line_height != UI_SRC_LEVEL_LINE_H) {
        ESP_LOGE(TAG, "font metrics disagree with the layout: level %d vs %d",
                 (int)UI_FONT_LEVEL->line_height, (int)UI_SRC_LEVEL_LINE_H);
    }
    ui_fonts_init();

    /* Before the web server exists to arm it and before the task that
     * watches it starts. */
    sleep_timer_service_init();

    /* The board's own queue, read here directly. A task in main used to
     * move every action from that queue into one of the screen's own, which
     * cost 3 KB of internal stack to copy a byte at a time. A board with no
     * input at all still gets a queue, for ui_post_input(). */
    s_input_queue = board_input_queue();
    s_input_queue_owned = s_input_queue == NULL;
    if (s_input_queue_owned) {
        s_input_queue = xQueueCreate(UI_INPUT_QUEUE_LENGTH, sizeof(board_input_action_t));
    }
    if (s_input_queue == NULL) {
        ESP_LOGE(TAG, "input queue allocation failed");
        return ESP_ERR_NO_MEM;
    }
    ui_menu_init(&s_menu);
    ui_player_state_init(&s_player_ui);
    ui_click_gesture_init(&s_player_click);
    ui_click_gesture_init(&s_like_click);
    ui_vu_meter_init(&s_vu_state[0]);
    ui_vu_meter_init(&s_vu_state[1]);
    s_vu_updated_ms = ui_tick_get_ms();
    s_waiting_for_source_item = false;
    /* PSRAM, and not fatal if it fails: without it the tile keeps showing its
     * placeholder and everything else on the screen still works. */
    /* The decoder fits pictures into whatever the layout keeps for them, and
     * it cannot read the layout itself - album_art is a leaf component. Set
     * before anything can decode a cover, which is before any source starts. */
    album_art_set_square(UI_SRC_ART_SIZE);
    s_source_cover_pixels = heap_caps_malloc(ALBUM_ART_PIXELS * sizeof(uint16_t),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_source_cover_pixels == NULL) {
        ESP_LOGW(TAG, "no memory for the cover; the placeholder tile stays");
    }
    ui_theme_preset(UI_THEME_STANDARD, &s_palette);
    lv_init();
    lv_tick_set_cb(ui_tick_get_ms);

    lv_color_t *buffer1 = heap_caps_malloc(UI_DRAW_BUFFER_SIZE,
                                           MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (buffer1 == NULL) {
        ESP_LOGE(TAG, "draw buffer allocation failed: buffer=%p dma_largest=%u",
                 buffer1,
                 (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
        heap_caps_free(buffer1);
        ui_release_input_queue();
        return ESP_ERR_NO_MEM;
    }

    s_display = lv_display_create(TFT_WIDTH, TFT_HEIGHT);
    if (s_display == NULL) {
        ESP_LOGE(TAG, "LVGL display allocation failed: internal_largest=%u",
                 (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        heap_caps_free(buffer1);
        ui_release_input_queue();
        return ESP_ERR_NO_MEM;
    }
    lv_display_set_color_format(s_display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_display, buffer1, NULL, UI_DRAW_BUFFER_SIZE,
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_display, ui_flush);
    /* Read here as well as below, where the rest of the settings are applied:
     * the style decides which screens are built, and they are built now. */
    s_built_style = device_settings_init(&s_device_settings) ? s_device_settings.style
                                                             : DEVICE_STYLE_STANDARD;
    /* Before the first minimal object: each takes its colour from the theme
     * as it is made. */
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_palette_t minimal;
        ui_min_palette_from_settings(&minimal);
        (void)ui_min_set_palette(&minimal);
    }
    ui_create_menu_screen();
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_list_create(&s_min_menu, s_menu_screen);
        /* Why a source refused to open is said on the classic screen's bottom
         * line, which the panel would cover. */
        lv_obj_move_foreground(s_menu_notice);
        ui_update_menu_highlight();
    }
    ui_create_feed_screen();
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_feed_create(s_feed_screen);
        lv_obj_move_foreground(s_feed_notice);
        ui_update_min_feed();
    }
    ui_create_settings_screen();
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_list_create_rows(&s_min_settings, s_settings_screen,
                                (size_t)((UI_SET_BAND_Y - UI_SET_NOTICE_H - UI_MIN_LIST_Y) /
                                         UI_MIN_LIST_ROW_H));
        /* Over the panel: the line a refused change is explained on, the
         * address band and the two covers, the first three dressed for it. */
        ui_settings_restyle_minimal();
        ui_about_restyle_minimal();
        lv_obj_move_foreground(s_settings_notice);
        lv_obj_move_foreground(s_settings_web_band);
        lv_obj_move_foreground(s_qr_overlay);
        lv_obj_move_foreground(s_about_overlay);
    }
    ui_create_yandex_screen();
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_list_create(&s_min_yandex, s_yandex_screen);
        ui_yandex_restyle_minimal();
    }
    ui_create_source_screen();
    if (s_built_style == DEVICE_STYLE_MINIMAL) ui_minimal_create(s_source_screen);
    ui_create_station_list_screen();
    if (s_built_style == DEVICE_STYLE_MINIMAL) {
        ui_min_list_create(&s_min_stations, s_station_list_screen);
    }
    ui_create_screensaver();
    ui_create_weather_saver();
    ui_quick_create();
    if (s_built_style == DEVICE_STYLE_MINIMAL) ui_quick_restyle_minimal();
    ui_volume_overlay_create();
    ui_listen_overlay_create();
    s_two_knobs = board_has_second_encoder();
    if (s_two_knobs) ui_knob_dial_create();
    ui_list_bubble_create();
    ui_strip_create();
    ui_ota_create();
    ui_quick_menu_init(&s_quick);
    ui_quick_menu_set_rows(&s_quick, (uint8_t)UI_QUICK_ROW_COUNT);
    /* Always there, both of them: the backlight is what somebody reaches for
     * in the evening, and the sleep timer and the alarm have no rows on the
     * settings screen at all. The Bluetooth row is added by the poll. */
    ui_quick_menu_set_visible(&s_quick, UI_QUICK_ITEM_BRIGHTNESS, true);
    ui_screensaver_init(&s_saver, ui_tick_get_ms());
    ui_peek_init(&s_peek);
    alarm_guard_init(&s_alarm_guard);
    /* Taken once, and it decides two things further down: the panel stays dark
     * until the alarm rings, and autoplay does not resume last night's source
     * over this morning's station. */
    s_alarm_boot_dark = alarm_boot_take_pending();
    alarm_off_guard_init(&s_alarm_off_guard);
    if (!device_settings_init(&s_device_settings)) {
        lv_label_set_text(s_settings_notice, ui_text(DEVICE_TEXT_SETTINGS_READ_FAILED));
    } else {
        ui_apply_display_rotation();
        ui_apply_theme();
        ui_backlight_apply(s_device_settings.brightness);
        ui_apply_files_end();
        /* Once, here: from now on the player follows the tuner and this
         * screen writes down where it went. */
        player_control_set_fm_frequency((uint32_t)s_device_settings.fm_frequency_khz);
    }
    /* After the settings are read and the visibility they decide is applied:
     * the model asks how many rows the home screen would have, and before this
     * point the answer counts a Yandex row the switch may have turned off. */
    ui_apply_source_visibility();
    ui_settings_model_set_bluetooth(board_has_bluetooth());
    ui_settings_model_set_fm(ui_fm_tuner_answered());
    ui_settings_model_set_spdif(board_has_spdif() && board_has_dac());
    ui_settings_model_set_minimal(s_built_style == DEVICE_STYLE_MINIMAL);
    ui_settings_model_init(&s_settings_model, ui_home_screen_exists());
    // Before anything can play: the board defaults to full volume, and coming
    // back from a power cut at full blast when the user had it at 20 is the
    // kind of surprise a saved setting exists to prevent.
    board_audio_set_volume(s_device_settings.volume);
    ui_apply_tone();
    ui_apply_audio_output();
    ui_apply_bt_output();
    // Before the task starts: a browser that connects first would otherwise be
    // told the device has no settings at all.
    device_settings_publish(&s_device_settings);
    ui_apply_device_name();
    // Asked with both volumes assumed ready: this only decides whether there is
    // anything to wait for at all. What is actually there is settled later, by
    // ui_autoplay_step(), once the drive has had time to enumerate.
    /* Never on a boot the alarm asked for: it is still set here, nothing has
     * had a key to press yet, and the station about to ring is not the one
     * that was playing last night. */
    /* Back from a power cut into something that was playing: resumed past
     * the autoplay switch, which is about the power button, as the alarm set
     * to "last source" resumes it. */
    s_autoplay_for_alarm = power_restore_take_resume();
    /* Back from a power cut into a radio whose sound was off - the timer's
     * pause, or the schedule's "off" in that mode: nothing starts, autoplay
     * or not, and the panel shows what it shows with nothing playing. */
    s_power_mark_paused = power_restore_take_quiet();
    s_autoplay_pending = !s_alarm_boot_dark && !s_power_mark_paused &&
                         (s_autoplay_for_alarm ? ui_autoplay_decide_resume : ui_autoplay_decide)(
                             &s_device_settings, FILE_BROWSER_MEDIA_READY,
                             FILE_BROWSER_MEDIA_READY, true, BOARD_HAS_YANDEX_MUSIC,
                             BOARD_HAS_DLNA, board_has_bluetooth(),
                             ui_fm_tuner_answered()) != UI_AUTOPLAY_HOME;
    s_autoplay_started_ms = ui_tick_get_ms();
    /* Through the same call the rest of the firmware uses, so a device with no
     * home screen boots straight into the radio instead of onto a screen it
     * would never show again. Autoplay, if it is on, replaces this a moment
     * later from the poll loop. */
    ui_load_menu_screen();

    // Pinned to core 0 alongside Wi-Fi and lwIP: LVGL rendering and the
    // synchronous SPI flush are not time critical, but they are long enough to
    // stall the audio decoder pinned to core 1 if the scheduler puts them
    // there.
    if (xTaskCreatePinnedToCore(ui_task, "ui", UI_TASK_STACK_SIZE, NULL, UI_TASK_PRIORITY,
                                NULL, 0) != pdPASS) {
        ESP_LOGE(TAG, "UI task allocation failed: internal_free=%u internal_largest=%u",
                 (unsigned int)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        lv_display_delete(s_display);
        s_display = NULL;
        heap_caps_free(buffer1);
        ui_release_input_queue();
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "LVGL UI initialized");
    return ESP_OK;
}

bool ui_request_source(audio_source_t source)
{
    if (source == AUDIO_SOURCE_NONE) return false;
    atomic_store_explicit(&s_web_source_request, (int)source, memory_order_release);
    return true;
}

void ui_note_web_activity(void)
{
    atomic_store_explicit(&s_web_activity, true, memory_order_release);
}

bool ui_post_input(board_input_action_t action)
{
    if (s_input_queue == NULL || action == BOARD_INPUT_ACTION_NONE) {
        return false;
    }
    if (xQueueSend(s_input_queue, &action, 0) != pdTRUE) {
        ESP_LOGW(TAG, "input queue full; action=%d dropped", (int)action);
        return false;
    }
    return true;
}
