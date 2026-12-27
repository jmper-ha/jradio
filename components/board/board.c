#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "driver/ledc.h"
#include "driver/rmt_tx.h"
#include "driver/rtc_io.h"
#include "soc/soc_caps.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "audio_level.h"
#include "audio_spectrum.h"
#include "audio_tone.h"
#include "audio_volume.h"
#include "board.h"
#include "board_amplifier.h"
#include "audio_pcm_convert.h"
#include "audio_decimate.h"
#include "audio_spdif.h"
#include "board_es9038q2m.h"
#include "board_es8311.h"
#include "board_ssm3582.h"
#include "ssm3582.h"
#include "board_config.h"
#include "board_audio_health.h"
#include "board_audio_startup.h"
#include "board_audio_format.h"
#include "board_display_profile.h"
#include "display/board_panel.h"
#include "boot_splash.h"
#include "board_options.h"
#include "board_ws2812.h"
#include "board_touch.h"
#include "board_input.h"
#include "ir_wake_stub.h"
#include "board_features.h"
#include "ir_receiver.h"
#include "remote_control.h"
#include "pcm_diagnostics.h"

/* Parts this file has code for. Selecting anything else in board_options.h
 * fails the build rather than initialising a device that then misbehaves. */
/* The SPI host enum is not numbered by peripheral, so map it explicitly. */
#if DISPLAY_SPI_PERIPHERAL == 2
#define LCD_HOST SPI2_HOST
#elif DISPLAY_SPI_PERIPHERAL == 3
#define LCD_HOST SPI3_HOST
#else
#error "unsupported DISPLAY_SPI_PERIPHERAL"
#endif

/* Whether to block until the panel has taken a band. A firmware tradeoff
 * rather than a fact about the hardware: LVGL is given a single draw buffer,
 * so the flush must complete before that buffer is reused.
 *
 * The height of a band used to be here beside it and is now the panel's, in
 * board_display_profile.h: what it really sizes is two static buffers, and on
 * a 480 px panel twenty rows costs half again what it costs on a 320 px one. */
#define LCD_WAIT_FOR_TRANSFER 1
/* Zero the DMA buffer after each callback so a stalled writer clocks out
 * silence rather than replaying the last block. */
#define I2S_AUTO_CLEAR_AFTER_CB 1
/* ledc_timer_bit_t enumerators are the bit counts themselves, which lets the
 * option stay a plain number. Verified rather than assumed. */
_Static_assert(LEDC_TIMER_13_BIT == 13,
               "ledc_timer_bit_t no longer equals its bit count");
#if defined(AUDIO_AMP_GPIO) && !defined(AUDIO_AMP_ON_LEVEL)
#error "AUDIO_AMP_GPIO also needs AUDIO_AMP_ON_LEVEL: which level lets the amplifier play"
#endif
#if defined(PERIPHERAL_POWER_GPIO) && !defined(PERIPHERAL_POWER_ON_LEVEL)
#error "PERIPHERAL_POWER_GPIO also needs PERIPHERAL_POWER_ON_LEVEL: which level feeds the board"
#endif
// The same rule board_config.c reports for a board.csv: see BOARD_ISSUE_SPDIF_ON_BOOT_PIN.
#if defined(AUDIO_SPDIF_GPIO) && (AUDIO_SPDIF_GPIO == 0)
#error "AUDIO_SPDIF_GPIO 0: the coaxial divider holds it low at reset, which is download mode - pick another pin"
#endif
/* The wiring: out of the `board` partition when it holds one the rules
 * accept, out of board_options.h otherwise - see board_config_load(). Read
 * at every use rather than copied, since it never changes after boot. */
static const board_config_t *wiring(void)
{
    return board_config_get();
}

/* The SSM3582 and the ES9038Q2M in the DAC's place: picked in board.csv, so a
 * run-time question rather than the build's AUDIO_DAC. */
static bool board_dac_is_ssm3582(void)
{
    return wiring()->dac == DAC_SSM3582;
}

static bool board_dac_is_es9038q2m(void)
{
    return wiring()->dac == DAC_ES9038Q2M;
}

static bool board_dac_is_es8311(void)
{
    return wiring()->dac == DAC_ES8311;
}

// For the log: the chip the wiring names, which the build's name may not be.
static const char *board_dac_name(void)
{
    if (!board_has_dac()) return "I2S bus";
    if (board_dac_is_ssm3582()) return "SSM3582";
    if (board_dac_is_es9038q2m()) return "ES9038Q2M";
    if (board_dac_is_es8311()) return "ES8311";
    if (wiring()->dac == DAC_NS4168) return "NS4168";
    if (wiring()->dac == DAC_PCM5102) return "PCM5102";
    return BOARD_DAC_NAME;
}

static bool s_spdif_on;

// What the sound goes out of now, for the log.
static const char *board_output_name(void)
{
    return s_spdif_on ? "S/PDIF" : board_dac_name();
}

static gpio_num_t wired(int8_t pin)
{
    return pin >= 0 ? (gpio_num_t)pin : GPIO_NUM_NC;
}

/* How long the rails outside the module are given before anything is
 * addressed: the panel's own reset sequence follows, and the card wants a
 * quiet supply for its first command. */
#define PERIPHERAL_POWER_SETTLE_MS 50
/* The longest we wait for the sleep button to come back up before sleeping
 * anyway - see board_deep_sleep(). */
#define BOARD_SLEEP_RELEASE_WAIT_MS 3000
#define BACKLIGHT_DUTY_RES ((ledc_timer_bit_t)BACKLIGHT_DUTY_BITS)
#define BACKLIGHT_MAX_DUTY ((1U << BACKLIGHT_DUTY_BITS) - 1U)
#define I2S_BYTES_PER_FRAME \
    (AUDIO_CHANNEL_COUNT * (AUDIO_BITS_PER_SAMPLE / 8U))
#define I2S_DMA_BUFFER_BYTES (I2S_DMA_FRAME_NUM * I2S_BYTES_PER_FRAME)
#define AUDIO_HEALTH_REPORT_MS 10000U
/* Averaging window for the level meter, in frames: 256 is 5.8 ms at 44.1 kHz.
 * A decoded block is 23-26 ms, and averaging one whole flattens the attack of
 * every note - the movement the meter is watched for. Short enough to let
 * transients through, long enough that the reading is still energy and not the
 * peak of a handful of samples. */
#define AUDIO_LEVEL_WINDOW_FRAMES 256U

static const char *TAG = "board";
static uint16_t s_draw_buffer[TFT_WIDTH * LCD_DRAW_LINES];
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_panel_io;
/* Whether the user's flip along the scroll axis is currently on, which turns
 * the scroll's sign over on top of the profile's baseline. */
static bool s_scroll_flipped;
/* The gate axis is the panel's long one: native rows, 480 on a 320x480 glass
 * whichever way it is mounted. */
#define BOARD_SCROLL_ROWS (TFT_WIDTH > TFT_HEIGHT ? TFT_WIDTH : TFT_HEIGHT)
static SemaphoreHandle_t s_lcd_transfer_done;
#if TFT_SHADOW_FRAME
/* The whole picture in the glass's own order and in wire bytes, in PSRAM, for
 * a controller that takes no rectangle and no turn of its own - see
 * display/axs15231b.h. Every draw lands here; board_display_present() sends it. */
static uint16_t *s_frame;
static bool s_frame_flip_x;
static bool s_frame_flip_y;
#endif
static i2s_chan_handle_t s_i2s_tx;
/* The input half of the same controller, when i2s0_din is wired: the FM
 * tuner's sound. Created and deleted with the output. Beside S/PDIF it is
 * I2S1's instead, on the DAC's clock pins - see board_audio_create_channel(). */
static i2s_chan_handle_t s_i2s_rx;
static bool s_capture_wanted;
// Which line the input is made on: the Bluetooth module's, or the tuner's.
static bool s_capture_from_bt;
/* A Bluetooth speaker has the sound (bt_link): the DAC is muted, and S/PDIF
 * gives the bus back to I2S for the module, which follows it as a slave. */
static bool s_dac_muted;
/* The TX channel clocking out. Apart from s_audio_enabled for S/PDIF, which
 * goes on sending silence when a source stops: a stopped line costs a
 * receiver its lock, and the first half second of the next start. */
static bool s_tx_running;
/* A Bluetooth speaker's bus over 48 kHz: brought down 2:1 or 4:1, as for
 * S/PDIF. The module reads the bus itself and brings it to the 44.1 kHz SBC
 * wants, and at 96 kHz that left Bluedroid no time: its packets backed up
 * until the WROOM's heap ran out, and the speaker played solid noise. 1
 * otherwise. Under s_audio_mutex. */
static unsigned s_bus_down = 1U;
/* What of the last block, brought down, the DMA did not take: the filter has
 * had all of it, so it goes out before anything new. Held in
 * s_output_buffer, which the SSM3582's factor leaves alone over 48 kHz. */
static size_t s_bus_pending_at;
static size_t s_bus_pending_length;

static int board_audio_capture_pin(void)
{
    return s_capture_from_bt ? wiring()->bt_din : wiring()->i2s0_din;
}
// The channel's ring as made: I2S_DMA_DESC_NUM, or _DUPLEX with the input.
static uint32_t s_dma_desc_num = I2S_DMA_DESC_NUM;
static bool s_capture_enabled;
/* The input's reads run outside the audio mutex, so a switch of output that
 * makes the channels again under a playing input first holds them off: the
 * reader counts itself in, and the switch waits for the count to fall. A
 * channel deleted under a read hung the board. */
static atomic_bool s_capture_held;
static atomic_uint s_capture_readers;
static SemaphoreHandle_t s_audio_mutex;
static bool s_audio_enabled;
static const uint8_t s_i2s_silence[I2S_DMA_BUFFER_BYTES];
/* Output accounting lives here rather than in each player because this is the
 * one point both the radio and the USB player pass through, and because a
 * silent-but-running fault has to be told apart from a stalled one without
 * either player noticing anything is wrong. Guarded by s_audio_mutex. */
static board_audio_health_t s_audio_health;
static TickType_t s_audio_health_started;
static unsigned int s_audio_health_underruns;
static bool s_audio_gap_reported;
static bool s_audio_mute_reported;
static uint32_t s_audio_zero_carry;
static uint32_t s_audio_sample_rate = AUDIO_DEFAULT_SAMPLE_RATE;
/* Peak since the UI last looked. Written by the player tasks, taken by the UI
 * task, so this uses atomics rather than s_audio_mutex: drawing a bar must
 * never block the audio path, nor be blocked by it. */
static atomic_uint s_audio_level_left = ATOMIC_VAR_INIT(0U);
static atomic_uint s_audio_level_right = ATOMIC_VAR_INIT(0U);
/* Whether a block was measured at all since the last take. A level of zero is
 * a real reading - a silent passage - and the UI has to tell it from having
 * looked between two blocks, which is what most of its passes do. */
static atomic_bool s_audio_level_fresh = ATOMIC_VAR_INIT(false);
/* Volume setting and the scratch the scaled samples go into. Full volume needs
 * neither: the block is handed to I2S untouched, so the common case costs
 * nothing and stays bit-exact. */
static atomic_uint s_audio_volume = ATOMIC_VAR_INIT(AUDIO_VOLUME_MAX_PERCENT);
static uint8_t *s_audio_gain_scratch;
static size_t s_audio_gain_scratch_size;
/* Frames clocked out since output was last enabled, counted only as far as the
 * fade needs. Guarded by s_audio_mutex like the scratch. */
static uint32_t s_audio_fade_frames;
/* The last frame handed to I2S, and the buffer the stop decays it to zero in:
 * a stop that just disables the channel leaves the DAC holding that level.
 * Both guarded by s_audio_mutex, like the fade and the scratch above. Used on
 * a DAC that needs it - see AUDIO_DAC_STOP_DECAY in board_audio_format.h -
 * and on S/PDIF always. */
static int16_t s_audio_last_left;
static int16_t s_audio_last_right;
static uint8_t *s_audio_tail;
#define BOARD_AUDIO_TAIL_BYTES (AUDIO_VOLUME_FADE_FRAMES * AUDIO_VOLUME_FRAME_BYTES)
// Defined with the rest of the audio block below, called from the stop paths above it.
static void board_audio_remember_tail(const void *pcm, size_t pcm_length);
static void board_audio_flush_tail(void);
static esp_err_t board_tx_off(void);
/* The frame the last block ended on, where the SSM3582's raised line starts
 * the next one - see s_output_factor below. The stop's decay ends it on zero. */
static int16_t s_output_previous[2];

static void board_audio_level_note(unsigned int value, atomic_uint *slot)
{
    unsigned int previous = atomic_load_explicit(slot, memory_order_relaxed);
    // Keep the loudest block written since the last take, so a peak falling
    // between two UI polls is still the one reported.
    while (value > previous &&
           !atomic_compare_exchange_weak_explicit(slot, &previous, value,
                                                  memory_order_relaxed,
                                                  memory_order_relaxed)) {
    }
}

/* Tone and loudness, as the settings last said. Written by the UI task and
 * read by whichever task writes audio, so it travels under its own spinlock
 * and is picked up at the next block - the filters themselves belong to the
 * audio side alone (s_audio_mutex). */
static portMUX_TYPE s_tone_lock = portMUX_INITIALIZER_UNLOCKED;
static audio_tone_settings_t s_tone_wanted;
static audio_tone_t s_tone;

/* The balance as the settings last said, and where the last block's two
 * gains ended, for the next to ramp from. */
static atomic_int s_balance_wanted;
static uint16_t s_balance_left_end = AUDIO_VOLUME_UNITY;
static uint16_t s_balance_right_end = AUDIO_VOLUME_UNITY;

void board_audio_set_balance(int balance)
{
    if (balance < -AUDIO_BALANCE_STEPS || balance > AUDIO_BALANCE_STEPS) return;
    atomic_store_explicit(&s_balance_wanted, balance, memory_order_relaxed);
}

void board_audio_set_tone(const audio_tone_settings_t *settings)
{
    if (!audio_tone_settings_valid(settings)) return;
    taskENTER_CRITICAL(&s_tone_lock);
    s_tone_wanted = *settings;
    taskEXIT_CRITICAL(&s_tone_lock);
}

/* Levelling, the same way: the requests and the status cross under their
 * own spinlock, the measurement itself is the audio side's. A begin is a
 * counter rather than a flag, so two in a row are not one. */
static portMUX_TYPE s_level_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_level_enabled_wanted;
static uint32_t s_level_begin_asked;
static uint32_t s_level_begin_done;
static float s_level_begin_db;
static bool s_level_begin_remembered;
static bool s_level_begin_fixed;
/* The listener's nudge, and whether what plays takes one: only a station
 * does, and any begin - a track of a chain, a file - takes it away until the
 * player says otherwise. */
static int8_t s_level_nudge_db;
static bool s_level_nudge_offered;
static audio_level_status_t s_level_status;
static audio_level_t s_level;

void board_audio_set_levelling(bool enabled)
{
    taskENTER_CRITICAL(&s_level_lock);
    s_level_enabled_wanted = enabled;
    taskEXIT_CRITICAL(&s_level_lock);
}

void board_audio_level_begin(float start_db, bool remembered, bool fixed)
{
    taskENTER_CRITICAL(&s_level_lock);
    s_level_begin_db = start_db;
    s_level_begin_remembered = remembered;
    s_level_begin_fixed = fixed;
    s_level_begin_asked++;
    s_level_nudge_db = 0;
    s_level_nudge_offered = false;
    /* Said at once rather than at the next block: a source whose sound goes
     * past this board - Bluetooth in, analogue FM - writes no block, and the
     * page would go on showing the station before it. */
    if (s_level_enabled_wanted) {
        memset(&s_level_status, 0, sizeof(s_level_status));
        s_level_status.phase =
            remembered || fixed ? AUDIO_LEVEL_SETTLED : AUDIO_LEVEL_MEASURING;
        s_level_status.gain_db = start_db;
        s_level_status.wanted_db = start_db;
        s_level_status.fixed = fixed;
    }
    s_level_status.nudge_db = 0;
    taskEXIT_CRITICAL(&s_level_lock);
}

void board_audio_level_offer_nudge(bool offered, int nudge_db)
{
    if (!offered) nudge_db = 0;
    if (nudge_db > AUDIO_LEVEL_NUDGE_LIMIT_DB) nudge_db = AUDIO_LEVEL_NUDGE_LIMIT_DB;
    if (nudge_db < -AUDIO_LEVEL_NUDGE_LIMIT_DB) nudge_db = -AUDIO_LEVEL_NUDGE_LIMIT_DB;
    taskENTER_CRITICAL(&s_level_lock);
    s_level_nudge_db = (int8_t)nudge_db;
    s_level_nudge_offered = offered;
    s_level_status.nudge_db = (int8_t)nudge_db;
    taskEXIT_CRITICAL(&s_level_lock);
}

bool board_audio_level_nudge(int *nudge_db)
{
    taskENTER_CRITICAL(&s_level_lock);
    const bool offered = s_level_nudge_offered;
    const int db = s_level_nudge_db;
    taskEXIT_CRITICAL(&s_level_lock);
    if (nudge_db != NULL) *nudge_db = db;
    return offered;
}

void board_audio_level_status(audio_level_status_t *status)
{
    if (status == NULL) return;
    taskENTER_CRITICAL(&s_level_lock);
    *status = s_level_status;
    taskEXIT_CRITICAL(&s_level_lock);
}

/* Takes what the player asked for since the last block, measures this one,
 * and returns the volume's multiplier with the correction in it. */
static uint16_t board_audio_levelled_gain(const void *pcm, uint32_t frames, uint16_t gain)
{
    taskENTER_CRITICAL(&s_level_lock);
    const bool enabled = s_level_enabled_wanted;
    const bool begin = s_level_begin_asked != s_level_begin_done;
    s_level_begin_done = s_level_begin_asked;
    const float begin_db = s_level_begin_db;
    const bool remembered = s_level_begin_remembered;
    const bool fixed = s_level_begin_fixed;
    const int nudge_db = s_level_nudge_db;
    taskEXIT_CRITICAL(&s_level_lock);
    /* Switched on mid-station, it starts from what the player last said about
     * this one - the remembered level - rather than as a stranger. */
    const bool switched_on = enabled && !s_level.enabled;
    audio_level_set_enabled(&s_level, enabled);
    if (begin || switched_on) audio_level_begin(&s_level, begin_db, remembered, fixed);
    audio_level_set_nudge(&s_level, nudge_db);
    audio_level_measure(&s_level, s_audio_sample_rate, (const int16_t *)pcm, frames);
    const uint16_t levelled = audio_level_apply(&s_level, gain);
    audio_level_status_t status;
    audio_level_status(&s_level, &status);
    taskENTER_CRITICAL(&s_level_lock);
    s_level_status = status;
    taskEXIT_CRITICAL(&s_level_lock);
    return levelled;
}

/* Armed by the player, begun by the next stream start. An arm no stream
 * follows lapses - a station that never connected, an FM preset that starts
 * nothing - rather than turning up on some track minutes later. Long enough
 * for a Yandex wave, which is three TLS handshakes before its first block. */
#define BOARD_SWELL_ARM_TICKS pdMS_TO_TICKS(30000)
static atomic_bool s_swell_enabled = ATOMIC_VAR_INIT(true);
/* The tick it was armed at, made odd so that 0 is "not armed". */
static atomic_uint s_swell_armed_at = ATOMIC_VAR_INIT(0U);
/* Frames of the swell in this stream, and how many have gone. Guarded by
 * s_audio_mutex, like the fade. */
static uint32_t s_swell_frames;
static uint32_t s_swell_done;

void board_audio_set_swell(bool enabled)
{
    atomic_store_explicit(&s_swell_enabled, enabled, memory_order_relaxed);
}

void board_audio_swell_arm(void)
{
    if (!atomic_load_explicit(&s_swell_enabled, memory_order_relaxed)) return;
    atomic_store_explicit(&s_swell_armed_at, (unsigned)xTaskGetTickCount() | 1U,
                          memory_order_relaxed);
}

static void board_audio_swell_begin(void)
{
    const unsigned armed = atomic_exchange_explicit(&s_swell_armed_at, 0U, memory_order_relaxed);
    s_swell_done = 0U;
    s_swell_frames = 0U;
    if (armed == 0U || !atomic_load_explicit(&s_swell_enabled, memory_order_relaxed)) return;
    if ((TickType_t)(xTaskGetTickCount() - (TickType_t)armed) > BOARD_SWELL_ARM_TICKS) return;
    s_swell_frames = (uint32_t)(((uint64_t)s_audio_sample_rate * AUDIO_VOLUME_SWELL_MS) / 1000U);
}

void board_audio_set_volume(uint8_t percent)
{
    if (percent > AUDIO_VOLUME_MAX_PERCENT) percent = AUDIO_VOLUME_MAX_PERCENT;
    atomic_store_explicit(&s_audio_volume, percent, memory_order_relaxed);
}

uint8_t board_audio_volume(void)
{
    return (uint8_t)atomic_load_explicit(&s_audio_volume, memory_order_relaxed);
}

/* The spectrum's samples: a ring of the last few, written by the audio path
 * and copied out by the screen. The ring is made by the first take, in PSRAM
 * where there is some - the internal RAM has none to spare - and fed only
 * while takes keep coming. */
#define BOARD_SPECTRUM_IDLE_TICKS pdMS_TO_TICKS(1000)
static portMUX_TYPE s_spectrum_lock = portMUX_INITIALIZER_UNLOCKED;
static int16_t *s_spectrum_ring;
static size_t s_spectrum_head;
static bool s_spectrum_fresh;
static atomic_uint s_spectrum_taken_at = ATOMIC_VAR_INIT(0U);

static void board_audio_spectrum_feed(const int16_t *pcm, uint32_t frames)
{
    if (s_spectrum_ring == NULL) return;
    const TickType_t taken = (TickType_t)atomic_load_explicit(&s_spectrum_taken_at,
                                                              memory_order_relaxed);
    if ((TickType_t)(xTaskGetTickCount() - taken) > BOARD_SPECTRUM_IDLE_TICKS) return;
    // Only the block's tail can survive in the ring.
    if (frames > AUDIO_SPECTRUM_SAMPLES) {
        pcm += 2U * (frames - AUDIO_SPECTRUM_SAMPLES);
        frames = AUDIO_SPECTRUM_SAMPLES;
    }
    taskENTER_CRITICAL(&s_spectrum_lock);
    size_t head = s_spectrum_head;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        s_spectrum_ring[head] = (int16_t)(((int32_t)pcm[2U * frame] + pcm[2U * frame + 1U]) / 2);
        head = (head + 1U) % AUDIO_SPECTRUM_SAMPLES;
    }
    s_spectrum_head = head;
    s_spectrum_fresh = true;
    taskEXIT_CRITICAL(&s_spectrum_lock);
}

bool board_audio_spectrum_take(int16_t *samples, uint32_t *rate)
{
    if (samples == NULL) return false;
    atomic_store_explicit(&s_spectrum_taken_at, (unsigned)xTaskGetTickCount(),
                          memory_order_relaxed);
    if (s_spectrum_ring == NULL) {
        const size_t bytes = AUDIO_SPECTRUM_SAMPLES * sizeof(int16_t);
        int16_t *ring = heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (ring == NULL) ring = heap_caps_calloc(1, bytes, MALLOC_CAP_8BIT);
        if (ring == NULL) return false;
        taskENTER_CRITICAL(&s_spectrum_lock);
        s_spectrum_ring = ring;
        taskEXIT_CRITICAL(&s_spectrum_lock);
        return false;
    }
    taskENTER_CRITICAL(&s_spectrum_lock);
    const bool fresh = s_spectrum_fresh;
    s_spectrum_fresh = false;
    if (fresh) {
        const size_t head = s_spectrum_head;
        const size_t tail = AUDIO_SPECTRUM_SAMPLES - head;
        memcpy(samples, s_spectrum_ring + head, tail * sizeof(int16_t));
        memcpy(samples + tail, s_spectrum_ring, head * sizeof(int16_t));
    }
    taskEXIT_CRITICAL(&s_spectrum_lock);
    if (rate != NULL) *rate = s_audio_sample_rate;
    return fresh;
}

void board_audio_level_put(uint16_t left, uint16_t right)
{
    board_audio_level_note(left, &s_audio_level_left);
    board_audio_level_note(right, &s_audio_level_right);
    atomic_store_explicit(&s_audio_level_fresh, true, memory_order_relaxed);
}

bool board_audio_level_take(uint16_t *left, uint16_t *right)
{
    /* Cleared before the levels are read, so a block landing in between is
     * reported by this call rather than being dropped with its flag. */
    const bool fresh = atomic_exchange_explicit(&s_audio_level_fresh, false,
                                                memory_order_relaxed);
    if (left != NULL) {
        *left = (uint16_t)atomic_exchange_explicit(&s_audio_level_left, 0U,
                                                   memory_order_relaxed);
    }
    if (right != NULL) {
        *right = (uint16_t)atomic_exchange_explicit(&s_audio_level_right, 0U,
                                                    memory_order_relaxed);
    }
    return fresh;
}

typedef struct {
    TaskHandle_t caller;
    uint32_t transitions[3];
    bool saw_low[3];
    bool saw_high[3];
} board_audio_probe_t;

static void board_audio_probe_task(void *arg)
{
    board_audio_probe_t *probe = arg;
    const gpio_num_t pins[] = {
        wired(wiring()->i2s0_dout),
        wired(wiring()->i2s0_bclk),
        wired(wiring()->i2s0_lrck),
    };
    int previous[3];

    for (size_t index = 0; index < 3U; ++index) {
        previous[index] = gpio_get_level(pins[index]);
    }
    const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(500);
    while ((int32_t)(deadline - xTaskGetTickCount()) > 0) {
        for (size_t index = 0; index < 3U; ++index) {
            const int level = gpio_get_level(pins[index]);
            probe->saw_low[index] |= level == 0;
            probe->saw_high[index] |= level != 0;
            if (level != previous[index]) {
                probe->transitions[index]++;
                previous[index] = level;
            }
        }
    }
    xTaskNotifyGive(probe->caller);
    vTaskDelete(NULL);
}

static bool IRAM_ATTR board_lcd_color_transfer_done(esp_lcd_panel_io_handle_t panel_io,
                                                     esp_lcd_panel_io_event_data_t *edata,
                                                     void *user_ctx)
{
    (void)panel_io;
    (void)edata;
    BaseType_t higher_priority_task_woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)user_ctx, &higher_priority_task_woken);
    return higher_priority_task_woken == pdTRUE;
}

esp_err_t board_backlight_set(uint8_t percent)
{
    if (percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint32_t duty = (BACKLIGHT_MAX_DUTY * percent) / 100U;
    ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty), TAG,
                        "set backlight duty failed");
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static esp_err_t board_backlight_init(void)
{
    const ledc_timer_config_t timer_config = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = BACKLIGHT_DUTY_RES,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = BACKLIGHT_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel_config = {
        .gpio_num = wiring()->tft_backlight,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };

    /* Held low through the last deep sleep (see board_deep_sleep), and the
     * hold survives the wake: lifted first, or the PWM would never reach the
     * pad and the panel would stay dark. */
    if (wiring()->tft_backlight >= 0) (void)gpio_hold_dis(wiring()->tft_backlight);
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer_config), TAG, "configure PWM timer failed");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel_config), TAG, "configure PWM channel failed");
    return board_backlight_set(0);
}

static atomic_uint s_audio_underruns = ATOMIC_VAR_INIT(0U);

static IRAM_ATTR bool board_audio_on_send_q_ovf(i2s_chan_handle_t handle,
                                                i2s_event_data_t *event, void *context)
{
    (void)handle;
    (void)event;
    (void)context;
    atomic_fetch_add_explicit(&s_audio_underruns, 1U, memory_order_relaxed);
    return false;
}

unsigned int board_audio_underrun_count(void)
{
    return atomic_load_explicit(&s_audio_underruns, memory_order_relaxed);
}

/* Call under s_audio_mutex whenever output is (re)started. A window that
 * straddles a stopped period measures real time against bytes that were never
 * meant to flow, and reads as a fault that is not there. */
static void board_audio_health_rearm(void)
{
    board_audio_health_reset(&s_audio_health);
    s_audio_health_started = xTaskGetTickCount();
    s_audio_health_underruns = board_audio_underrun_count();
    s_audio_gap_reported = false;
    s_audio_mute_reported = false;
    /* Not the zero-run carry: a run in flight belongs to the audio, not to the
     * reporting window, and resetting it here would hide exactly the run that
     * straddles a window boundary. */
}

/* The ADC's clock pin when the clock is not running: driven low, not loose - a
 * floating pin picks up whatever is near it, and an LED or a chip on it shows
 * as much. */
static void board_adc_clock_park(void)
{
    if (!board_has_adc()) return;
    const gpio_num_t mclk = wired(wiring()->i2s0_mclk);
    (void)gpio_reset_pin(mclk);
    (void)gpio_set_direction(mclk, GPIO_MODE_OUTPUT);
    (void)gpio_set_level(mclk, 0);
}

/* The channel on its own, apart from the mutex: it is created at boot and
 * again every time the bus comes back from the Bluetooth module, which owns
 * the same three pins while a phone plays through it. */
/* S/PDIF instead of the DAC, on its own pin (spdif_out), when the settings
 * ask for it - see board_audio_spdif_chosen() for when the DAC keeps it. */
static bool s_spdif_wanted;
/* The DMA's buffers are encoded in its own interrupt, as each one comes back
 * to be refilled, from PCM waiting in PSRAM. An encoded frame is four times a
 * PCM one: written ahead through i2s_channel_write, 35 ms of ring ran dry
 * several times every ten seconds, and 70 ms of it - 48 KB of internal RAM -
 * left too little for TLS and the web server's sends. Here the depth is the
 * PCM ring and costs no internal RAM; the four buffers, the 16 KB the DAC's
 * ring has, only cover the interrupt's latency. */
#define I2S_DMA_DESC_NUM_SPDIF 4U
/* A DMA buffer holds at most 4092 bytes, so the driver cuts 512 of these
 * 8-byte frames to 511 - and the half audio frame left over at the end of
 * every buffer went out stale, an extra subframe each time. 44.1 kHz played
 * through it; at 96 kHz, one every 2.7 ms, the box only crackled. 510 is a
 * whole number of audio frames. */
#define I2S_DMA_FRAME_NUM_SPDIF 510U
#define SPDIF_BUFFER_FRAMES (I2S_DMA_FRAME_NUM_SPDIF / 2U)
/* The ring is kept 93 ms deep at any rate, the depth the DAC's own ring has
 * at 44.1 kHz: 4096 frames was all of one of the file player's blocks, and at
 * 96 kHz the 43 ms it left to read and decode the next one was sometimes not
 * enough. A power of two, which holds 93 ms of the most that goes out, 48 kHz
 * - the ring is filled after audio_decimate brings a higher rate down. */
#define SPDIF_RING_FRAMES 8192U
#define SPDIF_RING_MS 93U
static size_t s_spdif_depth = SPDIF_RING_FRAMES / 2U;
// The rate on the line, and how far the stream's is brought down to it.
static uint32_t s_spdif_rate = AUDIO_DEFAULT_SAMPLE_RATE;
static unsigned s_spdif_factor = 1U;
/* The decimator, S/PDIF's or a Bluetooth speaker's - see s_bus_down; never
 * both at once, since a speaker takes the bus from S/PDIF. */
static audio_decimate_t *s_spdif_decimate;
static audio_spdif_encoder_t s_spdif;
static int16_t *s_spdif_ring;
// Frames written and frames played, free-running: the writer moves only the
// head, the interrupt only the tail.
static atomic_uint s_spdif_head = ATOMIC_VAR_INIT(0U);
static atomic_uint s_spdif_tail = ATOMIC_VAR_INIT(0U);
static SemaphoreHandle_t s_spdif_room;

static IRAM_ATTR bool board_spdif_on_sent(i2s_chan_handle_t handle, i2s_event_data_t *event,
                                          void *context)
{
    (void)handle;
    (void)context;
    uint32_t *words = (uint32_t *)event->dma_buf;
    const size_t frames = event->size / (AUDIO_SPDIF_WORDS_PER_FRAME * 4U);
    const unsigned int tail = atomic_load_explicit(&s_spdif_tail, memory_order_relaxed);
    const unsigned int head = atomic_load_explicit(&s_spdif_head, memory_order_acquire);
    const size_t ready = head - tail;
    const size_t take = ready < frames ? ready : frames;
    for (size_t done = 0U; done < take;) {
        const size_t at = (tail + done) & (SPDIF_RING_FRAMES - 1U);
        size_t run = SPDIF_RING_FRAMES - at;
        if (run > take - done) run = take - done;
        audio_spdif_encode_s16(&s_spdif, &s_spdif_ring[2U * at], run,
                               &words[AUDIO_SPDIF_WORDS_PER_FRAME * done]);
        done += run;
    }
    if (take < frames) {
        audio_spdif_encode_s16(&s_spdif, NULL, frames - take,
                               &words[AUDIO_SPDIF_WORDS_PER_FRAME * take]);
        /* Not before the first block has been written - that wait is the
         * start - and not once the output is stopped: the line goes on with
         * silence then, so the receiver keeps its lock for the next start. */
        if (head != 0U && s_audio_enabled) {
            atomic_fetch_add_explicit(&s_audio_underruns, 1U, memory_order_relaxed);
        }
    }
    atomic_store_explicit(&s_spdif_tail, tail + (unsigned int)take, memory_order_release);
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_spdif_room, &woken);
    return woken == pdTRUE;
}

// Only while the channel is stopped - the interrupt is the ring's reader.
static void board_spdif_reset(void)
{
    audio_decimate_init(s_spdif_decimate, s_spdif_factor);
    size_t depth = (size_t)s_spdif_rate * SPDIF_RING_MS / 1000U;
    if (depth > SPDIF_RING_FRAMES) depth = SPDIF_RING_FRAMES;
    if (depth < 2U * SPDIF_BUFFER_FRAMES) depth = 2U * SPDIF_BUFFER_FRAMES;
    s_spdif_depth = depth;
    atomic_store_explicit(&s_spdif_head, 0U, memory_order_relaxed);
    atomic_store_explicit(&s_spdif_tail, 0U, memory_order_relaxed);
}

/* Silence ahead of an input's first block. An input's frames come a DMA
 * buffer at a time, 512 together, while the interrupt takes 255 each time:
 * at one rate, but from an empty ring the two met short now and then, a gap
 * of silence each time - 1 to 4 every ten seconds. The DAC's ring starts full
 * of silence and never had them. The clocks are locked, so the cushion stays
 * as deep as it was put in. Under s_audio_mutex, the head being the writer's. */
#define SPDIF_INPUT_CUSHION_FRAMES (2U * I2S_DMA_FRAME_NUM)
static void board_spdif_cushion(void)
{
    const unsigned int head = atomic_load_explicit(&s_spdif_head, memory_order_relaxed);
    for (size_t done = 0U; done < SPDIF_INPUT_CUSHION_FRAMES;) {
        const size_t at = (head + done) & (SPDIF_RING_FRAMES - 1U);
        size_t run = SPDIF_RING_FRAMES - at;
        if (run > SPDIF_INPUT_CUSHION_FRAMES - done) run = SPDIF_INPUT_CUSHION_FRAMES - done;
        memset(&s_spdif_ring[2U * at], 0, run * 4U);
        done += run;
    }
    atomic_store_explicit(&s_spdif_head, head + SPDIF_INPUT_CUSHION_FRAMES,
                          memory_order_release);
}

/* As i2s_channel_write: as much as fits by `wait`, and a timeout with the
 * rest counted in `written` when it did not all fit. */
static esp_err_t board_spdif_write(const void *pcm, size_t length, size_t *written,
                                   TickType_t wait)
{
    const int16_t *samples = (const int16_t *)pcm;
    const size_t frames = length / 4U;
    const TickType_t started = xTaskGetTickCount();
    size_t done = 0U;
    for (;;) {
        const unsigned int head = atomic_load_explicit(&s_spdif_head, memory_order_relaxed);
        const unsigned int tail = atomic_load_explicit(&s_spdif_tail, memory_order_acquire);
        const size_t queued = head - tail;
        size_t room = queued < s_spdif_depth ? s_spdif_depth - queued : 0U;
        // Up to the ring's end, so the decimator writes into it in one run.
        const size_t at = head & (SPDIF_RING_FRAMES - 1U);
        if (room > SPDIF_RING_FRAMES - at) room = SPDIF_RING_FRAMES - at;
        /* Only what the room takes once brought down, so the filter never
         * runs ahead of what was accepted - a short write leaves it exactly
         * where the rest of the block is to start. */
        size_t take = room * s_spdif_factor;
        if (take > frames - done) take = frames - done;
        const size_t made = audio_decimate_s16(s_spdif_decimate, &samples[2U * done], take,
                                               &s_spdif_ring[2U * at]);
        atomic_store_explicit(&s_spdif_head, head + (unsigned int)made, memory_order_release);
        done += take;
        if (done == frames) break;
        if (take > 0U) continue;
        const TickType_t elapsed = xTaskGetTickCount() - started;
        if (elapsed >= wait || xSemaphoreTake(s_spdif_room, wait - elapsed) != pdTRUE) {
            *written = done * 4U;
            return ESP_ERR_TIMEOUT;
        }
    }
    *written = length;
    return ESP_OK;
}

/* The line's rate for a stream's: the receiver's lock is what limits it,
 * see audio_decimate.h. Only while the channel is stopped. */
static void board_spdif_set_rate(uint32_t sample_rate)
{
    s_spdif_factor = audio_decimate_factor(sample_rate);
    s_spdif_rate = sample_rate / s_spdif_factor;
    audio_spdif_init(&s_spdif, s_spdif_rate);
    board_spdif_reset();
    if (s_spdif_factor > 1U) {
        ESP_LOGI(TAG, "S/PDIF: %lu Hz goes out at %lu Hz", (unsigned long)sample_rate,
                 (unsigned long)s_spdif_rate);
    }
}

// The ring the channel starts from, encoded silence instead of raw zeros.
static esp_err_t board_spdif_preload(void)
{
    board_spdif_reset();
    enum { FRAMES = SPDIF_BUFFER_FRAMES, BYTES = FRAMES * AUDIO_SPDIF_WORDS_PER_FRAME * 4U };
    uint32_t *words = heap_caps_malloc(BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (words == NULL) words = heap_caps_malloc(BYTES, MALLOC_CAP_8BIT);
    if (words == NULL) return ESP_ERR_NO_MEM;
    esp_err_t result = ESP_OK;
    for (size_t descriptor = 0; descriptor < s_dma_desc_num && result == ESP_OK; ++descriptor) {
        audio_spdif_encode_s16(&s_spdif, NULL, FRAMES, words);
        size_t loaded = 0U;
        result = i2s_channel_preload_data(s_i2s_tx, words, BYTES, &loaded);
        if (loaded != BYTES) break;
    }
    free(words);
    if (result != ESP_OK) ESP_LOGE(TAG, "preload S/PDIF silence failed: %s", esp_err_to_name(result));
    return result;
}

/* Whether the channel about to be made is the S/PDIF one. The DAC keeps the
 * bus while the input is made - the tuner's or the module's samples come in
 * on this controller's clocks - and while a Bluetooth speaker has the sound,
 * since the module takes it off the I2S lines. */
/* Internal RAM first, unlike every other buffer here: the filter reads its
 * line some seventy times an output frame, and from PSRAM 96 kHz came out at
 * 88% of real time. NULL with no memory anywhere. */
static audio_decimate_t *board_audio_decimator(void)
{
    if (s_spdif_decimate == NULL) {
        s_spdif_decimate = heap_caps_malloc(sizeof(*s_spdif_decimate),
                                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (s_spdif_decimate == NULL) {
        s_spdif_decimate = heap_caps_malloc(sizeof(*s_spdif_decimate),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return s_spdif_decimate;
}

static bool board_audio_spdif_chosen(void)
{
    /* Without a DAC the setting has nothing to choose between. A Bluetooth
     * speaker still takes the bus: the module reads the DAC's data line,
     * whether or not a DAC is on it. */
    return (s_spdif_wanted || !board_has_dac()) && wiring()->spdif_out >= 0 && !s_dac_muted;
}

/* The input's clock beside S/PDIF. Its master clock is made the same as the
 * output's - 256 x twice the rate - so both controllers divide one source by
 * the same fraction and run at exactly the same rate: two dividers of their
 * own would drift apart, and the ring between them would one day run dry or
 * over. Every input here is 48 kHz or under, which goes out undecimated. An
 * ADC gets that 512 x Fs on its MCLK, which the PCM1808 takes up to 48 kHz. */
static i2s_std_clk_config_t board_audio_input_clock(uint32_t sample_rate)
{
    i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
    if (s_spdif_on) clock.mclk_multiple = I2S_MCLK_MULTIPLE_512;
    return clock;
}

/* An output's pin it is not using, driven low: a DAC with a clock line left
 * floating can take noise for a clock, and a receiver on a floating S/PDIF
 * line hunts. A deleted channel leaves its pads routed to the peripheral, so
 * this follows every channel made. */
static void board_audio_park_pin(int8_t pin)
{
    if (pin < 0) return;
    (void)gpio_reset_pin((gpio_num_t)pin);
    (void)gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
    (void)gpio_set_level((gpio_num_t)pin, 0);
}

static esp_err_t board_audio_create_channel(uint32_t sample_rate)
{
    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel_config.dma_frame_num = I2S_DMA_FRAME_NUM;
    /* Full duplex while the input is in use: one controller, one pair of
     * clocks for both directions, which is what makes the tuner's samples
     * arrive at the rate the DAC takes them. Only then - see
     * board_audio_rebuild_channel(). */
    const bool capture = s_capture_wanted && board_audio_capture_pin() >= 0;
    s_dma_desc_num = capture ? I2S_DMA_DESC_NUM_DUPLEX : I2S_DMA_DESC_NUM;
    s_spdif_on = board_audio_spdif_chosen();
    // Made at the stream's rate; board_audio_set_sample_rate() brings it down.
    s_bus_down = 1U;
    s_bus_pending_length = 0U;
    if (s_spdif_on) {
        s_dma_desc_num = I2S_DMA_DESC_NUM_SPDIF;
        channel_config.dma_frame_num = I2S_DMA_FRAME_NUM_SPDIF;
    }
    channel_config.dma_desc_num = s_dma_desc_num;
    // The interrupt refills every buffer itself, and a clear would undo it.
    channel_config.auto_clear_after_cb = I2S_AUTO_CLEAR_AFTER_CB != 0 && !s_spdif_on;
    if (s_spdif_on) (void)board_audio_decimator();
    if (s_spdif_on && s_spdif_ring == NULL) {
        s_spdif_ring = heap_caps_malloc(SPDIF_RING_FRAMES * 4U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_spdif_ring == NULL) {
            s_spdif_ring = heap_caps_malloc(SPDIF_RING_FRAMES * 4U,
                                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        if (s_spdif_room == NULL) s_spdif_room = xSemaphoreCreateBinary();
    }
    // Short of any of it the DAC plays, which beats no sound at all.
    if (s_spdif_on &&
        (s_spdif_decimate == NULL || s_spdif_ring == NULL || s_spdif_room == NULL)) {
        ESP_LOGE(TAG, "no memory for S/PDIF; the DAC plays instead");
        s_spdif_on = false;
        s_dma_desc_num = I2S_DMA_DESC_NUM;
        channel_config.dma_desc_num = s_dma_desc_num;
        channel_config.dma_frame_num = I2S_DMA_FRAME_NUM;
        channel_config.auto_clear_after_cb = I2S_AUTO_CLEAR_AFTER_CB != 0;
    }
    /* S/PDIF's clocks are twice the rate and wider than any input's, so the
     * input moves to the other controller, which clocks the tuner or the
     * module on the DAC's pins, idle while S/PDIF plays. */
    const bool split = capture && s_spdif_on;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&channel_config, &s_i2s_tx,
                                        capture && !split ? &s_i2s_rx : NULL),
                        TAG, "create I2S channels failed");
    if (split) {
        i2s_chan_config_t input_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
        input_config.dma_desc_num = I2S_DMA_DESC_NUM_DUPLEX;
        input_config.dma_frame_num = I2S_DMA_FRAME_NUM;
        ESP_RETURN_ON_ERROR(i2s_new_channel(&input_config, NULL, &s_i2s_rx), TAG,
                            "create I2S1 input failed");
    }
    s_capture_enabled = false;
    if (!capture) board_adc_clock_park();

    /* A TX "send queue overflow" means the DMA ran out of filled descriptors
     * and replayed/zeroed a buffer - i.e. an audible dropout. Nothing else in
     * the system notices this, so count it here and let callers poll. */
    i2s_event_callbacks_t audio_callbacks = {
        .on_send_q_ovf = board_audio_on_send_q_ovf,
    };
    /* Nobody reads the driver's queue of free buffers then, so it is always
     * full; the interrupt counts the gaps itself. */
    if (s_spdif_on) {
        audio_callbacks.on_send_q_ovf = NULL;
        audio_callbacks.on_sent = board_spdif_on_sent;
    }
    ESP_RETURN_ON_ERROR(i2s_channel_register_event_callback(s_i2s_tx, &audio_callbacks, NULL),
                        TAG, "register I2S TX callbacks failed");

    i2s_std_config_t std_config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        /* The DACs here take the Philips I2S timing: audio data is delayed
         * by one BCLK after the LRCK edge. MSB/left-justified timing shifts
         * every sample by one bit and is not the interface selected on this
         * board - a UDA1334A module strapped for it plays noise. */
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                         I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            /* The master clock only while the input is made - that is, while an
             * FM station plays - and only with an ADC to feed it: a 256 x fs
             * clock on a wire beside the antenna's board is not something to
             * leave running under every other source. */
            /* The ES8311 is the other way round: no clock of its own, so it
             * has the master clock whenever it has a sound. */
            .mclk = (capture && !s_capture_from_bt && board_has_adc()) || board_dac_is_es8311()
                        ? wired(wiring()->i2s0_mclk)
                        : I2S_GPIO_UNUSED,
            .bclk = wired(wiring()->i2s0_bclk),
            .ws = wired(wiring()->i2s0_lrck),
            .dout = wired(wiring()->i2s0_dout),
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    /* The PCM5102 and the UDA1334A take a 32 x Fs BCLK with 16-bit stereo I2S.
     * Keeping the slot equal to the decoded sample width avoids padding and
     * halves the BCLK edge rate compared with 32-bit slots. An ADC is the
     * exception: it sends a 24-bit word per channel and is a slave of the BCLK,
     * and half a frame of 16 clocks has no room for it - a PCM1808 wants
     * 64 x Fs. The data stays 16 bits wide, left-aligned in the slot, so the
     * DAC and the samples read back are as they were; only the clock is twice
     * as fast, and only while the input is made. */
    /* The SSM3582 takes no 32 x Fs clock at any rate (its datasheet, table 13),
     * so its slots are always the wide ones. So are an ES9038Q2M board's: it
     * runs off its own crystal and expects a 32-bit word, and in 16-bit slots
     * a forum user's board rasped (2026-11-26). */
    /* And the Bluetooth module, which follows this bus as a slave: in 16-bit
     * slots its sound hissed, worse with the treble up, on a forum user's
     * PCM5102, while the SSM3582's 32-bit slots played it clean - through a
     * PCM5102 too (2026-11-10). bt_link tells the module the same width. */
    const bool through_adc = capture && !s_capture_from_bt && board_has_adc();
    const bool wide_slots = through_adc || (capture && s_capture_from_bt) ||
                            board_dac_is_ssm3582() || board_dac_is_es9038q2m();
    std_config.slot_cfg.slot_bit_width =
        wide_slots ? I2S_SLOT_BIT_WIDTH_32BIT : (i2s_slot_bit_width_t)I2S_SLOT_BIT_WIDTH;
    /* The word-select's width follows the slot: left at the 16 bits of the data
     * it was made for, LRCK is high for 16 of 64 BCLKs instead of 32, and the
     * ADC's right channel gets a window too short for its word. */
    if (wide_slots) std_config.slot_cfg.ws_width = 32;
    i2s_std_config_t input_config = std_config;
    if (s_spdif_on) {
        /* Two 32-bit words a subframe, at twice the rate: 128 bits a frame,
         * one per biphase cell. MSB timing, so the cells are not a bit late
         * against the word clock - nothing reads that clock, and it and the
         * bit clock stay inside the chip: only the data line is wired. */
        board_spdif_set_rate(sample_rate);
        std_config.clk_cfg = (i2s_std_clk_config_t)I2S_STD_CLK_DEFAULT_CONFIG(2U * s_spdif_rate);
        std_config.slot_cfg = (i2s_std_slot_config_t)I2S_STD_MSB_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
        std_config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        std_config.gpio_cfg.bclk = I2S_GPIO_UNUSED;
        std_config.gpio_cfg.ws = I2S_GPIO_UNUSED;
        std_config.gpio_cfg.dout = wired(wiring()->spdif_out);
    }
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_i2s_tx, &std_config), TAG,
                        "configure I2S TX failed");
    if (capture) {
        /* The same format both ways - the tuner is set to send what the DAC
         * is sent: Philips, 16-bit stereo - with the data line the other way. */
        input_config.clk_cfg = board_audio_input_clock(sample_rate);
        input_config.gpio_cfg.dout = I2S_GPIO_UNUSED;
        input_config.gpio_cfg.din = wired(board_audio_capture_pin());
        ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_i2s_rx, &input_config), TAG,
                            "configure I2S RX failed");
        /* At the pad's default 20 mA the ADC's 11.3 MHz clock, square and on
         * a flying wire, choked the Wi-Fi beside it: while FM played, sends
         * stalled with EAGAIN, a status request took up to 5 s and a cover
         * 14 s, against 13 ms paused. At the weakest drive the PCM1808 still
         * reads it, and the web answers as fast as with FM paused. */
        if (through_adc) {
            (void)gpio_set_drive_capability(wired(wiring()->i2s0_mclk), GPIO_DRIVE_CAP_0);
        }
        ESP_LOGI(TAG, "I2S input on GPIO %d, for the %s%s%s", board_audio_capture_pin(),
                 s_capture_from_bt ? "Bluetooth module" : "FM tuner",
                 through_adc ? ", through the ADC (master clock out, BCLK=64xFs)" : "",
                 split ? ", on I2S1 beside S/PDIF" : "");
    }
    s_tx_running = false;
    if (s_spdif_on) {
        if (!split) {
            board_audio_park_pin(wiring()->i2s0_bclk);
            board_audio_park_pin(wiring()->i2s0_lrck);
        }
        board_audio_park_pin(wiring()->i2s0_dout);
        ESP_LOGI(TAG, "S/PDIF out on GPIO %d: %lu Hz, DMA=%ux%u frames", wiring()->spdif_out,
                 (unsigned long)s_spdif_rate, (unsigned)s_dma_desc_num,
                 (unsigned)I2S_DMA_FRAME_NUM_SPDIF);
        s_audio_enabled = false;
        return ESP_OK;
    }
    board_audio_park_pin(wiring()->spdif_out);
    /* A board without a DAC may have no bus wired at all, and the channel
     * then clocks nothing - only S/PDIF short of memory comes here. */
    if (wiring()->i2s0_dout >= 0 && wiring()->i2s0_bclk >= 0 && wiring()->i2s0_lrck >= 0) {
        ESP_RETURN_ON_ERROR(gpio_input_enable(wired(wiring()->i2s0_dout)), TAG,
                            "enable I2S DOUT pad observation failed");
        ESP_RETURN_ON_ERROR(gpio_input_enable(wired(wiring()->i2s0_bclk)), TAG,
                            "enable I2S BCLK pad observation failed");
        ESP_RETURN_ON_ERROR(gpio_input_enable(wired(wiring()->i2s0_lrck)), TAG,
                            "enable I2S LRCK pad observation failed");
    }
    const unsigned slot_bits = wide_slots ? 32U : (unsigned)I2S_SLOT_BIT_WIDTH;
    ESP_LOGI(TAG,
             "%s I2S: Philips, 16-bit %s in %u-bit slots, BCLK=%uxFs, "
             "DMA=%ux%u frames (%lu ms)",
             board_dac_name(), board_dac_mono() ? "stereo mixed to mono" : "stereo", slot_bits,
             slot_bits * AUDIO_CHANNEL_COUNT,
             (unsigned)s_dma_desc_num, I2S_DMA_FRAME_NUM,
             (unsigned long)((s_dma_desc_num * I2S_DMA_FRAME_NUM * 1000U) /
                             AUDIO_DEFAULT_SAMPLE_RATE));
    /* Keep TX in READY state. It is preloaded and enabled only when an audio
     * source starts, so the DAC never starts from empty DMA descriptors. */
    s_audio_enabled = false;
    return ESP_OK;
}

/* What the amplifier is being told right now, and the two things besides
 * s_audio_enabled that decide it - see board_amplifier_should_play(). */
static bool s_amp_playing;
static bool s_bus_released;
static bool s_source_paused;

/* Writes the pin, or does nothing at all on a board with no such pin. Every
 * caller is one of the three inputs changing, so this is where the rule is
 * applied rather than at each site. */
static void board_amp_drive(bool play)
{
    /* The SSM3582 is its own amplifier, and its power-down is the mute: the
     * same three inputs decide it, and the callers already order it before
     * the clock stops and after it starts, as the datasheet wants. */
    if (board_dac_is_ssm3582()) board_ssm3582_set_powered(play);
    const int8_t pin = wiring()->amp_enable;
    if (pin < 0) {
        s_amp_playing = play;
        return;
    }
    if (play == s_amp_playing) return;
    s_amp_playing = play;
    const int on = wiring()->amp_on_level;
    (void)gpio_set_level(pin, play ? on : !on);
    ESP_LOGI(TAG, "amplifier %s", play ? "unmuted" : "muted");
}

// The DAC is out of it while a Bluetooth speaker or S/PDIF has the sound.
static bool board_dac_silenced(void)
{
    return s_dac_muted || s_spdif_on;
}

static void board_amp_apply(void)
{
    board_amp_drive(
        board_amplifier_should_play(s_audio_enabled, s_bus_released, board_dac_silenced(),
                                    s_source_paused));
}

static void board_dac_mute_apply(void)
{
    board_amp_apply();
    // The register's mute, on a decoder board whose I2C someone wired out.
    if (board_dac_is_es9038q2m()) board_es9038q2m_set_muted(board_dac_silenced());
    const int8_t pin = wiring()->dac_mute;
    if (pin < 0) return;
    /* XSMT on the PCM5102A: low is mute, and the chip ramps the output down
     * and up itself, so there is no click either way. */
    const bool muted = board_dac_silenced();
    /* Remembered rather than read back: the pin is an output only, and
     * gpio_get_level() on it reads the input path, which says 0 - so a mute
     * was taken for one already in place and XSMT stayed high, the speakers
     * playing on beside a Bluetooth speaker from 1.12.0 (a user's report,
     * 2026-11-17). */
    static int level = -1;
    if (level == (muted ? 0 : 1)) return;
    level = muted ? 0 : 1;
    (void)gpio_set_level(pin, level);
    ESP_LOGI(TAG, "DAC %s", muted ? "muted" : "unmuted");
}

static void board_audio_reselect(void);

static esp_err_t board_audio_init(void)
{
    s_audio_mutex = xSemaphoreCreateMutex();
    if (s_audio_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (wiring()->amp_enable >= 0) {
        /* Muted first, before the DAC is given a clock: whatever the pin's
         * resting state was, from here on it is ours and it is quiet. */
        const gpio_config_t amp = {
            .pin_bit_mask = 1ULL << wiring()->amp_enable,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_RETURN_ON_ERROR(gpio_config(&amp), TAG, "configure amplifier mute");
        (void)gpio_set_level(wiring()->amp_enable, !wiring()->amp_on_level);
        s_amp_playing = false;
    }
    if (wiring()->dac_mute >= 0) {
        const gpio_config_t mute = {
            .pin_bit_mask = 1ULL << wiring()->dac_mute,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_RETURN_ON_ERROR(gpio_config(&mute), TAG, "configure DAC mute");
        board_audio_set_dac_muted(false);
    }
    /* Told the format before it is given a clock. Not fatal: a chip that does
     * not answer costs the sound, and the log says why. */
    if (board_dac_is_ssm3582()) {
        (void)board_ssm3582_init(wiring()->dac_address, wiring()->dac_gain,
                                 AUDIO_DEFAULT_SAMPLE_RATE);
    }
    if (board_dac_is_es8311()) (void)board_es8311_init(wiring()->dac_address);
    /* And its mute put right at once: the chip keeps its registers through a
     * reset of the S3 alone, so a boot that went down muted would stay so. */
    if (board_dac_is_es9038q2m() && board_es9038q2m_init() == ESP_OK) {
        board_es9038q2m_set_muted(board_dac_silenced());
    }
    return board_audio_create_channel(AUDIO_DEFAULT_SAMPLE_RATE);
}

esp_err_t board_audio_release_bus(void)
{
    if (s_audio_mutex == NULL) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    esp_err_t result = ESP_OK;
    if (s_i2s_tx != NULL) {
        /* Before the channel goes down, so the amplifier does not blink off
         * and on around a handover the listener should not hear at all: the
         * module picks up the same DAC a moment later. */
        s_bus_released = true;
        board_amp_apply();
        if (s_audio_enabled) board_audio_flush_tail();
        (void)board_tx_off();
        s_audio_enabled = false;
        /* Deleting the channel is the only way to take the peripheral off
         * the pads: a disabled channel still drives its idle levels, and the
         * module about to clock the DAC would be fighting them. Then plain
         * inputs, no pull - a pull would load the module's edges. */
        if (s_i2s_rx != NULL) {
            if (s_capture_enabled) (void)i2s_channel_disable(s_i2s_rx);
            s_capture_enabled = false;
            (void)i2s_del_channel(s_i2s_rx);
            s_i2s_rx = NULL;
        }
        s_capture_wanted = false;
        result = i2s_del_channel(s_i2s_tx);
        s_i2s_tx = NULL;
        const gpio_num_t pins[] = {wired(wiring()->i2s0_bclk), wired(wiring()->i2s0_lrck),
                                   wired(wiring()->i2s0_dout)};
        for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); ++i) {
            (void)gpio_reset_pin(pins[i]);
            (void)gpio_set_direction(pins[i], GPIO_MODE_INPUT);
            (void)gpio_set_pull_mode(pins[i], GPIO_FLOATING);
        }
        ESP_LOGI(TAG, "I2S bus released");
    }
    xSemaphoreGive(s_audio_mutex);
    return result;
}

esp_err_t board_audio_reclaim_bus(void)
{
    if (s_audio_mutex == NULL) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    esp_err_t result = ESP_OK;
    if (s_i2s_tx == NULL) {
        result = board_audio_create_channel(s_audio_sample_rate);
        ESP_LOGI(TAG, "I2S bus reclaimed: %s", esp_err_to_name(result));
    }
    /* The channel comes back disabled, so this mutes the amplifier until a
     * source starts - which is the point: the module has stopped playing. */
    s_bus_released = false;
    board_amp_apply();
    xSemaphoreGive(s_audio_mutex);
    return result;
}

static esp_err_t board_audio_preload_silence(void)
{
    if (s_spdif_on) return board_spdif_preload();
#if I2S_PRELOAD_SILENCE
    size_t total_loaded = 0U;
    for (size_t descriptor = 0; descriptor < s_dma_desc_num; ++descriptor) {
        size_t loaded = 0U;
        ESP_RETURN_ON_ERROR(i2s_channel_preload_data(s_i2s_tx, s_i2s_silence,
                                                      sizeof(s_i2s_silence), &loaded),
                            TAG, "preload I2S silence failed");
        total_loaded += loaded;
        if (loaded != sizeof(s_i2s_silence)) {
            break;
        }
    }
    const size_t expected = board_audio_startup_silence_bytes(s_dma_desc_num,
                                                              sizeof(s_i2s_silence));
    if (total_loaded != expected) {
        ESP_LOGE(TAG, "I2S silence preload incomplete: loaded=%u expected=%u",
                 (unsigned int)total_loaded, (unsigned int)expected);
        return ESP_FAIL;
    }
#endif
    return ESP_OK;
}

/* The channel's clock on and off. It starts from silence, plain or encoded;
 * one already running is left as it is - S/PDIF between two sources. */
static esp_err_t board_tx_on(bool preload)
{
    if (s_tx_running) return ESP_OK;
    esp_err_t result = preload ? board_audio_preload_silence() : ESP_OK;
    if (result == ESP_OK) result = i2s_channel_enable(s_i2s_tx);
    if (result == ESP_OK) s_tx_running = true;
    return result;
}

static esp_err_t board_tx_off(void)
{
    // A stopped channel drops what it held; what waited behind it goes too.
    s_bus_pending_length = 0U;
    if (!s_tx_running) return ESP_OK;
    const esp_err_t result = i2s_channel_disable(s_i2s_tx);
    if (result == ESP_OK) s_tx_running = false;
    return result;
}

_Static_assert(AUDIO_VOLUME_FRAME_BYTES == I2S_BYTES_PER_FRAME,
               "volume ramp and I2S disagree about the size of a frame");


/* Returns the block to hand I2S: `pcm` itself when it needs no change, or the
 * scratch holding an attenuated copy. Advances the fade.
 *
 * Both the first block and every one after it come through here. They used not
 * to: the first was written straight to I2S, at full volume whatever the
 * listener had set, which is the click that started playback on a box turned
 * down.
 *
 * Call with s_audio_mutex held - the scratch and the fade counter are shared
 * between the radio's task and the file player's. */
/* Where the last block's gain ended, for the next one to start from. */
static uint16_t s_audio_gain_end = AUDIO_VOLUME_UNITY;

static const void *board_audio_shaped_block(const void *pcm, size_t pcm_length)
{
    const uint32_t frames = (uint32_t)(pcm_length / AUDIO_VOLUME_FRAME_BYTES);
    /* The correction rides in the volume's multiplier, so it is ramped
     * across the block with it and the tone's headroom is worked out from
     * the two together. Measured here, before either: what the station
     * sends, like the meter. */
    const uint16_t levelled =
        board_audio_levelled_gain(pcm, frames, audio_volume_gain(board_audio_volume()));
    board_audio_spectrum_feed((const int16_t *)pcm, frames);
    uint16_t gain_start;
    uint16_t gain_end;
    /* The start of a stream - the fade's first block - is where the tone
     * filters forget the last one: its tail is not this stream's. */
    const bool stream_start = s_audio_fade_frames == 0U;
    if (stream_start) board_audio_swell_begin();
    // Where the block should end, so the ramp across it climbs the swell.
    const uint16_t gain = audio_volume_swell_gain(levelled, s_swell_done + frames, s_swell_frames);
    if (s_swell_done < s_swell_frames) s_swell_done += frames;
    audio_volume_block_gains(s_audio_gain_end, gain, s_audio_fade_frames,
                             AUDIO_VOLUME_FADE_FRAMES, frames, &gain_start, &gain_end);
    s_audio_gain_end = gain_end;
    if (s_audio_fade_frames < AUDIO_VOLUME_FADE_FRAMES) {
        s_audio_fade_frames += frames;
    }
    audio_tone_settings_t tone;
    taskENTER_CRITICAL(&s_tone_lock);
    tone = s_tone_wanted;
    taskEXIT_CRITICAL(&s_tone_lock);
    audio_tone_set(&s_tone, &tone);
    if (stream_start) audio_tone_reset(&s_tone);
    /* Tone or loudness on, or still sloping back to off: every block goes
     * through the filters, full volume included. Otherwise the path below is
     * the one it always was. */
    const bool shaped = audio_tone_active(&tone) || !audio_tone_idle(&s_tone);
    uint16_t balance_left;
    uint16_t balance_right;
    audio_balance_gains(atomic_load_explicit(&s_balance_wanted, memory_order_relaxed),
                        &balance_left, &balance_right);
    // A stream starts from silence anyway: nothing to ramp from.
    if (stream_start) {
        s_balance_left_end = balance_left;
        s_balance_right_end = balance_right;
    }
    const uint16_t balance_left_start = s_balance_left_end;
    const uint16_t balance_right_start = s_balance_right_end;
    s_balance_left_end = balance_left;
    s_balance_right_end = balance_right;
    const bool balanced = balance_left_start != AUDIO_VOLUME_UNITY ||
                          balance_right_start != AUDIO_VOLUME_UNITY ||
                          balance_left != AUDIO_VOLUME_UNITY ||
                          balance_right != AUDIO_VOLUME_UNITY;
    /* A one-channel amplifier gets (L+R)/2 on both, after the volume, the
     * tone and the balance, so none of them needs to know. Not on S/PDIF:
     * what is at the far end of the cable has two speakers. */
    const bool mono = board_dac_mono() && !s_spdif_on;
    if (!shaped && !balanced && !mono && gain_start == AUDIO_VOLUME_UNITY &&
        gain_end == AUDIO_VOLUME_UNITY) {
        // Full volume, fade over: bit-exact, and no copy.
        board_audio_remember_tail(pcm, pcm_length);
        return pcm;
    }
    if (s_audio_gain_scratch == NULL || s_audio_gain_scratch_size < pcm_length) {
        // Grown once and kept: block sizes are fixed per source, so this
        // allocates on the first quiet block after boot and never again. PSRAM
        // first, like every other buffer here - internal memory is the scarce
        // pool and I2S copies out of this anyway.
        heap_caps_free(s_audio_gain_scratch);
        s_audio_gain_scratch = heap_caps_malloc(pcm_length,
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_audio_gain_scratch == NULL) {
            s_audio_gain_scratch = heap_caps_malloc(pcm_length,
                                                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        s_audio_gain_scratch_size = s_audio_gain_scratch != NULL ? pcm_length : 0U;
    }
    /* No scratch means no attenuation this block. Playing one block at full
     * volume is wrong but recoverable; refusing to write would starve the
     * DAC. */
    if (s_audio_gain_scratch == NULL) {
        board_audio_remember_tail(pcm, pcm_length);
        return pcm;
    }
    if (shaped) {
        audio_tone_process(&s_tone, s_audio_sample_rate, (const int16_t *)pcm,
                           (int16_t *)s_audio_gain_scratch, frames, gain_start, gain_end);
    } else {
        audio_volume_apply_ramp(pcm, s_audio_gain_scratch, pcm_length, gain_start, gain_end);
    }
    if (balanced) {
        audio_balance_apply((int16_t *)s_audio_gain_scratch, frames, balance_left_start,
                            balance_left, balance_right_start, balance_right);
    }
    if (mono) audio_pcm_mix_mono_s16(s_audio_gain_scratch, pcm_length);
    board_audio_remember_tail(s_audio_gain_scratch, pcm_length);
    return s_audio_gain_scratch;
}

/* The level the DAC will be holding once this block has been clocked out, so a
 * stop can decay from it instead of dropping it. Reads the block that goes on
 * the wire, after the volume, which is the value the DAC actually sees. */
static void board_audio_remember_tail(const void *pcm, size_t pcm_length)
{
    if (pcm == NULL || pcm_length < AUDIO_VOLUME_FRAME_BYTES) return;
    const uint8_t *frame = (const uint8_t *)pcm + pcm_length - AUDIO_VOLUME_FRAME_BYTES;
    s_audio_last_left = (int16_t)((uint16_t)frame[0] | ((uint16_t)frame[1] << 8U));
    s_audio_last_right = (int16_t)((uint16_t)frame[2] | ((uint16_t)frame[3] << 8U));
}

/* Decays the output to zero and waits for the DMA to clock it out, so the
 * channel can be disabled under silence. Call with s_audio_mutex held and the
 * channel still enabled; the amplifier stays open until this returns, because
 * what it plays is the tail of the music.
 *
 * Costs the depth of the DMA - the queued audio has to reach the pins before
 * the clock may stop - which is about 90 ms at 44.1 kHz. Nobody hears that at
 * a pause or a track boundary, and it is the whole difference between a click
 * and no click on a DAC that does not mute itself. */
static void board_audio_flush_tail(void)
{
    if (!s_audio_enabled || s_i2s_tx == NULL) return;
    /* S/PDIF whatever this board's DAC does: what is at the far end of the
     * cable may not mute itself, and the line goes on after the stop. */
#if !AUDIO_DAC_STOP_DECAY
    if (!s_spdif_on) return;
#endif
    if (s_audio_tail == NULL) {
        /* PSRAM first like every other buffer here; a board without it falls
         * back to internal memory, and a board with neither stops the way it
         * always did. */
        s_audio_tail = heap_caps_malloc(BOARD_AUDIO_TAIL_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_audio_tail == NULL) {
            s_audio_tail = heap_caps_malloc(BOARD_AUDIO_TAIL_BYTES,
                                            MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
    }
    const uint32_t rate = s_audio_sample_rate > 0U ? s_audio_sample_rate
                                                   : AUDIO_DEFAULT_SAMPLE_RATE;
    if (s_audio_tail != NULL) {
        audio_volume_fill_decay(s_audio_tail, AUDIO_VOLUME_FADE_FRAMES, s_audio_last_left,
                                s_audio_last_right);
        size_t written = 0U;
        if (s_spdif_on) {
            (void)board_spdif_write(s_audio_tail, BOARD_AUDIO_TAIL_BYTES, &written,
                                    pdMS_TO_TICKS(200));
        } else {
            (void)i2s_channel_write(s_i2s_tx, s_audio_tail, BOARD_AUDIO_TAIL_BYTES, &written,
                                    pdMS_TO_TICKS(200));
        }
    }
    s_audio_last_left = 0;
    s_audio_last_right = 0;
    // The decay ended on zero, which is where the next block's line starts.
    s_output_previous[0] = 0;
    s_output_previous[1] = 0;
    /* The write above only queues: this is the wait for the queue - the tail
     * included - to reach the pins. */
    const uint32_t queued_ms = s_spdif_on
                                   ? SPDIF_RING_MS + (s_dma_desc_num * SPDIF_BUFFER_FRAMES * 1000U) /
                                                         s_spdif_rate
                                   : (s_dma_desc_num * I2S_DMA_FRAME_NUM * 1000U) / rate;
    vTaskDelay(pdMS_TO_TICKS(queued_ms + 2U));
}

/* What is left of the last block written in part: where its source resumes,
 * how much of it there is, and where it already sits shaped. A caller that
 * comes back with exactly that rest gets it from here. Shaped again, the tone
 * filters ran over it twice - their state stepped on past audio that was not
 * played - and the seam clicked: on 22.05 kHz stations nearly every block is
 * written in two halves, as the DMA drains at half the pace, and with the
 * tone or the loudness on they crackled. The volume's ramp and the levelling
 * were counted twice over the same samples too. Under s_audio_mutex. */
/* The SSM3582 below 32 kHz: the bus runs at a multiple of the stream's rate
 * and every block is filled in to it on the way out (ssm3582_rate_factor()).
 * 1 everywhere else, and then nothing below touches the samples. The frame
 * the last block ended on is where the next one's line starts. Under
 * s_audio_mutex. */
static uint32_t s_output_factor = 1U;
static uint8_t *s_output_buffer;
static size_t s_output_capacity;

/* The block as the bus takes it: `shaped` itself at a factor of 1, else
 * raised into s_output_buffer. NULL with no memory for that. */
static const void *board_audio_output_block(const void *shaped, size_t length,
                                            size_t *bus_length)
{
    *bus_length = length;
    if (s_output_factor == 1U) return shaped;
    const size_t need = length * s_output_factor;
    if (need > s_output_capacity) {
        uint8_t *grown =
            heap_caps_realloc(s_output_buffer, need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (grown == NULL) {
            grown = heap_caps_realloc(s_output_buffer, need, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        if (grown == NULL) return NULL;
        s_output_buffer = grown;
        s_output_capacity = need;
    }
    if (!audio_pcm_upsample_s16(shaped, length, s_output_factor, s_output_previous,
                                s_output_buffer, s_output_capacity)) {
        return NULL;
    }
    *bus_length = need;
    return s_output_buffer;
}

/* How much of `shaped` went, from how much of its raised form did. A run cut
 * short counts as sent - its last sample or two are dropped rather than its
 * first ones sent twice - and its frame is the next block's start. */
static size_t board_audio_output_taken(const void *shaped, size_t bus_written)
{
    if (s_output_factor == 1U) return bus_written;
    const size_t run = 4U * s_output_factor;
    const size_t frames = (bus_written + run - 1U) / run;
    if (frames > 0U) {
        const uint8_t *last = (const uint8_t *)shaped + (frames - 1U) * 4U;
        s_output_previous[0] = (int16_t)((uint16_t)last[0] | ((uint16_t)last[1] << 8U));
        s_output_previous[1] = (int16_t)((uint16_t)last[2] | ((uint16_t)last[3] << 8U));
    }
    return frames * 4U;
}


static esp_err_t board_audio_bus_write_down(const void *shaped, size_t length,
                                            size_t *written, TickType_t wait)
{
    if (s_bus_pending_length > 0U) {
        size_t sent = 0U;
        const esp_err_t result =
            i2s_channel_write(s_i2s_tx, s_output_buffer + s_bus_pending_at,
                              s_bus_pending_length, &sent, wait);
        s_bus_pending_at += sent;
        s_bus_pending_length -= sent;
        if (s_bus_pending_length > 0U) return result == ESP_OK ? ESP_ERR_TIMEOUT : result;
    }
    if (length > s_output_capacity) {
        uint8_t *grown =
            heap_caps_realloc(s_output_buffer, length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (grown == NULL) {
            grown = heap_caps_realloc(s_output_buffer, length, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        if (grown == NULL) return ESP_ERR_NO_MEM;
        s_output_buffer = grown;
        s_output_capacity = length;
    }
    // Never more out than in, so the block's own size holds what comes out.
    const size_t made = audio_decimate_s16(s_spdif_decimate, (const int16_t *)shaped, length / 4U,
                                           (int16_t *)s_output_buffer);
    *written = length;
    size_t sent = 0U;
    const esp_err_t result = i2s_channel_write(s_i2s_tx, s_output_buffer, made * 4U, &sent, wait);
    s_bus_pending_at = sent;
    s_bus_pending_length = made * 4U - sent;
    return result == ESP_ERR_TIMEOUT ? ESP_OK : result;
}

/* Writes a shaped block through the output stage; `written` is in the
 * block's own bytes. */
static esp_err_t board_audio_bus_write(const void *shaped, size_t length, size_t *written,
                                       TickType_t wait)
{
    *written = 0U;
    if (s_spdif_on) return board_spdif_write(shaped, length, written, wait);
    if (s_bus_down > 1U) return board_audio_bus_write_down(shaped, length, written, wait);
    size_t bus_length = 0U;
    const void *bus = board_audio_output_block(shaped, length, &bus_length);
    if (bus == NULL) return ESP_ERR_NO_MEM;
    size_t bus_written = 0U;
    const esp_err_t result = i2s_channel_write(s_i2s_tx, bus, bus_length, &bus_written, wait);
    *written = board_audio_output_taken(shaped, bus_written);
    return result;
}

static const uint8_t *s_shaped_rest_source;
static const uint8_t *s_shaped_rest;
static size_t s_shaped_rest_length;

esp_err_t board_audio_write(const void *pcm, size_t pcm_length, size_t *written,
                            uint32_t timeout_ms)
{
    if (pcm == NULL || written == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_i2s_tx == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(s_audio_mutex, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t result = ESP_ERR_INVALID_STATE;
    board_audio_health_t window = {0};
    uint32_t window_ms = 0U;
    unsigned int window_underruns = 0U;
    uint32_t window_rate = 0U;
    unsigned int gap_count = 0U;
    uint32_t mute_run = 0U;
    bool report = false;
    bool mark_gap = false;
    bool mark_silence = false;
    bool mark_mute = false;
    if (s_audio_enabled) {
        /* Attenuate before the write, but measure after nothing: the meter
         * below reads `pcm`, the decoder's own block, so it reports what the
         * station is sending rather than how loud the listener set it. A meter
         * that fell with the volume knob would look like a failing stream. */
        const uint8_t volume = board_audio_volume();
        const bool rest = s_shaped_rest_length != 0U && pcm == s_shaped_rest_source &&
                          pcm_length == s_shaped_rest_length;
        const void *out = rest ? s_shaped_rest : board_audio_shaped_block(pcm, pcm_length);
        s_shaped_rest_length = 0U;
        result = board_audio_bus_write(out, pcm_length, written, pdMS_TO_TICKS(timeout_ms));
        // A timeout is a short write, not a lost one: what went is counted.
        if ((result == ESP_OK || result == ESP_ERR_TIMEOUT) && *written < pcm_length) {
            s_shaped_rest_source = (const uint8_t *)pcm + *written;
            s_shaped_rest = (const uint8_t *)out + *written;
            s_shaped_rest_length = pcm_length - *written;
        }
        if ((result == ESP_OK || result == ESP_ERR_TIMEOUT) && *written > 0U) {
            uint16_t peak_left = 0U;
            uint16_t peak_right = 0U;
            pcm_s16le_peak_stereo(pcm, *written, &peak_left, &peak_right);
            /* The health log wants the peak - it is looking for clipping and
             * for a channel gone dead, both of which are peak questions. The
             * meter wants RMS: peaks of mastered music sit a couple of dB under
             * full scale continuously, so a peak-fed meter never leaves the top
             * of the scale. */
            uint16_t level_left = 0U;
            uint16_t level_right = 0U;
            pcm_s16le_rms_stereo(pcm, *written, AUDIO_LEVEL_WINDOW_FRAMES, &level_left,
                                 &level_right);
            board_audio_level_note(level_left, &s_audio_level_left);
            board_audio_level_note(level_right, &s_audio_level_right);
            atomic_store_explicit(&s_audio_level_fresh, true, memory_order_relaxed);
            const unsigned int silent_before = s_audio_health.silent_writes;
            board_audio_health_add(&s_audio_health, *written, pcm_length,
                                   peak_left > peak_right ? peak_left : peak_right);
            // Measured on the bytes actually clocked out, not on the
            // decoder's block: it is the DAC's zero-detect this tracks, and
            // the DAC sees the attenuated samples.
            const uint32_t zero_run =
                pcm_s16le_zero_frame_run(out, *written, &s_audio_zero_carry);
            board_audio_health_note_zero_run(&s_audio_health, zero_run);
            // Silence the listener asked for is not a fault to report.
            if (volume > 0U && !s_audio_mute_reported &&
                zero_run >= AUDIO_ZERO_DETECT_FRAMES) {
                s_audio_mute_reported = true;
                mute_run = zero_run;
                mark_mute = true;
            }
            /* The 10 s window only says a fault happened somewhere inside it,
             * which is too coarse to line up against what the listener heard.
             * These pin the moment instead. Only the first occurrence of each
             * kind per window is marked, so a long silence cannot flood the
             * UART and stall the pipeline it is measuring. */
            /* On the write that made it the first, not on every write after
             * it: the count stays at one until the window closes, and one
             * zero block at a station's start was 414 lines. */
            mark_silence = silent_before == 0U && s_audio_health.silent_writes == 1U;
            if (!s_audio_gap_reported &&
                board_audio_underrun_count() != s_audio_health_underruns) {
                gap_count = board_audio_underrun_count() - s_audio_health_underruns;
                s_audio_gap_reported = true;
                mark_gap = true;
            }
            const TickType_t now = xTaskGetTickCount();
            const uint32_t elapsed =
                (uint32_t)(now - s_audio_health_started) * portTICK_PERIOD_MS;
            if (elapsed >= AUDIO_HEALTH_REPORT_MS) {
                window = s_audio_health;
                window_ms = elapsed;
                window_rate = s_audio_sample_rate;
                const unsigned int underruns = board_audio_underrun_count();
                window_underruns = underruns - s_audio_health_underruns;
                board_audio_health_rearm();
                report = true;
            }
        }
    }
    xSemaphoreGive(s_audio_mutex);
    /* Logged outside the lock: ESP_LOG writes to the UART at 115200 baud, and
     * this line is long enough that holding the audio mutex across it would
     * stall the very pipeline being measured. */
    if (mark_gap) {
        ESP_LOGW(TAG, "audio gap: the DMA ran dry (%u buffer%s)", gap_count,
                 gap_count == 1U ? "" : "s");
    }
    if (mark_silence) {
        ESP_LOGW(TAG, "audio silence: an all-zero block reached the DAC");
    }
    if (mark_mute) {
        ESP_LOGW(TAG,
                 "audio zero-run: %u consecutive zero frames - past a "
                 "zero-data detect at %u, so a DAC that has one has muted its "
                 "analog output",
                 (unsigned int)mute_run, (unsigned int)AUDIO_ZERO_DETECT_FRAMES);
    }
    if (report) {
        ESP_LOGI(TAG,
                 "audio health: realtime=%u%% peak=%u silent=%u zero_run=%u underruns=%u "
                 "writes=%u short=%u bytes=%u rate=%u",
                 board_audio_health_realtime_percent(window.bytes, window_rate, window_ms),
                 (unsigned int)window.peak, window.silent_writes,
                 (unsigned int)window.max_zero_run, window_underruns,
                 window.writes, window.short_writes, (unsigned int)window.bytes,
                 (unsigned int)window_rate);
    }
    return result;
}

esp_err_t board_audio_start(const void *pcm, size_t pcm_length, size_t *preloaded)
{
    if (pcm == NULL || pcm_length == 0U || preloaded == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_i2s_tx == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    *preloaded = 0U;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (!s_audio_enabled) {
        result = board_tx_on(true);
        if (result == ESP_OK) {
            s_audio_enabled = true;
            board_audio_health_rearm();
            // The DAC has been fed silence up to this instant, so this block
            // is the step the fade exists for.
            s_audio_fade_frames = 0U;
            s_shaped_rest_length = 0U;
            s_output_previous[0] = 0;
            s_output_previous[1] = 0;
            const void *out = board_audio_shaped_block(pcm, pcm_length);
            result = board_audio_bus_write(out, pcm_length, preloaded, pdMS_TO_TICKS(1000));
        }
        if (result == ESP_OK && *preloaded == pcm_length) {
            ESP_LOGI(TAG, "%s output enabled after %u-byte silent clock pre-roll",
                     board_output_name(), (unsigned int)board_audio_startup_silence_bytes(
                         s_dma_desc_num, sizeof(s_i2s_silence)));
        } else if (s_audio_enabled) {
            (void)board_tx_off();
            s_audio_enabled = false;
            if (result == ESP_OK) {
                result = ESP_FAIL;
            }
        }
        /* The amplifier follows the output here as it does in
         * board_audio_set_enabled(): this is the path every stream starts
         * through, and it left the line at the muted level, so a board with
         * the pin wired played into a muted amplifier. Found with an LED on
         * the bench, 2026-09-20 - the pin had never had hardware behind it. */
        board_amp_apply();
    }
    xSemaphoreGive(s_audio_mutex);
    return result;
}

esp_err_t board_audio_set_enabled(bool enabled)
{
    if (s_i2s_tx == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    esp_err_t result = ESP_OK;
    if (enabled != s_audio_enabled) {
        if (enabled) {
            result = board_tx_on(true);
            if (result == ESP_OK && s_spdif_on && s_i2s_rx != NULL) board_spdif_cushion();
        } else {
            /* Decayed to zero and clocked out first: the DAC is then holding
             * silence, and a clock that stops under silence is silent. */
            board_audio_flush_tail();
            /* The amplifier goes quiet before the clock stops rather than
             * after it: a DAC whose BCLK disappears under it thumps, and not
             * hearing that is the whole point of the pin. */
            board_amp_drive(false);
            // S/PDIF goes on, with silence: see s_tx_running.
            result = s_spdif_on ? ESP_OK : board_tx_off();
        }
        if (result == ESP_OK) {
            s_audio_enabled = enabled;
            if (enabled) {
                board_audio_health_rearm();
                s_audio_fade_frames = 0U;
            }
            ESP_LOGI(TAG, "%s output %s", board_output_name(), enabled ? "enabled" : "disabled");
        }
        /* After the state is settled - including when the disable above
         * failed, which leaves the channel running and the amplifier is put
         * back where it was. */
        board_amp_apply();
    }
    xSemaphoreGive(s_audio_mutex);
    return result;
}

static board_audio_rate_listener_t s_rate_listener;

/* The rate the bus is clocked at, which the module hears: the stream's,
 * raised for the SSM3582 or brought down for a speaker. Beside S/PDIF the bus
 * is I2S1's input, at the stream's. */
static uint32_t board_audio_line_rate(void)
{
    if (s_spdif_on) return s_audio_sample_rate;
    return s_audio_sample_rate * s_output_factor / s_bus_down;
}

void board_audio_set_rate_listener(board_audio_rate_listener_t listener)
{
    s_rate_listener = listener;
    if (listener != NULL) listener(board_audio_line_rate());
}

uint32_t board_audio_bus_rate(void)
{
    return board_audio_line_rate();
}

uint32_t board_audio_sample_rate(void)
{
    return s_audio_sample_rate;
}

esp_err_t board_audio_set_sample_rate(uint32_t sample_rate)
{
    if (sample_rate == 0U || s_i2s_tx == NULL || s_audio_mutex == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    const bool was_enabled = s_audio_enabled;
    const bool was_running = s_tx_running;
    const bool was_capturing = s_capture_enabled;
    /* Not with the input made: it shares the clock, and the tuner's ADC runs
     * at the rate it sends, which is never one of the low ones. */
    const uint32_t factor = board_dac_is_ssm3582() && !was_capturing && !s_spdif_on
                                ? ssm3582_rate_factor(sample_rate)
                                : 1U;
    const unsigned down =
        !s_spdif_on && s_dac_muted && board_audio_decimator() != NULL
            ? audio_decimate_factor(sample_rate)
            : 1U;
    const uint32_t bus_rate = s_spdif_on
                                  ? 2U * (sample_rate / audio_decimate_factor(sample_rate))
                                  : sample_rate * factor / down;
    const i2s_std_clk_config_t clock_config = I2S_STD_CLK_DEFAULT_CONFIG(bus_rate);
    esp_err_t result = ESP_OK;
    if (was_enabled) {
        board_audio_flush_tail();
        // Down before the clock stops, as at every stop.
        if (board_dac_is_ssm3582()) board_ssm3582_set_powered(false);
    }
    result = board_tx_off();
    if (result == ESP_OK) s_audio_enabled = false;
    // Its rate band, while no clock runs.
    if (board_dac_is_ssm3582()) board_ssm3582_set_rate(bus_rate);
    // Both halves share the clock, so both are stopped and both retimed.
    if (result == ESP_OK && was_capturing) {
        result = i2s_channel_disable(s_i2s_rx);
        if (result == ESP_OK) s_capture_enabled = false;
    }
    if (result == ESP_OK) {
        result = i2s_channel_reconfig_std_clock(s_i2s_tx, &clock_config);
    }
    if (result == ESP_OK && s_i2s_rx != NULL) {
        const i2s_std_clk_config_t input_clock =
            s_spdif_on ? board_audio_input_clock(sample_rate) : clock_config;
        result = i2s_channel_reconfig_std_clock(s_i2s_rx, &input_clock);
    }
    if (result == ESP_OK && was_capturing) {
        result = i2s_channel_enable(s_i2s_rx);
        if (result == ESP_OK) s_capture_enabled = true;
    }
    if (result == ESP_OK) {
        // The health window measures bytes against real time, so it is only
        // meaningful against the rate those bytes are actually clocked at.
        s_audio_sample_rate = sample_rate;
        if (factor != s_output_factor || factor > 1U || down > 1U) {
            ESP_LOGI(TAG, "%lu Hz goes out at %lu Hz", (unsigned long)sample_rate,
                     (unsigned long)bus_rate);
        }
        s_output_factor = factor;
        s_bus_down = down;
        // Whatever was waiting was for the old line.
        s_bus_pending_length = 0U;
        if (down > 1U) audio_decimate_init(s_spdif_decimate, down);
        if (s_spdif_on) {
            // What waits in the ring was decoded for the old rate.
            board_spdif_set_rate(sample_rate);
        }
        s_output_previous[0] = 0;
        s_output_previous[1] = 0;
        if (s_rate_listener != NULL) s_rate_listener(board_audio_line_rate());
        board_audio_health_rearm();
    }
    // The DAC's ring starts again from what was in it, as it always has.
    if (result == ESP_OK && was_running) result = board_tx_on(s_spdif_on);
    if (result == ESP_OK && was_enabled) s_audio_enabled = true;
    // And up again after it starts, if the amplifier was meant to be playing.
    if (board_dac_is_ssm3582() && s_audio_enabled && s_amp_playing) {
        board_ssm3582_set_powered(true);
    }
    xSemaphoreGive(s_audio_mutex);
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "set I2S sample rate to %lu Hz failed: %s", (unsigned long)sample_rate,
                 esp_err_to_name(result));
    }
    return result;
}

bool board_audio_capture_available(void)
{
    return board_audio_capture_pin() >= 0;
}

esp_err_t board_audio_capture_select(bool from_bluetooth)
{
    if (s_audio_mutex == NULL) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    // The line is chosen as the input is made, and an input held is on the old one.
    const esp_err_t result = s_i2s_rx == NULL ? ESP_OK : ESP_ERR_INVALID_STATE;
    if (result == ESP_OK) s_capture_from_bt = from_bluetooth;
    xSemaphoreGive(s_audio_mutex);
    return result;
}

uint8_t board_audio_slot_bits(void)
{
    return board_dac_is_ssm3582() || board_dac_is_es9038q2m()
               ? 32U : (uint8_t)I2S_SLOT_BIT_WIDTH;
}

uint8_t board_audio_bt_capture_slot_bits(void)
{
    return 32U;
}

/* The channels made again, with the input or without it. The input's DMA
 * buffers are internal RAM, and held from boot they took the one block the
 * USB player's task and a TLS handshake need: on the bench the largest went
 * from 11 KB to 7 KB, and nothing but FM played. Only with the output
 * stopped, which is how the FM pipe calls it. */
static esp_err_t board_audio_rebuild_channel(bool capture)
{
    if (s_i2s_tx == NULL || s_audio_enabled) return ESP_ERR_INVALID_STATE;
    // S/PDIF's silence after a stop: a running channel cannot be deleted.
    (void)board_tx_off();
    if (s_i2s_rx != NULL) {
        if (s_capture_enabled) (void)i2s_channel_disable(s_i2s_rx);
        s_capture_enabled = false;
        (void)i2s_del_channel(s_i2s_rx);
        s_i2s_rx = NULL;
    }
    (void)i2s_del_channel(s_i2s_tx);
    s_i2s_tx = NULL;
    if (!capture) board_adc_clock_park();
    s_capture_wanted = capture;
    esp_err_t result = board_audio_create_channel(s_audio_sample_rate);
    if (result != ESP_OK && capture) {
        /* No room for the input: whatever half got made goes, and the output
         * comes back on its own, so the other sources still have it. */
        if (s_i2s_rx != NULL) (void)i2s_del_channel(s_i2s_rx);
        if (s_i2s_tx != NULL) (void)i2s_del_channel(s_i2s_tx);
        s_i2s_rx = NULL;
        s_i2s_tx = NULL;
        s_capture_wanted = false;
        const esp_err_t output = board_audio_create_channel(s_audio_sample_rate);
        if (output != ESP_OK) ESP_LOGE(TAG, "I2S output lost: %s", esp_err_to_name(output));
    }
    return result;
}

/* Makes the channel again when the output it should be on has changed - the
 * setting, or a Bluetooth speaker coming or going. What was playing goes on
 * in the other output, from silence and the start's fade. Under
 * s_audio_mutex. */
static void board_audio_reselect(void)
{
    // A released bus is the module's; reclaiming it makes the right channel.
    if (s_i2s_tx == NULL || s_bus_released) return;
    if (board_audio_spdif_chosen() == s_spdif_on) return;
    const bool was_enabled = s_audio_enabled;
    const bool was_capturing = s_capture_enabled;
    atomic_store(&s_capture_held, true);
    while (atomic_load(&s_capture_readers) != 0U) vTaskDelay(1);
    board_audio_flush_tail();
    s_audio_enabled = false;
    board_amp_apply();
    esp_err_t result = board_audio_rebuild_channel(s_capture_wanted);
    // The input first, as its pipe starts it: the module follows its clock.
    if (result == ESP_OK && was_capturing && s_i2s_rx != NULL) {
        result = i2s_channel_enable(s_i2s_rx);
        if (result == ESP_OK) s_capture_enabled = true;
    }
    atomic_store(&s_capture_held, false);
    if (result == ESP_OK && was_enabled) {
        result = board_tx_on(true);
        if (result == ESP_OK && s_spdif_on && s_i2s_rx != NULL) board_spdif_cushion();
        if (result == ESP_OK) {
            s_audio_enabled = true;
            s_audio_fade_frames = 0U;
            s_shaped_rest_length = 0U;
            board_audio_health_rearm();
        }
    }
    board_dac_mute_apply();
    ESP_LOGI(TAG, "sound now on %s%s", board_output_name(),
             result == ESP_OK ? "" : " - the channel failed to come back");
}

void board_audio_set_spdif(bool enabled)
{
    if (s_audio_mutex == NULL) return;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    s_spdif_wanted = enabled;
    board_audio_reselect();
    xSemaphoreGive(s_audio_mutex);
}

bool board_audio_spdif_active(void)
{
    return s_spdif_on;
}

void board_audio_set_source_paused(bool paused)
{
    if (s_audio_mutex == NULL) return;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    s_source_paused = paused;
    board_amp_apply();
    xSemaphoreGive(s_audio_mutex);
}

void board_audio_set_dac_muted(bool muted)
{
    if (s_audio_mutex == NULL) return;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    s_dac_muted = muted;
    board_audio_reselect();
    board_dac_mute_apply();
    /* A speaker coming or going under a track over 48 kHz moves the bus's
     * rate: the made channel has the stream's, and s_bus_down the old one. */
    const unsigned down = !s_spdif_on && s_dac_muted ? audio_decimate_factor(s_audio_sample_rate)
                                                     : 1U;
    const bool retime = down != s_bus_down;
    const uint32_t rate = s_audio_sample_rate;
    xSemaphoreGive(s_audio_mutex);
    if (retime) (void)board_audio_set_sample_rate(rate);
}

esp_err_t board_audio_capture_set_enabled(bool enabled)
{
    if (s_audio_mutex == NULL) return ESP_ERR_INVALID_STATE;
    if (!board_audio_capture_available()) return ESP_ERR_NOT_SUPPORTED;
    xSemaphoreTake(s_audio_mutex, portMAX_DELAY);
    esp_err_t result = ESP_OK;
    if (enabled && s_i2s_rx == NULL) result = board_audio_rebuild_channel(true);
    if (result == ESP_OK && s_i2s_rx != NULL && enabled != s_capture_enabled) {
        result = enabled ? i2s_channel_enable(s_i2s_rx) : i2s_channel_disable(s_i2s_rx);
        if (result == ESP_OK) {
            s_capture_enabled = enabled;
            ESP_LOGI(TAG, "I2S input %s", enabled ? "enabled" : "disabled");
        }
    }
    // With the output still running the input stays made; the next stop drops it.
    if (result == ESP_OK && !enabled && s_i2s_rx != NULL && !s_audio_enabled) {
        result = board_audio_rebuild_channel(false);
    }
    xSemaphoreGive(s_audio_mutex);
    return result;
}

/* Outside the audio mutex: a read waits for the DMA, and holding the lock
 * across that would stall the writes it feeds. The channel is only taken
 * away by the bus hand-over, which the FM source is never running through,
 * by board_audio_capture_set_enabled(false) from the one task reading, and
 * by a switch of output, which holds reads off first. */
esp_err_t board_audio_capture_read(void *pcm, size_t length, size_t *read, uint32_t timeout_ms)
{
    if (pcm == NULL || read == NULL) return ESP_ERR_INVALID_ARG;
    *read = 0U;
    atomic_fetch_add(&s_capture_readers, 1U);
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (atomic_load(&s_capture_held)) {
        atomic_fetch_sub(&s_capture_readers, 1U);
        // Not straight back: the pipe would spin against the switch's task.
        vTaskDelay(pdMS_TO_TICKS(10));
        return result;
    }
    if (s_i2s_rx != NULL && s_capture_enabled) {
        result = i2s_channel_read(s_i2s_rx, pcm, length, read, pdMS_TO_TICKS(timeout_ms));
    }
    atomic_fetch_sub(&s_capture_readers, 1U);
    return result;
}

esp_err_t board_audio_self_test(uint32_t duration_ms)
{
    uint8_t pcm[512];
    uint32_t phase = 0;
    size_t frames_remaining = ((size_t)AUDIO_DEFAULT_SAMPLE_RATE * duration_ms) / 1000U;
    board_audio_probe_t probe = {
        .caller = xTaskGetCurrentTaskHandle(),
    };
    bool output_started = false;
    esp_err_t result = ESP_OK;

    if (duration_ms == 0U || s_i2s_tx == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    // It watches the DAC's pads, which S/PDIF leaves idle.
    if (s_spdif_on) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    ESP_LOGW(TAG, "starting %s self-test: 1000 Hz, %lu ms", board_dac_name(),
             (unsigned long)duration_ms);
    if (xTaskCreatePinnedToCore(board_audio_probe_task, "i2s_probe", 2048, &probe, 10, NULL, 1) !=
        pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    while (frames_remaining > 0U) {
        const size_t buffer_frames = sizeof(pcm) / 4U;
        const size_t frames = frames_remaining < buffer_frames ? frames_remaining : buffer_frames;
        const size_t generated = pcm_s16le_stereo_square_fill(
            pcm, frames * 4U, AUDIO_DEFAULT_SAMPLE_RATE, 1000U, 12000, &phase);
        size_t written = 0;
        if (!output_started) {
            result = board_audio_start(pcm, generated, &written);
            output_started = result == ESP_OK;
        } else {
            result = board_audio_write(pcm, generated, &written, 1000);
        }
        if (result != ESP_OK) {
            goto cleanup;
        }
        if (written != generated) {
            result = ESP_FAIL;
            goto cleanup;
        }
        frames_remaining -= generated / 4U;
    }
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000)) == 0U) {
        ESP_LOGE(TAG, "I2S pad activity probe timed out");
        result = ESP_ERR_TIMEOUT;
        goto cleanup;
    }
    ESP_LOGW(TAG,
             "I2S pad activity: DOUT edges=%lu levels=%d%d, BCLK edges=%lu levels=%d%d, "
             "LRCK edges=%lu levels=%d%d",
             (unsigned long)probe.transitions[0], probe.saw_low[0], probe.saw_high[0],
             (unsigned long)probe.transitions[1], probe.saw_low[1], probe.saw_high[1],
             (unsigned long)probe.transitions[2], probe.saw_low[2], probe.saw_high[2]);
    ESP_LOGW(TAG, "%s self-test complete", board_dac_name());
    result = ESP_OK;

cleanup:
    if (output_started) {
        const esp_err_t disable_result = board_audio_set_enabled(false);
        if (result == ESP_OK && disable_result != ESP_OK) {
            result = disable_result;
        }
    }
    return result;
}

#if TFT_SHADOW_FRAME
/* A screen rectangle into the frame, turned a quarter: a screen row is a
 * column of the glass, so the rows of a screen column follow one another
 * along a glass row. The user's flips are done here too, since the turn is. */
static void board_frame_put(int x1, int y1, int x2, int y2, const uint16_t *pixels, bool swap)
{
    const int width = x2 - x1;
#if BOARD_DISPLAY_PORTRAIT
    // Standing up: the glass's own rows, only the flips to make.
    for (int y = y1; y < y2; ++y) {
        const int ly = s_frame_flip_y ? TFT_HEIGHT - 1 - y : y;
        const int lx = s_frame_flip_x ? TFT_WIDTH - 1 - x1 : x1;
        uint16_t *out = s_frame + (size_t)ly * TFT_NATIVE_WIDTH + (size_t)lx;
        const ptrdiff_t step = s_frame_flip_x ? -1 : 1;
        const uint16_t *in = pixels + (size_t)(y - y1) * (size_t)width;
        for (int x = 0; x < width; ++x, out += step) {
            *out = swap ? __builtin_bswap16(in[x]) : in[x];
        }
    }
    return;
#endif
    const ptrdiff_t step = s_frame_flip_x ? -TFT_NATIVE_WIDTH : TFT_NATIVE_WIDTH;
    for (int y = y1; y < y2; ++y) {
        const int ly = s_frame_flip_y ? TFT_HEIGHT - 1 - y : y;
        const int lx = s_frame_flip_x ? TFT_WIDTH - 1 - x1 : x1;
        uint16_t *out = s_frame + (size_t)lx * TFT_NATIVE_WIDTH + (TFT_NATIVE_WIDTH - 1 - ly);
        const uint16_t *in = pixels + (size_t)(y - y1) * (size_t)width;
        for (int x = 0; x < width; ++x, out += step) {
            *out = swap ? __builtin_bswap16(in[x]) : in[x];
        }
    }
}
#endif

void board_display_present(void)
{
#if TFT_SHADOW_FRAME
    if (s_panel == NULL || s_frame == NULL) return;
    /* No closer than 50 ms apart, FusionEdge's pace on this board. Back to
     * back - a volume drag sends one per step - the glass grew a pale halo
     * round its edges (2026-12-06). Waited out here rather than skipped, so
     * the last frame of a change always goes. */
    static int64_t s_sent_us;
    const int64_t gap_us = esp_timer_get_time() - s_sent_us;
    if (gap_us < TFT_FRAME_MIN_INTERVAL_US) {
        vTaskDelay(pdMS_TO_TICKS((TFT_FRAME_MIN_INTERVAL_US - gap_us + 999) / 1000));
    }
    s_sent_us = esp_timer_get_time();
    /* Full-width strips top down, the first from row 0 - the only order this
     * controller takes in QSPI mode - each through the band buffer in
     * internal RAM. Straight out of PSRAM the DMA ran dry once the Wi-Fi was
     * up ("DMA TX underflow"); left to the SPI driver to copy, every queued
     * piece held a copy of its own and the boot ran out of internal RAM. */
    const int rows = (TFT_WIDTH * LCD_DRAW_LINES) / TFT_NATIVE_WIDTH;
    for (int y = 0; y < TFT_NATIVE_HEIGHT; y += rows) {
        const int end = (y + rows < TFT_NATIVE_HEIGHT) ? y + rows : TFT_NATIVE_HEIGHT;
        memcpy(s_draw_buffer, s_frame + (size_t)y * TFT_NATIVE_WIDTH,
               (size_t)(end - y) * TFT_NATIVE_WIDTH * sizeof(uint16_t));
        if (esp_lcd_panel_draw_bitmap(s_panel, 0, y, TFT_NATIVE_WIDTH, end, s_draw_buffer) !=
                ESP_OK ||
            xSemaphoreTake(s_lcd_transfer_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
            ESP_LOGE(TAG, "send frame failed at row %d", y);
            return;
        }
    }
#endif
}

/* A band out of s_draw_buffer, already in wire order: to the panel, or into
 * the frame on a panel that keeps one. */
static esp_err_t board_display_band(int x1, int y1, int x2, int y2)
{
#if TFT_SHADOW_FRAME
    board_frame_put(x1, y1, x2, y2, s_draw_buffer, false);
    return ESP_OK;
#else
    ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(s_panel, x1, y1, x2, y2, s_draw_buffer), TAG,
                        "draw display band failed");
    if (LCD_WAIT_FOR_TRANSFER &&
        xSemaphoreTake(s_lcd_transfer_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(TAG, "timed out waiting for LCD DMA transfer");
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
#endif
}

static esp_err_t board_display_send(int x1, int y1, int x2, int y2, const uint16_t *pixels)
{
#if TFT_SHADOW_FRAME
    board_frame_put(x1, y1, x2, y2, pixels, false);
    board_display_present();
    return ESP_OK;
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(s_panel, x1, y1, x2, y2, pixels), TAG,
                        "draw display rectangle failed");
    if (LCD_WAIT_FOR_TRANSFER &&
        xSemaphoreTake(s_lcd_transfer_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(TAG, "timed out waiting for LCD DMA transfer");
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

esp_err_t board_display_draw_wire(int x1, int y1, int x2, int y2, const uint16_t *pixels)
{
    if (s_panel == NULL || pixels == NULL || x1 < 0 || y1 < 0 || x2 <= x1 || y2 <= y1 ||
        x2 > TFT_WIDTH || y2 > TFT_HEIGHT) {
        return ESP_ERR_INVALID_ARG;
    }
#if TFT_PIXEL_WIRE_BYTES > 2
    /* A panel that takes 18-bit colour has its driver convert every pixel
     * into a buffer of its own before the transfer - a buffer sized for one
     * band of LCD_DRAW_LINES rows, and written with no check of the size.
     * The screensaver's clock, a 288 x 130 block on the 480 px panel handed
     * over in one call, ran a hundred kilobytes past it into the heap; the
     * network task died of it, every time the clock came up. So on such a
     * panel the rectangle goes in bands of as many rows as that buffer
     * holds at this width, each waited for, since the driver has the one
     * buffer. */
    const int width = x2 - x1;
    int rows = (TFT_WIDTH * LCD_DRAW_LINES) / width;
    if (rows < 1) rows = 1;
    for (int y = y1; y < y2; y += rows) {
        const int end = (y2 - y) < rows ? y2 : y + rows;
        ESP_RETURN_ON_ERROR(board_display_send(x1, y, x2, end, pixels + (y - y1) * width), TAG,
                            "band");
    }
    return ESP_OK;
#else
    /* One call, however big: esp_lcd splits it into bus-sized transactions
     * itself and keeps CS held between them, so the panel sees one write of
     * the whole rectangle, and the done callback fires once, at the end. */
    return board_display_send(x1, y1, x2, y2, pixels);
#endif
}

void board_display_to_wire(uint16_t *pixels, size_t count)
{
    if (!TFT_PIXEL_BYTE_SWAP || pixels == NULL) return;
    for (size_t index = 0; index < count; ++index) {
        pixels[index] = __builtin_bswap16(pixels[index]);
    }
}

esp_err_t board_display_fill(int x1, int y1, int x2, int y2, uint16_t wire_colour)
{
    if (s_panel == NULL || x1 < 0 || y1 < 0 || x2 <= x1 || y2 <= y1 || x2 > TFT_WIDTH ||
        y2 > TFT_HEIGHT) {
        return ESP_ERR_INVALID_ARG;
    }
    const int width = x2 - x1;
    /* As many rows as the band buffer holds at this width, not a fixed
     * count: a fill is usually a thin strip, and one band per call is the
     * whole cost. */
    const int rows_per_band = (TFT_WIDTH * LCD_DRAW_LINES) / width;
    int filled = 0;
    for (int y = y1; y < y2; y += rows_per_band) {
        const int lines = (y2 - y) < rows_per_band ? (y2 - y) : rows_per_band;
        const int count = width * lines;
        if (count > filled) {
            for (int index = filled; index < count; ++index) s_draw_buffer[index] = wire_colour;
            filled = count;
        }
        ESP_RETURN_ON_ERROR(board_display_band(x1, y, x2, y + lines), TAG,
                            "fill display rectangle failed");
    }
    board_display_present();
    return ESP_OK;
}

esp_err_t board_display_draw_rgb565(int x1, int y1, int x2, int y2, const uint16_t *pixels)
{
    if (s_panel == NULL || pixels == NULL || x1 < 0 || y1 < 0 || x2 <= x1 || y2 <= y1 ||
        x2 > TFT_WIDTH || y2 > TFT_HEIGHT) {
        return ESP_ERR_INVALID_ARG;
    }

    const int width = x2 - x1;
    for (int y = y1; y < y2; y += LCD_DRAW_LINES) {
        const int lines = (y2 - y) < LCD_DRAW_LINES ? (y2 - y) : LCD_DRAW_LINES;
        /* The band is one contiguous run of the source: LVGL hands over the
         * area packed, row after row, so the band starts `(y - y1) * width`
         * pixels in and runs for `width * lines`. This used to work out a
         * source row and column for every pixel with a division and a
         * modulo, and on this core, at this optimisation level, that pair is
         * a library call - the copy cost more than the transfer, and a frame
         * of the screensaver's block took 87 ms with the bus idle most of it. */
        const uint16_t *source = pixels + (y - y1) * width;
        const int count = width * lines;
        if (TFT_PIXEL_BYTE_SWAP) {
            /* The 16-bit panels want the two bytes the other way round on
             * the wire; a converting driver reads the buffer as native
             * uint16_t and would take a swapped pixel as a different
             * colour. Constant per build, so the other arm is compiled away. */
            for (int index = 0; index < count; ++index) {
                s_draw_buffer[index] = __builtin_bswap16(source[index]);
            }
        } else {
            memcpy(s_draw_buffer, source, (size_t)count * sizeof(uint16_t));
        }
        ESP_RETURN_ON_ERROR(board_display_band(x1, y, x2, y + lines), TAG,
                            "draw display rectangle failed");
    }
    return ESP_OK;
}

/* The splash replaces the solid fill this used to draw, and keeps its job: a
 * picture on the panel proves the SPI link, the panel init and the backlight
 * as well as a flat colour did, and it stays up until ui_init() builds the
 * LVGL screens a second or two later.
 *
 * Decoded a band at a time straight into the band buffer the DMA sends from,
 * byte-swapped there for the panels that want it, so the picture needs no
 * buffer of its own - the runs arrive in raster order, which is the order the
 * bands are drawn in. It used to go through a second band-sized buffer kept
 * for this alone: 12.8 KB of internal RAM held for the whole run of the
 * firmware to draw one picture at boot. */
static esp_err_t board_display_splash(void)
{
    size_t pair = 0;
    uint16_t remaining = 0;
    uint16_t colour = 0;

    for (int y = 0; y < TFT_HEIGHT; y += LCD_DRAW_LINES) {
        const int y_end = (y + LCD_DRAW_LINES < TFT_HEIGHT) ?
                              y + LCD_DRAW_LINES : TFT_HEIGHT;
        const size_t count = (size_t)TFT_WIDTH * (size_t)(y_end - y);
        for (size_t index = 0; index < count; ++index) {
            if (remaining == 0) {
                if (pair >= boot_splash_rle_pairs) {
                    ESP_LOGE(TAG, "boot splash ran out of runs at row %d", y);
                    return ESP_ERR_INVALID_SIZE;
                }
                remaining = boot_splash_rle[pair * 2U];
                colour = boot_splash_rle[pair * 2U + 1U];
                ++pair;
            }
            s_draw_buffer[index] = TFT_PIXEL_BYTE_SWAP ? __builtin_bswap16(colour) : colour;
            --remaining;
        }
        ESP_RETURN_ON_ERROR(board_display_band(0, y, TFT_WIDTH, y_end), TAG,
                            "draw boot splash failed");
    }
    board_display_present();
    return ESP_OK;
}

static esp_err_t board_display_init(bool flip_vertical, bool flip_horizontal, bool invert_colors)
{
    s_lcd_transfer_done = xSemaphoreCreateBinary();
    if (s_lcd_transfer_done == NULL) {
        return ESP_ERR_NO_MEM;
    }

#if TFT_SHADOW_FRAME
    s_frame = heap_caps_aligned_calloc(BOARD_DISPLAY_WIRE_ALIGN,
                                       (size_t)TFT_NATIVE_WIDTH * TFT_NATIVE_HEIGHT,
                                       sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    if (s_frame == NULL) {
        ESP_LOGE(TAG, "no PSRAM for the display frame");
        return ESP_ERR_NO_MEM;
    }
    // Four data lines on the board's own pins; nothing here is a wiring choice.
    const spi_bus_config_t bus_config = {
        .sclk_io_num = TFT_QSPI_SCLK_GPIO,
        .data0_io_num = TFT_QSPI_D0_GPIO,
        .data1_io_num = TFT_QSPI_D1_GPIO,
        .data2_io_num = TFT_QSPI_D2_GPIO,
        .data3_io_num = TFT_QSPI_D3_GPIO,
        // One strip of board_display_present().
        .max_transfer_sz = TFT_WIDTH * LCD_DRAW_LINES * sizeof(uint16_t),
        .flags = SPICOMMON_BUSFLAG_QUAD,
    };
#else
    const spi_bus_config_t bus_config = {
        .sclk_io_num = wiring()->spi2_sclk,
        .mosi_io_num = wiring()->spi2_mosi,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        /* What leaves the chip, not what this file holds: a band is handed
         * over as RGB565, and on a panel that takes 18-bit colour the driver
         * expands every pixel to three bytes before the transfer. Sizing this
         * from sizeof(uint16_t) would cut such a transfer in half. */
        .max_transfer_sz = TFT_WIDTH * LCD_DRAW_LINES * TFT_PIXEL_WIRE_BYTES,
    };
#endif
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus_config, SPI_DMA_CH_AUTO), TAG,
                        "initialize LCD SPI bus failed");

    esp_lcd_panel_io_handle_t io_handle = NULL;
#if TFT_SHADOW_FRAME
    /* QSPI: the command goes as a 32-bit word with the opcode inside it, so
     * there is no D/C line, and the controller wants mode 3. */
    const esp_lcd_panel_io_spi_config_t io_config = {
        .cs_gpio_num = wiring()->tft_cs,
        .dc_gpio_num = -1,
        .spi_mode = 3,
        .pclk_hz = DISPLAY_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 4,
        .on_color_trans_done = board_lcd_color_transfer_done,
        .user_ctx = s_lcd_transfer_done,
        .lcd_cmd_bits = 32,
        .lcd_param_bits = 8,
        .flags.quad_mode = 1,
    };
#else
    const esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = wiring()->tft_dc,
        .cs_gpio_num = wiring()->tft_cs,
        .pclk_hz = DISPLAY_PIXEL_CLOCK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 4,
        .on_color_trans_done = board_lcd_color_transfer_done,
        .user_ctx = s_lcd_transfer_done,
        /* A colour buffer that lives in PSRAM goes to the DMA as it is, in
         * bus-sized chunks, instead of being copied into internal RAM first -
         * which for the screensaver's 128 KB bitmap there is no room to do.
         * See board_display_draw_wire(). */
        .flags.psram_dma_direct = 1,
    };
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST,
                                                  &io_config, &io_handle), TAG,
                        "create LCD SPI I/O failed");
    /* The panel's lines at the weakest drive (GPIO_DRIVE_CAP_0). At the
     * default the edges of a 40 MHz clock and of the burst of commands every
     * redraw sends couple into the audio: a PCM5102 on the bench clicked while
     * the screen was lit - none with it dark, none at 100 % backlight either,
     * so not the PWM - and clicked more while the volume was being changed,
     * which redraws. Softer edges and the ten-row bands in
     * board_display_profile.h together made it quiet; each alone did not. One
     * step down still left a click every five or ten minutes, the weakest
     * none. The picture stays clean at 40 MHz on every panel there is a
     * firmware for, seen on the bench on 2026-10-11: ST7789 320x240 (also with
     * the wires 10 cm longer) and 320x170, ILI9341 320x240, ST7796S 480x320
     * and ILI9488 480x320. A user's ILI9488 module did not hold it, so that
     * profile asks for the default back (DISPLAY_PIN_DRIVE). The same remedy
     * as the PCM1808's master clock, which at full drive jammed the Wi-Fi. */
    {
#if TFT_SHADOW_FRAME
        const int lines[] = {TFT_QSPI_SCLK_GPIO, TFT_QSPI_D0_GPIO, TFT_QSPI_D1_GPIO,
                             TFT_QSPI_D2_GPIO,   TFT_QSPI_D3_GPIO, wiring()->tft_cs};
#else
        const int lines[] = {wiring()->spi2_sclk, wiring()->spi2_mosi, wiring()->tft_dc,
                             wiring()->tft_cs};
#endif
        for (size_t index = 0; index < sizeof(lines) / sizeof(lines[0]); ++index) {
            if (lines[index] >= 0) {
                (void)gpio_set_drive_capability(lines[index],
                                                (gpio_drive_cap_t)DISPLAY_PIN_DRIVE);
            }
        }
    }

    /* Which controller answers here is the one thing this file does not know:
     * board_panel_create() lives in display/<part>.c and is the only code that
     * names a vendor driver. What follows it is MADCTL, the same register on
     * every panel in the catalogue. */
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(board_panel_create(io_handle, &panel), TAG,
                        "create " BOARD_PANEL_NAME " panel failed");
#if TFT_SHADOW_FRAME
    // No turn, no window and no scroll in the controller: see TFT_SHADOW_FRAME.
    s_panel = panel;
    s_panel_io = io_handle;
#else
    ESP_RETURN_ON_ERROR(esp_lcd_panel_swap_xy(panel, TFT_SWAP_XY), TAG,
                        "set landscape rotation failed");
    /* Where the glass sits in the controller's memory; zero on every module
     * that uses all of it. The driver adds it to each window it addresses,
     * after the swap, so the numbers are in the screen's own axes. */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_set_gap(panel, TFT_X_GAP, TFT_Y_GAP), TAG,
                        "set panel gap failed");
    s_panel = panel;
    s_panel_io = io_handle;
    /* The whole frame is the scroll area - no fixed band at either end - so
     * board_display_scroll() can move everything on the glass. A plain DCS
     * command every controller in the catalogue answers, sent past the
     * vendor driver, which has no call for it. */
    const uint8_t scroll_area[6] = {0, 0, (uint8_t)(BOARD_SCROLL_ROWS >> 8),
                                    (uint8_t)(BOARD_SCROLL_ROWS & 0xFF), 0, 0};
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io_handle, 0x33, scroll_area, sizeof(scroll_area)),
                        TAG, "define scroll area failed");
    ESP_RETURN_ON_ERROR(board_display_scroll(0), TAG, "reset scroll failed");
#endif
    /* Before the splash, and through the same call the settings screen uses:
     * the baseline mirror and the user's two switches compose in exactly one
     * place, and the picture is written under the mapping it will be read
     * back through. Mirroring after it is drawn would not move it - see
     * board_display_set_rotation(). */
    ESP_RETURN_ON_ERROR(board_display_set_rotation(flip_vertical, flip_horizontal), TAG,
                        "set LCD mirror failed");
    ESP_RETURN_ON_ERROR(board_display_set_invert(invert_colors), TAG, "set LCD inversion failed");
#ifndef TFT_SKIP_DISPON
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "turn LCD on failed");
#endif
    return board_display_splash();
}

/* The argument order looks transposed and is not: with TFT_SWAP_XY set, MADCTL
 * has MV on, and reasoning from the datasheet suggests MX should then act on
 * the screen's vertical axis - i.e. that these two are swapped. Checked on the
 * panel 2026-08-16: both switches move the image the way their labels say. Do
 * not "fix" this without looking at the screen again.
 *
 * mirror() only touches MX/MY and leaves MV alone, so the swap_xy set at init
 * survives.
 *
 * The user's two switches compose with the panel's own baseline rather than
 * replacing it. esp_lcd_panel_mirror() sets MX/MY outright, so passing the
 * switches alone would throw away TFT_MIRROR_X/Y - the orientation the panel
 * needs before anybody touches a setting - the first time either switch moved.
 * Invisible on this board, where both are 0 and XOR changes nothing; on a panel
 * with a non-zero baseline it is the difference between a flip and a picture
 * that lands upside down and stays there.
 *
 * XOR rather than OR: a switch has to be able to turn a baseline mirror off
 * again, or the setting would only ever work in one direction. */
esp_err_t board_display_set_rotation(bool flip_vertical, bool flip_horizontal)
{
    if (s_panel == NULL) return ESP_ERR_INVALID_STATE;
#if TFT_SHADOW_FRAME
    /* Done in the turn, so the frame takes them from the next draw on: the
     * same as a mirror in the controller, which moves nothing already there. */
    board_touch_set_mirror(flip_horizontal != (bool)TFT_MIRROR_X,
                           flip_vertical != (bool)TFT_MIRROR_Y);
    s_frame_flip_x = flip_horizontal != (bool)TFT_MIRROR_X;
    s_frame_flip_y = flip_vertical != (bool)TFT_MIRROR_Y;
    return ESP_OK;
#endif
    s_scroll_flipped = TFT_WIDTH > TFT_HEIGHT ? flip_horizontal : flip_vertical;
    board_touch_set_mirror(flip_horizontal != (bool)TFT_MIRROR_X,
                           flip_vertical != (bool)TFT_MIRROR_Y);
    const bool mirror_x =
        (flip_horizontal != (bool)TFT_MIRROR_X) != (bool)TFT_PANEL_MIRRORS_X;
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(s_panel, mirror_x,
                                             flip_vertical != (bool)TFT_MIRROR_Y),
                        TAG, "mirror failed");
    /* The window moves with the mirror, which reads the controller from its
     * other end: see TFT_Y_GAP_FLIPPED. */
    return esp_lcd_panel_set_gap(s_panel, flip_horizontal ? TFT_X_GAP_FLIPPED : TFT_X_GAP,
                                 flip_vertical ? TFT_Y_GAP_FLIPPED : TFT_Y_GAP);
}

/* XOR with the profile's baseline for the same reason as the mirrors: the
 * switch must be able to undo a baseline INVON as well as add one. */
esp_err_t board_display_set_invert(bool invert_colors)
{
    if (s_panel == NULL) return ESP_ERR_INVALID_STATE;
    return esp_lcd_panel_invert_color(s_panel, invert_colors != (TFT_INVERT_COLOR != 0));
}

esp_err_t board_display_scroll(int offset)
{
    if (s_panel_io == NULL) return ESP_ERR_INVALID_STATE;
#if TFT_SHADOW_FRAME
    // The controller scrolls along its own rows, which are the screen's columns.
    (void)offset;
    return ESP_OK;
#endif
    const int rows = BOARD_SCROLL_ROWS;
    /* The register names the memory row shown first, so moving the picture
     * forward by `offset` means starting `offset` rows earlier - unless the
     * memory is mirrored along this axis, when it is the other way round. */
    const bool reversed = (bool)TFT_SCROLL_REVERSED != s_scroll_flipped;
    int start = reversed ? offset : -offset;
    start %= rows;
    if (start < 0) start += rows;
    const uint8_t param[2] = {(uint8_t)(start >> 8), (uint8_t)(start & 0xFF)};
    return esp_lcd_panel_io_tx_param(s_panel_io, 0x37, param, sizeof(param));
}

/* The switch that feeds everything outside the module - see
 * peripheral_power in the wiring. A board without one keeps its
 * peripherals fed and these are no-ops, which is why the calls are
 * unconditional at their sites. */
void board_peripheral_power(bool on)
{
    const int8_t pin = wiring()->peripheral_power;
    if (pin < 0) return;
    const int on_level = wiring()->peripheral_power_on_level;
    const int level = on ? on_level : !on_level;
    /* A pin held from a previous sleep refuses to change level until the
     * hold is lifted, and coming out of deep sleep is exactly when that
     * matters: the hold survives the wake. */
    (void)gpio_hold_dis(pin);
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&config);
    (void)gpio_set_level(pin, level);
    /* The pin and its level, not just the word: a user whose GPIO stayed put
     * had a log that said "on" and no way to see which pin that was - the
     * flasher's description, not his board_options.h, chose it (2026-12-06). */
    ESP_LOGI(TAG, "peripheral power %s (GPIO %d at %d)", on ? "on" : "off", (int)pin, level);
    if (on) {
        /* Rails settle, and the panel and the card want a moment before
         * their first transaction. */
        vTaskDelay(pdMS_TO_TICKS(PERIPHERAL_POWER_SETTLE_MS));
    }
}

/* The remote can wake the board only when its receiver is on an RTC pin too
 * - and on the always-on 3.3 V, which no wiring can check. */
static bool board_remote_wakes(void)
{
    const int8_t pin = wiring()->ir_receiver;
    return pin >= 0 && pin < SOC_RTCIO_PIN_COUNT;
}

// The sleep button, on a pad that can wake the chip.
static bool board_button_wakes(void)
{
    const int8_t pin = wiring()->button_sleep;
    return pin >= 0 && pin < SOC_RTCIO_PIN_COUNT;
}

/* Only an RTC-capable pad can wake the chip - on the S3 that is GPIO 0-21 -
 * and a board that cannot wake must not sleep, or the only way back is the
 * reset button. F1 - the sleep button on this board - was moved onto such a
 * pin on the bench for exactly that.
 *
 * Either way back will do: the button, or the remote's receiver. A board
 * wired with a receiver and no buttons used to refuse the sleep its own
 * remote asked for, although the remote was what would have woken it. */
bool board_deep_sleep_supported(void)
{
    return board_button_wakes() || board_remote_wakes();
}

/* The encoder's button, on a pad that can wake the chip. A wake source only
 * for a sleep nobody asked for - see board_deep_sleep_cold() - where it is the
 * way back that cannot be lost; everywhere else a knock on the knob in the
 * dark would switch the radio on. */
static bool board_encoder_button_wakes(void)
{
    const int8_t pin = wiring()->encoder_button;
    return pin >= 0 && pin < SOC_RTCIO_PIN_COUNT;
}

/* Kept through the sleeps that follow a cold one - an infrared wake slept
 * through, the alarm's hops - and dropped by any sleep the user asked for. */
static RTC_DATA_ATTR bool s_encoder_wakes;

bool board_deep_sleep_sure_wake(void)
{
    return board_button_wakes() || board_encoder_button_wakes() ||
           (board_remote_wakes() && remote_control_power_bound());
}

/* The wake sources, armed the same way on both paths into the sleep: the
 * button's pull-up has to be the RTC pad's own - the digital pad's is gone the
 * instant the chip sleeps, and the input would float and wake on noise - and
 * the timer is only armed when the alarm asked for one. */
static void board_arm_wake_sources(uint32_t wake_after_seconds)
{
    uint64_t mask = 0U;
    if (board_button_wakes()) {
        const gpio_num_t button = (gpio_num_t)wiring()->button_sleep;
        (void)rtc_gpio_pullup_en(button);
        (void)rtc_gpio_pulldown_dis(button);
        mask |= 1ULL << button;
    }
    if (s_encoder_wakes && board_encoder_button_wakes()) {
        const gpio_num_t knob = (gpio_num_t)wiring()->encoder_button;
        (void)rtc_gpio_pullup_en(knob);
        (void)rtc_gpio_pulldown_dis(knob);
        mask |= 1ULL << knob;
    }
    if (board_remote_wakes()) {
        /* The receiver's output idles high and drops for every mark, so the
         * first mark of any frame from any remote wakes the chip; whether it
         * was our Power key is settled by the boot that follows, in
         * remote_control_wake_check(). */
        const gpio_num_t receiver = (gpio_num_t)wiring()->ir_receiver;
        (void)rtc_gpio_pullup_en(receiver);
        (void)rtc_gpio_pulldown_dis(receiver);
        mask |= 1ULL << receiver;
        /* And the stub that reads the rest of that frame before the boot -
         * and, knowing Power's frame, sleeps on through anything else. */
        uint32_t power_bits = 0U;
        const bool power = remote_control_power_frame(&power_bits);
        ir_wake_stub_arm(power ? &power_bits : NULL, wake_after_seconds > 0U);
    }
    /* None at all on a board with neither: it sleeps on the sleep timer or
     * the switch-off alarm all the same, and wakes on the alarm's timer, the
     * reset button or the power (asked for by Ден, 2026-10-31). */
    if (mask != 0U) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(
            esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW));
    }
    if (wake_after_seconds > 0U) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(
            esp_sleep_enable_timer_wakeup((uint64_t)wake_after_seconds * 1000000ULL));
        ESP_LOGW(TAG, "waking in %u s for the alarm", (unsigned int)wake_after_seconds);
    }
}

bool board_woke_by_remote(void)
{
    if (!board_remote_wakes()) return false;
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return false;
    const uint64_t pins = esp_sleep_get_ext1_wakeup_status();
    /* The button wins a tie: a finger on it is a wish to wake, whatever the
     * receiver saw at the same moment. */
    const int8_t button = wiring()->button_sleep;
    if (button >= 0 && (pins & (1ULL << button))) return false;
    const int8_t knob = wiring()->encoder_button;
    if (s_encoder_wakes && knob >= 0 && (pins & (1ULL << knob))) return false;
    return (pins & (1ULL << wiring()->ir_receiver)) != 0U;
}

void board_deep_sleep_again(uint32_t wake_after_seconds)
{
    /* Nothing to shut down: this is a board that woke on the timer, found the
     * alarm still far off and never initialised anything. The peripheral rail
     * is where the previous sleep left it, held low across the wake. */
    board_arm_wake_sources(wake_after_seconds);
    ESP_LOGW(TAG, "back to deep sleep");
    esp_deep_sleep_start();
}

/* The backlight's pin held low through the sleep - see board_deep_sleep().
 * `pwm` says whether the LED controller drives it now: not on a board the
 * power has just come back to, where nothing has been set up yet. */
static void board_backlight_hold_off(bool pwm)
{
    const int8_t backlight = wiring()->tft_backlight;
    if (backlight < 0) return;
    if (pwm) (void)ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0U);
    const gpio_config_t low = {
        .pin_bit_mask = 1ULL << backlight,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&low);
    (void)gpio_set_level(backlight, 0);
    (void)gpio_hold_en(backlight);
    gpio_deep_sleep_hold_en();
}

void board_deep_sleep_cold(uint32_t wake_after_seconds, bool encoder_wakes)
{
    s_encoder_wakes = encoder_wakes;
    /* The panel's light too: with nobody driving its pin, a module's own
     * pull-up lit an empty panel all night on the bench. */
    board_backlight_hold_off(false);
    /* Off from the first moment the firmware owns the pin: until then the
     * switch is wherever its own pull leaves it, which only a resistor on
     * the board can decide. */
    board_peripheral_power(false);
    if (wiring()->peripheral_power >= 0) {
        (void)gpio_hold_en(wiring()->peripheral_power);
        gpio_deep_sleep_hold_en();
    }
    board_deep_sleep_again(wake_after_seconds);
}

void board_deep_sleep(uint32_t wake_after_seconds)
{
    s_encoder_wakes = false;
    if (!board_deep_sleep_supported()) {
        ESP_LOGW(TAG, "deep sleep with no button or receiver to wake it: reset or power brings it back");
    }
    /* The screen first, because it is the one part of this the user sees:
     * the panel going dark is the acknowledgement that the hold registered,
     * and everything below takes a moment. */
    (void)board_backlight_set(0);
    /* And then the glass itself black. Nothing here cuts the panel's power -
     * only a board with a peripheral switch does - so whatever it last showed
     * stays in its memory through the whole sleep, and with the backlight off
     * a faint picture is what is left to look at on a dark screen. Painted
     * after the backlight goes, so the fill (about 60 ms) is never seen, and
     * from the task that draws: nothing else is sending to the panel. */
    (void)board_display_fill(0, 0, TFT_WIDTH, TFT_HEIGHT, 0U);
    /* Duty 0 is a low pin only while the chip is awake. Asleep, a pad nobody
     * holds is let go, and the backlight input decides its own level: a
     * user's module glowed faintly all night on 0.5 V - a MOSFET gate pulled
     * up to 3.3 V through 10 k on one module, a bipolar base on another, and
     * a voltage on the bare pin with the panel unplugged. Taken off the PWM
     * and held low by the chip's own driver, the way the peripheral switch
     * below is, it stays at 0 V on any module; board_backlight_init() lifts
     * the hold. (On 47 or 48, which sleep unpowered, no hold can help.) */
    board_backlight_hold_off(true);
    /* Playback has already been stopped by the caller; this is the belt to
     * that braces, because the rail under the amplifier is about to go. */
    board_amp_drive(false);
    board_peripheral_power(false);
    if (wiring()->peripheral_power >= 0) {
        /* Held, or the level is lost the instant the chip sleeps and
         * everything powers back up in the dark. Both calls are needed: the
         * first pins the pad, the second keeps digital pads pinned across
         * deep sleep. */
        (void)gpio_hold_en(wiring()->peripheral_power);
        gpio_deep_sleep_hold_en();
    }

    /* Waiting the button out: armed while it is still down, the chip wakes
     * from the very press that sent it to sleep. Bounded, because a button
     * that reads as stuck must not strand the board awake with its screen
     * off - sleeping and waking at once is still better than that. */
    if (board_button_wakes()) {
        for (int waited_ms = 0; waited_ms < BOARD_SLEEP_RELEASE_WAIT_MS; waited_ms += 20) {
            if (gpio_get_level(wiring()->button_sleep) != 0) break;
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    /* The same for the remote: a Power key still held sends a repeat frame
     * every 110 ms, and the first of them would wake the chip as it went
     * down. The line is taken as quiet once it has idled high for a quarter
     * of a second - two repeat periods - within the same bound. */
    if (board_remote_wakes()) {
        int quiet_ms = 0;
        for (int waited_ms = 0; waited_ms < BOARD_SLEEP_RELEASE_WAIT_MS && quiet_ms < 250;
             waited_ms += 10) {
            quiet_ms = gpio_get_level(wiring()->ir_receiver) != 0 ? quiet_ms + 10 : 0;
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    board_arm_wake_sources(wake_after_seconds);
    ESP_LOGW(TAG, "entering deep sleep");
    esp_deep_sleep_start();
}

#ifdef BOARD_RGB_LED_OFF_GPIO
/* A DevKit's own RGB LED is a WS2812 on one pin, and it comes up lit - white,
 * from whatever the pin did while the chip booted - and stays lit until a data
 * frame tells it otherwise: one pixel, 24 bits of zero, then a pause. A build
 * option and no part of the wiring: it is a property of the module the board
 * sits on, not of the board. */
static void board_rgb_led_off(void)
{
    const gpio_num_t pin = (gpio_num_t)BOARD_RGB_LED_OFF_GPIO;
    rmt_channel_handle_t channel = NULL;
    rmt_encoder_handle_t encoder = NULL;
    const rmt_tx_channel_config_t config = {
        .gpio_num = pin,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10000000,  // 0.1 us a tick
        .mem_block_symbols = 64,
        .trans_queue_depth = 1,
    };
    const rmt_copy_encoder_config_t copy = {};
    if (rmt_new_tx_channel(&config, &channel) != ESP_OK ||
        rmt_new_copy_encoder(&copy, &encoder) != ESP_OK) {
        ESP_LOGW(TAG, "the RGB LED on GPIO %d could not be turned off", (int)pin);
        if (channel != NULL) (void)rmt_del_channel(channel);
        return;
    }
    // A zero is 0.4 us high and 0.85 us low; 80 us low after the pixel latches it.
    rmt_symbol_word_t symbols[25];
    for (int bit = 0; bit < 24; ++bit) {
        symbols[bit] = (rmt_symbol_word_t){.level0 = 1, .duration0 = 4, .level1 = 0, .duration1 = 9};
    }
    symbols[24] = (rmt_symbol_word_t){.level0 = 0, .duration0 = 400, .level1 = 0, .duration1 = 400};
    const rmt_transmit_config_t transmit = {.loop_count = 0};
    (void)rmt_enable(channel);
    (void)rmt_transmit(channel, encoder, symbols, sizeof(symbols), &transmit);
    (void)rmt_tx_wait_all_done(channel, 100);
    (void)rmt_disable(channel);
    (void)rmt_del_encoder(encoder);
    (void)rmt_del_channel(channel);
    (void)gpio_reset_pin(pin);
    (void)gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    (void)gpio_set_level(pin, 0);
    ESP_LOGI(TAG, "the RGB LED on GPIO %d is off", (int)pin);
}
#endif

esp_err_t board_init(bool flip_vertical, bool flip_horizontal, bool invert_colors, bool dark)
{
    ESP_LOGI(TAG, "initializing input, PWM backlight, I2S and " BOARD_PANEL_NAME);
    /* Before any of them is addressed, and before the hold from a previous
     * deep sleep would keep them dark. */
    board_peripheral_power(true);
#ifdef BOARD_RGB_LED_OFF_GPIO
    board_rgb_led_off();
#endif
    ws_init();
    ESP_RETURN_ON_ERROR(board_input_init(), TAG, "configure input GPIOs failed");
    /* Not fatal: a receiver that will not come up costs the remote, not the
     * radio. The table is loaded before the receiver is listening, so the
     * first key after boot is already a key. */
    if (board_has_ir() && (remote_control_init() != ESP_OK || ir_receiver_init() != ESP_OK)) {
        ESP_LOGW(TAG, "the infrared receiver did not start");
    }
    ESP_RETURN_ON_ERROR(board_backlight_init(), TAG, "initialize backlight failed");
    ESP_RETURN_ON_ERROR(board_audio_init(), TAG, "initialize " BOARD_DAC_NAME " I2S output failed");
    ESP_RETURN_ON_ERROR(board_display_init(flip_vertical, flip_horizontal, invert_colors), TAG,
                        "initialize " BOARD_PANEL_NAME " failed");
    ESP_RETURN_ON_ERROR(board_backlight_set(dark ? 0 : 50), TAG,
                        "set initial backlight failed");
    ESP_LOGI(TAG, "board initialized; display shows the boot splash%s",
             dark ? " behind a dark backlight" : "");
    return ESP_OK;
}
