#include <assert.h>
#include <stdio.h>

#include "ui_auto_backlight.h"

static void test_the_ends_and_the_middle(void)
{
    assert(ui_auto_backlight_target(0U) == UI_AUTO_BACKLIGHT_MIN);
    assert(ui_auto_backlight_target(1U) == UI_AUTO_BACKLIGHT_MIN);
    assert(ui_auto_backlight_target(1000U) == UI_AUTO_BACKLIGHT_MAX);
    assert(ui_auto_backlight_target(54612U) == UI_AUTO_BACKLIGHT_MAX);
    // A log scale: about halfway in lux's exponent is about halfway in level.
    const uint8_t middle = ui_auto_backlight_target(32U);
    assert(middle >= 45U && middle <= 57U);
    uint8_t previous = 0U;
    for (uint32_t lux = 1U; lux <= 1000U; ++lux) {
        const uint8_t level = ui_auto_backlight_target(lux);
        assert(level >= previous);
        previous = level;
    }
}

static void test_the_first_reading_is_taken_at_once(void)
{
    ui_auto_backlight_t auto_backlight;
    ui_auto_backlight_reset(&auto_backlight);
    assert(ui_auto_backlight_level(&auto_backlight, 60U) == 60U);
    assert(ui_auto_backlight_update(&auto_backlight, 1000U));
    assert(ui_auto_backlight_level(&auto_backlight, 60U) == UI_AUTO_BACKLIGHT_MAX);
}

static void test_a_hand_over_the_sensor_does_not_blink(void)
{
    ui_auto_backlight_t auto_backlight;
    ui_auto_backlight_reset(&auto_backlight);
    (void)ui_auto_backlight_update(&auto_backlight, 300U);
    const uint8_t lit = ui_auto_backlight_level(&auto_backlight, 0U);
    // One dark reading, a quarter of a second, and the light back.
    assert(!ui_auto_backlight_update(&auto_backlight, 0U));
    for (int i = 0; i < 4; ++i) assert(!ui_auto_backlight_update(&auto_backlight, 300U));
    assert(ui_auto_backlight_level(&auto_backlight, 0U) == lit);
    // A hand held there is the room getting darker.
    for (int i = 0; i < 4; ++i) (void)ui_auto_backlight_update(&auto_backlight, 0U);
    assert(ui_auto_backlight_level(&auto_backlight, 0U) < lit);
}

static void test_the_light_going_out_reaches_the_lowest(void)
{
    ui_auto_backlight_t auto_backlight;
    ui_auto_backlight_reset(&auto_backlight);
    (void)ui_auto_backlight_update(&auto_backlight, 500U);
    for (int i = 0; i < 40; ++i) (void)ui_auto_backlight_update(&auto_backlight, 0U);
    assert(ui_auto_backlight_level(&auto_backlight, 0U) == UI_AUTO_BACKLIGHT_MIN);
    for (int i = 0; i < 40; ++i) (void)ui_auto_backlight_update(&auto_backlight, 2000U);
    assert(ui_auto_backlight_level(&auto_backlight, 0U) == UI_AUTO_BACKLIGHT_MAX);
}

static void test_a_room_on_the_edge_does_not_flicker(void)
{
    ui_auto_backlight_t auto_backlight;
    ui_auto_backlight_reset(&auto_backlight);
    (void)ui_auto_backlight_update(&auto_backlight, 100U);
    unsigned changes = 0U;
    for (int i = 0; i < 200; ++i) {
        if (ui_auto_backlight_update(&auto_backlight, (i & 1) ? 95U : 105U)) ++changes;
    }
    assert(changes == 0U);
}

int main(void)
{
    test_the_ends_and_the_middle();
    test_the_first_reading_is_taken_at_once();
    test_a_hand_over_the_sensor_does_not_blink();
    test_the_light_going_out_reaches_the_lowest();
    test_a_room_on_the_edge_does_not_flicker();
    puts("ui_auto_backlight tests passed");
    return 0;
}
