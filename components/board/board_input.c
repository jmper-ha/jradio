#include <stddef.h>

#include "board_input.h"

#define BOARD_INPUT_LONG_PRESS_MS 800U

/* The software contact filter, kept outside the ESP_PLATFORM guard below so
 * the host build checks the relation between the two: a level must hold for
 * INPUT_DEBOUNCE_MS across polls INPUT_POLL_MS apart to count, and the encoder
 * is sampled at the same interval for want of an interrupt line. */
#define INPUT_POLL_MS 5
#define INPUT_DEBOUNCE_MS 25
/* The sample count below is an integer division, so a window that is not a
 * whole number of polls would silently filter less than it claims. */
_Static_assert(INPUT_DEBOUNCE_MS % INPUT_POLL_MS == 0 &&
                   INPUT_DEBOUNCE_MS / INPUT_POLL_MS >= 2,
               "debounce window must be at least two whole poll intervals");

void board_button_gesture_init(board_button_gesture_t *gesture)
{
    if (gesture != NULL) *gesture = (board_button_gesture_t){0};
}

board_input_action_t board_button_gesture_update(board_button_gesture_t *gesture, bool pressed,
                                                 uint32_t elapsed_ms,
                                                 board_input_action_t click,
                                                 board_input_action_t hold)
{
    if (gesture == NULL) return BOARD_INPUT_ACTION_NONE;
    if (!pressed) {
        const board_input_action_t action =
            gesture->pressed && !gesture->long_sent && !gesture->turned ? click
                                                                        : BOARD_INPUT_ACTION_NONE;
        *gesture = (board_button_gesture_t){0};
        return action;
    }
    if (!gesture->pressed) {
        gesture->pressed = true;
        gesture->held_ms = 0U;
        gesture->long_sent = false;
        gesture->turned = false;
        return BOARD_INPUT_ACTION_NONE;
    }
    if (gesture->long_sent || gesture->turned) return BOARD_INPUT_ACTION_NONE;
    gesture->held_ms += elapsed_ms;
    if (gesture->held_ms >= BOARD_INPUT_LONG_PRESS_MS) {
        gesture->long_sent = true;
        return hold;
    }
    return BOARD_INPUT_ACTION_NONE;
}

board_input_action_t board_button_gesture_turn(board_button_gesture_t *gesture,
                                               board_input_action_t step,
                                               board_input_action_t turn)
{
    if (gesture == NULL || !gesture->pressed || gesture->long_sent) return step;
    if (gesture->turned) return BOARD_INPUT_ACTION_NONE;
    gesture->turned = true;
    return turn;
}

void board_button_repeat_init(board_button_repeat_t *repeat)
{
    if (repeat != NULL) *repeat = (board_button_repeat_t){0};
}

bool board_button_repeat_update(board_button_repeat_t *repeat, bool pressed, uint32_t elapsed_ms)
{
    if (repeat == NULL) return false;
    if (!pressed) {
        *repeat = (board_button_repeat_t){0};
        return false;
    }
    if (!repeat->pressed) {
        repeat->pressed = true;
        repeat->held_ms = 0U;
        repeat->next_ms = BOARD_BUTTON_REPEAT_DELAY_MS;
        return true;
    }
    repeat->held_ms += elapsed_ms;
    if (repeat->held_ms < repeat->next_ms) return false;
    repeat->next_ms += repeat->held_ms >= BOARD_BUTTON_REPEAT_FAST_AFTER_MS
                           ? BOARD_BUTTON_REPEAT_FAST_MS
                           : BOARD_BUTTON_REPEAT_SLOW_MS;
    return true;
}

#ifdef ESP_PLATFORM
#include "board_config.h"
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_log.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define INPUT_DEBOUNCE_SAMPLES (INPUT_DEBOUNCE_MS / INPUT_POLL_MS)
#define INPUT_QUEUE_LENGTH 16

typedef struct {
    int gpio_num;
    board_input_action_t action;
    /* NONE for a button read as a plain edge; anything else makes this
     * channel tell a click from a hold and report that on the hold. */
    board_input_action_t hold_action;
    board_input_debouncer_t debouncer;
    board_button_gesture_t gesture;
} board_input_channel_t;

static const char *TAG = "input";
static QueueHandle_t s_event_queue;
/* The pins are filled in by board_input_init() out of the wiring, which is
 * read at boot and not known to the compiler. */
static board_input_channel_t s_channels[] = {
    {.gpio_num = BOARD_GPIO_NOT_WIRED, .action = BOARD_INPUT_ACTION_ENCODER_BUTTON,
     .hold_action = BOARD_INPUT_ACTION_ENCODER_LONG},
    {.gpio_num = BOARD_GPIO_NOT_WIRED, .action = BOARD_INPUT_ACTION_SLEEP_BUTTON,
     .hold_action = BOARD_INPUT_ACTION_SLEEP_LONG},
    {.gpio_num = BOARD_GPIO_NOT_WIRED, .action = BOARD_INPUT_ACTION_QUICK_MENU},
    {.gpio_num = BOARD_GPIO_NOT_WIRED, .action = BOARD_INPUT_ACTION_BTN_PREV},
    {.gpio_num = BOARD_GPIO_NOT_WIRED, .action = BOARD_INPUT_ACTION_BTN_NEXT},
    {.gpio_num = BOARD_GPIO_NOT_WIRED, .action = BOARD_INPUT_ACTION_ENCODER2_BUTTON,
     .hold_action = BOARD_INPUT_ACTION_ENCODER2_LONG},
};
static int s_encoder_left = BOARD_GPIO_NOT_WIRED;
static int s_encoder_right = BOARD_GPIO_NOT_WIRED;
/* Three buttons on the encoder's lines instead of the encoder: - on the left
 * line and + on the right, each debounced and repeating while held. */
static bool s_encoder_buttons;
static board_input_debouncer_t s_step_debouncers[2];
static board_button_repeat_t s_step_repeats[2];
static board_encoder_decoder_t s_encoder_decoder;
/* The encoder in hardware. Polling the two lines every 5 ms lost detents on a
 * quick turn: four transitions a detent at forty detents a second is one every
 * 6 ms, two of them fell between samples, and the software decoder threw the
 * whole detent away on the jump. The pulse counter sees every edge whenever
 * this task gets to run, and contact bounce on one line while the other holds
 * counts up and down again in quadrature, so it cancels. NULL when the
 * counter could not be set up; the software decoder then does the job as
 * before. */
static pcnt_unit_handle_t s_encoder_pcnt;
static int s_encoder_count_seen;
static int32_t s_encoder_pending;
// The second encoder, read the same way; its lines NOT_WIRED when there is none.
static int s_encoder2_left = BOARD_GPIO_NOT_WIRED;
static int s_encoder2_right = BOARD_GPIO_NOT_WIRED;
static board_encoder_decoder_t s_encoder2_decoder;
static pcnt_unit_handle_t s_encoder2_pcnt;
static int s_encoder2_count_seen;
static int32_t s_encoder2_pending;
/* Far enough out that a count never reaches them between two reads; the unit
 * accumulates across them anyway, so the count read is continuous. */
#define ENCODER_PCNT_LIMIT 30000
/* Spikes shorter than this are not edges. The counter's filter tops out a
 * little under 13 us at the APB clock; contact bounce is longer and is dealt
 * with by the quadrature counting above. */
#define ENCODER_PCNT_GLITCH_NS 10000

// Every detent goes out through here, whichever way the knob is read.
static void board_input_send_step(board_input_action_t step)
{
    // The encoder's button is the first channel.
    step = board_button_gesture_turn(&s_channels[0].gesture, step, BOARD_INPUT_ACTION_QUICK_MENU);
    if (step != BOARD_INPUT_ACTION_NONE && xQueueSend(s_event_queue, &step, 0) != pdTRUE) {
        ESP_LOGW(TAG, "input queue full; action=%d dropped", (int)step);
    }
}

// The whole detents a pulse counter has moved since the last read, positive to the right.
static int32_t board_input_counted_detents(pcnt_unit_handle_t unit, int *seen, int32_t *pending)
{
    int count = *seen;
    if (pcnt_unit_get_count(unit, &count) != ESP_OK) return 0;
    const int32_t detents = board_encoder_detents_take(pending, (int32_t)(count - *seen));
    *seen = count;
    return detents;
}

static void board_input_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();

    while (true) {
        if (s_encoder_pcnt != NULL) {
            int32_t detents = board_input_counted_detents(s_encoder_pcnt, &s_encoder_count_seen,
                                                          &s_encoder_pending);
            for (; detents != 0; detents += detents > 0 ? -1 : 1) {
                board_input_send_step(detents > 0 ? BOARD_INPUT_ACTION_ENCODER_RIGHT
                                                  : BOARD_INPUT_ACTION_ENCODER_LEFT);
            }
        }
        /* The second goes straight to the queue: a turn of it while its own
         * button is down is nothing but a turn. */
        if (s_encoder2_left != BOARD_GPIO_NOT_WIRED) {
            int32_t detents = 0;
            if (s_encoder2_pcnt != NULL) {
                detents = board_input_counted_detents(s_encoder2_pcnt, &s_encoder2_count_seen,
                                                      &s_encoder2_pending);
            } else {
                const board_input_action_t step = board_encoder_decoder_update(
                    &s_encoder2_decoder, gpio_get_level(s_encoder2_left),
                    gpio_get_level(s_encoder2_right));
                detents = step == BOARD_INPUT_ACTION_ENCODER_RIGHT  ? 1
                          : step == BOARD_INPUT_ACTION_ENCODER_LEFT ? -1
                                                                    : 0;
            }
            for (; detents != 0; detents += detents > 0 ? -1 : 1) {
                const board_input_action_t step = detents > 0 ? BOARD_INPUT_ACTION_ENCODER2_RIGHT
                                                              : BOARD_INPUT_ACTION_ENCODER2_LEFT;
                if (xQueueSend(s_event_queue, &step, 0) != pdTRUE) {
                    ESP_LOGW(TAG, "input queue full; action=%d dropped", (int)step);
                }
            }
        }
        if (s_encoder_buttons) {
            const int lines[2] = {s_encoder_left, s_encoder_right};
            const board_input_action_t steps[2] = {BOARD_INPUT_ACTION_ENCODER_LEFT,
                                                   BOARD_INPUT_ACTION_ENCODER_RIGHT};
            for (size_t index = 0U; index < 2U; ++index) {
                (void)board_input_debouncer_update(&s_step_debouncers[index],
                                                   gpio_get_level(lines[index]) == 0);
                if (board_button_repeat_update(&s_step_repeats[index],
                                               s_step_debouncers[index].stable_pressed,
                                               INPUT_POLL_MS)) {
                    board_input_send_step(steps[index]);
                }
            }
        }
        const board_input_action_t encoder_action =
            s_encoder_pcnt != NULL || s_encoder_buttons || s_encoder_left == BOARD_GPIO_NOT_WIRED
                ? BOARD_INPUT_ACTION_NONE
                : board_encoder_decoder_update(&s_encoder_decoder, gpio_get_level(s_encoder_left),
                                               gpio_get_level(s_encoder_right));
        if (encoder_action != BOARD_INPUT_ACTION_NONE) board_input_send_step(encoder_action);
        for (size_t index = 0; index < sizeof(s_channels) / sizeof(s_channels[0]); ++index) {
            board_input_channel_t *channel = &s_channels[index];
            if (channel->gpio_num == BOARD_GPIO_NOT_WIRED) continue;
            const int raw_level = gpio_get_level(channel->gpio_num);
            const bool pressed = raw_level == 0;
            // The debouncer reports a confirmed *press* and nothing else, so
            // a true return already means "just pressed" - testing the raw
            // level again would only suggest releases were handled here.
            const bool press_confirmed =
                board_input_debouncer_update(&channel->debouncer, pressed);
            // A button that has a hold of its own reads the debounced level
            // rather than the edge: that is what lets it tell a click from a
            // press that stayed down.
            const board_input_action_t generated =
                channel->hold_action != BOARD_INPUT_ACTION_NONE
                    ? board_button_gesture_update(&channel->gesture,
                                                  channel->debouncer.stable_pressed, INPUT_POLL_MS,
                                                  channel->action, channel->hold_action)
                    : (press_confirmed ? channel->action : BOARD_INPUT_ACTION_NONE);
            if (generated != BOARD_INPUT_ACTION_NONE &&
                xQueueSend(s_event_queue, &generated, 0) != pdTRUE) {
                ESP_LOGW(TAG, "input queue full; action=%d dropped", (int)generated);
            }
        }
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(INPUT_POLL_MS));
    }
}
#endif

board_input_action_t board_input_action_from_gpio(int gpio_num, int level)
{
    if (level != 0) {
        return BOARD_INPUT_ACTION_NONE;
    }

    /* A walk rather than a switch: two buttons left unwired would both be
     * case -1, which does not compile, and a switch cannot say that a line
     * matching "not wired" is no match at all. */
    static const struct {
        int gpio_num;
        board_input_action_t action;
    } lines[] = {
        {ENCODER_LEFT_GPIO, BOARD_INPUT_ACTION_ENCODER_LEFT},
        {ENCODER_RIGHT_GPIO, BOARD_INPUT_ACTION_ENCODER_RIGHT},
        {ENCODER_BUTTON_GPIO, BOARD_INPUT_ACTION_ENCODER_BUTTON},
        {BUTTON_SLEEP_GPIO, BOARD_INPUT_ACTION_SLEEP_BUTTON},
        {BUTTON_QUICK_MENU_GPIO, BOARD_INPUT_ACTION_QUICK_MENU},
        {BUTTON_PREV_GPIO, BOARD_INPUT_ACTION_BTN_PREV},
        {BUTTON_NEXT_GPIO, BOARD_INPUT_ACTION_BTN_NEXT},
    };
    if (gpio_num == BOARD_GPIO_NOT_WIRED) return BOARD_INPUT_ACTION_NONE;
    for (size_t index = 0; index < sizeof(lines) / sizeof(lines[0]); ++index) {
        if (lines[index].gpio_num == gpio_num) return lines[index].action;
    }
    return BOARD_INPUT_ACTION_NONE;
}

void board_input_debouncer_init(board_input_debouncer_t *debouncer, uint8_t required_samples)
{
    if (debouncer == NULL) {
        return;
    }

    debouncer->stable_pressed = false;
    debouncer->candidate_pressed = false;
    debouncer->candidate_samples = 0;
    debouncer->required_samples = required_samples == 0 ? 1 : required_samples;
}

void board_input_debouncer_init_from_level(board_input_debouncer_t *debouncer, int level,
                                           uint8_t required_samples)
{
    board_input_debouncer_init(debouncer, required_samples);
    if (debouncer != NULL) {
        debouncer->stable_pressed = level == 0;
        debouncer->candidate_pressed = debouncer->stable_pressed;
    }
}

bool board_input_debouncer_update(board_input_debouncer_t *debouncer, bool sampled_pressed)
{
    if (debouncer == NULL || sampled_pressed == debouncer->stable_pressed) {
        if (debouncer != NULL) {
            debouncer->candidate_samples = 0;
            debouncer->candidate_pressed = sampled_pressed;
        }
        return false;
    }

    if (sampled_pressed != debouncer->candidate_pressed) {
        debouncer->candidate_pressed = sampled_pressed;
        debouncer->candidate_samples = 1;
    } else if (debouncer->candidate_samples < debouncer->required_samples) {
        ++debouncer->candidate_samples;
    }

    if (debouncer->candidate_samples < debouncer->required_samples) {
        return false;
    }

    debouncer->stable_pressed = sampled_pressed;
    debouncer->candidate_samples = 0;
    return sampled_pressed;
}

static uint8_t board_encoder_state_from_levels(int left_level, int right_level)
{
    return (uint8_t)(((left_level != 0) << 1) | (right_level != 0));
}

void board_encoder_decoder_init(board_encoder_decoder_t *decoder, int left_level, int right_level)
{
    if (decoder == NULL) {
        return;
    }
    decoder->last_state = board_encoder_state_from_levels(left_level, right_level);
    decoder->transition_sum = 0;
}

int32_t board_encoder_detents_take(int32_t *pending, int32_t counted)
{
    if (pending == NULL) return 0;
    *pending += counted;
    /* Toward zero, so a turn that stopped short of a detent leaves its partial
     * count to be finished by the next movement - or undone by going back -
     * rather than rounded into a step nobody made. */
    const int32_t detents = *pending / 4;
    *pending -= detents * 4;
    return detents;
}

board_input_action_t board_encoder_decoder_update(board_encoder_decoder_t *decoder, int left_level,
                                                  int right_level)
{
    static const int8_t transition_delta[16] = {
        0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0,
    };

    if (decoder == NULL) {
        return BOARD_INPUT_ACTION_NONE;
    }

    const uint8_t current_state = board_encoder_state_from_levels(left_level, right_level);
    const uint8_t transition = (uint8_t)((decoder->last_state << 2) | current_state);
    const int8_t delta = transition_delta[transition];
    decoder->last_state = current_state;

    if (delta == 0) {
        if ((transition & 0x03U) != (transition >> 2)) {
            decoder->transition_sum = 0;
        }
        return BOARD_INPUT_ACTION_NONE;
    }

    decoder->transition_sum += delta;
    if (decoder->transition_sum >= 4) {
        decoder->transition_sum = 0;
        return BOARD_INPUT_ACTION_ENCODER_RIGHT;
    }
    if (decoder->transition_sum <= -4) {
        decoder->transition_sum = 0;
        return BOARD_INPUT_ACTION_ENCODER_LEFT;
    }
    return BOARD_INPUT_ACTION_NONE;
}

#ifdef ESP_PLATFORM
/* A bit for gpio_config's mask, or none for a line that is not wired. */
static uint64_t board_input_pin_bit(int gpio_num)
{
    return gpio_num == BOARD_GPIO_NOT_WIRED ? 0ULL : 1ULL << gpio_num;
}

/* Two channels for x4 quadrature, signed to match the software decoder's
 * table: a rise on the right line while the left is low counts up, as does a
 * fall on the right line while the left is high - with both lines idling high
 * on their pull-ups, a detent to the right is +4. */
static esp_err_t board_encoder_pcnt_start(int left, int right, pcnt_unit_handle_t *started)
{
    const pcnt_unit_config_t unit_config = {
        .low_limit = -ENCODER_PCNT_LIMIT,
        .high_limit = ENCODER_PCNT_LIMIT,
        .flags.accum_count = true,
    };
    pcnt_unit_handle_t unit = NULL;
    esp_err_t err = pcnt_new_unit(&unit_config, &unit);
    if (err != ESP_OK) return err;
    const pcnt_glitch_filter_config_t filter = {.max_glitch_ns = ENCODER_PCNT_GLITCH_NS};
    const pcnt_chan_config_t on_right = {.edge_gpio_num = right, .level_gpio_num = left};
    const pcnt_chan_config_t on_left = {.edge_gpio_num = left, .level_gpio_num = right};
    pcnt_channel_handle_t right_channel = NULL;
    pcnt_channel_handle_t left_channel = NULL;
    if ((err = pcnt_unit_set_glitch_filter(unit, &filter)) != ESP_OK ||
        (err = pcnt_new_channel(unit, &on_right, &right_channel)) != ESP_OK ||
        (err = pcnt_new_channel(unit, &on_left, &left_channel)) != ESP_OK ||
        (err = pcnt_channel_set_edge_action(right_channel, PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                            PCNT_CHANNEL_EDGE_ACTION_INCREASE)) != ESP_OK ||
        (err = pcnt_channel_set_level_action(right_channel, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                             PCNT_CHANNEL_LEVEL_ACTION_INVERSE)) != ESP_OK ||
        (err = pcnt_channel_set_edge_action(left_channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                            PCNT_CHANNEL_EDGE_ACTION_DECREASE)) != ESP_OK ||
        (err = pcnt_channel_set_level_action(left_channel, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                             PCNT_CHANNEL_LEVEL_ACTION_INVERSE)) != ESP_OK ||
        (err = pcnt_unit_add_watch_point(unit, ENCODER_PCNT_LIMIT)) != ESP_OK ||
        (err = pcnt_unit_add_watch_point(unit, -ENCODER_PCNT_LIMIT)) != ESP_OK ||
        (err = pcnt_unit_enable(unit)) != ESP_OK ||
        (err = pcnt_unit_clear_count(unit)) != ESP_OK ||
        (err = pcnt_unit_start(unit)) != ESP_OK) {
        if (left_channel != NULL) (void)pcnt_del_channel(left_channel);
        if (right_channel != NULL) (void)pcnt_del_channel(right_channel);
        (void)pcnt_del_unit(unit);
        return err;
    }
    *started = unit;
    return ESP_OK;
}

esp_err_t board_input_init(void)
{
    const board_config_t *wiring = board_config_get();
    /* A board run from its touch panel has no encoder (BOARD_PIN_NONE on
     * all three), and nothing here may read or count a line that is not. */
    const bool turns = wiring->encoder_left >= 0 && wiring->encoder_right >= 0;
    s_encoder_left = turns ? wiring->encoder_left : BOARD_GPIO_NOT_WIRED;
    s_encoder_right = turns ? wiring->encoder_right : BOARD_GPIO_NOT_WIRED;
    s_encoder_buttons = turns && wiring->encoder_buttons != 0U;
    // All three of its lines, or no second encoder (board_has_second_encoder()).
    const bool second = board_has_second_encoder();
    s_encoder2_left = second ? wiring->encoder2_left : BOARD_GPIO_NOT_WIRED;
    s_encoder2_right = second ? wiring->encoder2_right : BOARD_GPIO_NOT_WIRED;
    // In s_channels' order.
    const int8_t buttons[] = {wiring->encoder_button, wiring->button_sleep,
                              wiring->button_quick_menu, wiring->button_prev,
                              wiring->button_next,
                              second ? wiring->encoder2_button : BOARD_PIN_NONE};
    for (size_t index = 0; index < sizeof(s_channels) / sizeof(s_channels[0]); ++index) {
        s_channels[index].gpio_num = buttons[index] >= 0 ? buttons[index] : BOARD_GPIO_NOT_WIRED;
    }
    /* Every input with its internal pull-up, always (board_options.h): on
     * top of an external one it changes nothing that matters, and without
     * one - a bare button, a bare encoder - it is what keeps the pin from
     * floating. It was a choice per group until 2026-10-20, and a Sleep
     * button wired with the choice off pressed itself on noise. */
    const gpio_config_t input_config = {
        .pin_bit_mask = board_input_pin_bit(s_encoder_right) |
                        board_input_pin_bit(s_encoder_left) |
                        board_input_pin_bit(s_channels[0].gpio_num) |
                        board_input_pin_bit(s_channels[1].gpio_num) |
                        board_input_pin_bit(s_channels[2].gpio_num) |
                        board_input_pin_bit(s_channels[3].gpio_num) |
                        board_input_pin_bit(s_channels[4].gpio_num) |
                        board_input_pin_bit(s_channels[5].gpio_num) |
                        board_input_pin_bit(s_encoder2_left) |
                        board_input_pin_bit(s_encoder2_right),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    /* No line at all on a board run from its touch panel alone, and
     * gpio_config() refuses an empty mask - the JC3248W535's first boot
     * without an encoder looped on exactly that. */
    if (input_config.pin_bit_mask != 0ULL) {
        const esp_err_t result = gpio_config(&input_config);
        if (result != ESP_OK) {
            return result;
        }
    }
    if (s_event_queue != NULL) {
        return ESP_OK;
    }

    s_event_queue = xQueueCreate(INPUT_QUEUE_LENGTH, sizeof(board_input_action_t));
    if (s_event_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    for (size_t index = 0; index < sizeof(s_channels) / sizeof(s_channels[0]); ++index) {
        if (s_channels[index].gpio_num == BOARD_GPIO_NOT_WIRED) continue;
        const int level = gpio_get_level(s_channels[index].gpio_num);
        board_input_debouncer_init_from_level(&s_channels[index].debouncer, level,
                                              INPUT_DEBOUNCE_SAMPLES);
        board_button_gesture_init(&s_channels[index].gesture);
    }
    if (turns) {
        board_encoder_decoder_init(&s_encoder_decoder, gpio_get_level(s_encoder_left),
                                   gpio_get_level(s_encoder_right));
    }
    if (s_encoder_buttons) {
        const int lines[2] = {s_encoder_left, s_encoder_right};
        for (size_t index = 0U; index < 2U; ++index) {
            board_input_debouncer_init_from_level(&s_step_debouncers[index],
                                                  gpio_get_level(lines[index]),
                                                  INPUT_DEBOUNCE_SAMPLES);
            board_button_repeat_init(&s_step_repeats[index]);
        }
    } else if (turns) {
        const esp_err_t counted =
            board_encoder_pcnt_start(s_encoder_left, s_encoder_right, &s_encoder_pcnt);
        if (counted != ESP_OK) {
            ESP_LOGW(TAG, "encoder pulse counter unavailable (%s); polling the lines instead",
                     esp_err_to_name(counted));
        }
    }
    if (second) {
        board_encoder_decoder_init(&s_encoder2_decoder, gpio_get_level(s_encoder2_left),
                                   gpio_get_level(s_encoder2_right));
        const esp_err_t counted =
            board_encoder_pcnt_start(s_encoder2_left, s_encoder2_right, &s_encoder2_pcnt);
        if (counted != ESP_OK) {
            ESP_LOGW(TAG, "second encoder pulse counter unavailable (%s); polling its lines",
                     esp_err_to_name(counted));
        }
    }
    if (xTaskCreate(board_input_task, "board_input", 3072, NULL, 5, NULL) != pdPASS) {
        vQueueDelete(s_event_queue);
        s_event_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "input task started; poll=%d ms debounce=%d ms encoder=%s", INPUT_POLL_MS,
             INPUT_DEBOUNCE_MS,
             !turns              ? "none"
             : s_encoder_buttons ? "three buttons"
             : s_encoder_pcnt != NULL ? "pcnt"
                                      : "polled");
    /* The pins as the firmware took them from the wiring. A board that went to
     * sleep two seconds after every boot had its sleep button's pin floating -
     * no button soldered yet - and nothing in the log said which pin that was
     * or whether its pull-up was on. */
    ESP_LOGI(TAG, "encoder L=%d R=%d button=%d; sleep=%d quick=%d prev=%d next=%d; "
                  "internal pull-ups on",
             wiring->encoder_left, wiring->encoder_right, wiring->encoder_button,
             wiring->button_sleep, wiring->button_quick_menu, wiring->button_prev,
             wiring->button_next);
    if (second) {
        ESP_LOGI(TAG, "second encoder L=%d R=%d button=%d (%s)", wiring->encoder2_left,
                 wiring->encoder2_right, wiring->encoder2_button,
                 s_encoder2_pcnt != NULL ? "pcnt" : "polled");
    }
    // In s_channels' order.
    static const char *const names[] = {"encoder button", "sleep", "quick", "prev", "next",
                                        "second encoder"};
    for (size_t index = 0; index < sizeof(s_channels) / sizeof(s_channels[0]); ++index) {
        if (s_channels[index].gpio_num == BOARD_GPIO_NOT_WIRED) continue;
        // Buttons pull to ground: low before anyone could have touched one is
        // a pin with nothing holding it up, and the hold will act on its own.
        if (gpio_get_level(s_channels[index].gpio_num) == 0) {
            ESP_LOGW(TAG, "%s button (GPIO %d) reads pressed at boot: held, or shorted to ground",
                     names[index], s_channels[index].gpio_num);
        }
    }
    return ESP_OK;
}

bool board_input_inject(board_input_action_t action)
{
    if (s_event_queue == NULL || action == BOARD_INPUT_ACTION_NONE) return false;
    return xQueueSend(s_event_queue, &action, 0) == pdTRUE;
}

QueueHandle_t board_input_queue(void)
{
    return s_event_queue;
}

bool board_input_read(board_input_action_t *action, TickType_t timeout)
{
    return s_event_queue != NULL && action != NULL &&
           xQueueReceive(s_event_queue, action, timeout) == pdTRUE;
}
#endif
