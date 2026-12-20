#include <assert.h>
#include <stdio.h>

#include "es8311.h"

/* The bring-up against Espressif's es8311.c, write by write: a refactor that
 * "tidies" a word here is a codec that stays silent. */

static uint8_t last_write_to(uint8_t reg)
{
    const es8311_write_t *writes = NULL;
    const size_t count = es8311_bring_up(&writes);
    int value = -1;
    for (size_t i = 0U; i < count; ++i) {
        if (writes[i].reg == reg) value = writes[i].value;
    }
    assert(value >= 0);
    return (uint8_t)value;
}

static void test_the_reset_comes_first_and_waits(void)
{
    const es8311_write_t *writes = NULL;
    const size_t count = es8311_bring_up(&writes);
    assert(count > 3U);
    assert(writes[0].reg == ES8311_REG_RESET && writes[0].value == 0x1FU);
    assert(writes[0].delay_ms == ES8311_RESET_HOLD_MS);
    assert(writes[1].reg == ES8311_REG_RESET && writes[1].value == 0x00U);
    assert(writes[2].reg == ES8311_REG_RESET && writes[2].value == 0x80U);
}

static void test_it_is_a_slave_on_its_mclk_pin(void)
{
    // Bit 6 of the reset register is master mode; bit 7 of 0x01 is MCLK from SCLK.
    assert((last_write_to(ES8311_REG_RESET) & 0x40U) == 0U);
    assert(last_write_to(0x01U) == 0x3FU);
}

static void test_the_clock_words_are_the_256fs_row(void)
{
    assert(last_write_to(0x02U) == 0x00U);
    assert(last_write_to(0x03U) == 0x10U);
    assert(last_write_to(0x04U) == 0x10U);
    assert(last_write_to(0x05U) == 0x00U);
    assert(last_write_to(0x06U) == 0x03U);
    assert(last_write_to(0x07U) == 0x00U);
    assert(last_write_to(0x08U) == 0xFFU);
}

static void test_16_bit_words_and_the_dac_open_at_0db(void)
{
    assert(last_write_to(0x09U) == 0x0CU);
    assert(last_write_to(0x0AU) == 0x0CU);
    assert(last_write_to(ES8311_REG_DAC_CTRL) == es8311_dac_ctrl_word(false));
    assert(last_write_to(ES8311_REG_DAC_VOLUME) == ES8311_VOLUME_0DB);
}

static void test_the_identity_and_the_mute(void)
{
    assert(es8311_identity_matches(0x83U, 0x11U));
    assert(!es8311_identity_matches(0x83U, 0x10U));
    assert(!es8311_identity_matches(0x00U, 0x11U));
    assert(es8311_dac_ctrl_word(true) == 0x60U);
    assert(es8311_dac_ctrl_word(false) == 0x00U);
}

int main(void)
{
    test_the_reset_comes_first_and_waits();
    test_it_is_a_slave_on_its_mclk_pin();
    test_the_clock_words_are_the_256fs_row();
    test_16_bit_words_and_the_dac_open_at_0db();
    test_the_identity_and_the_mute();
    puts("es8311 tests passed");
    return 0;
}
