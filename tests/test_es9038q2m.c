#include <assert.h>
#include <stdio.h>

#include "es9038q2m.h"

/* The bits against the datasheet, by hand: a mute that took the filter
 * shape with it would change the sound of every board that has one. */

static void test_the_chip_is_known_by_its_id_alone(void)
{
    assert(es9038q2m_identity_matches(0x70U));
    // automute_status and lock_status are bits 1 and 0, and move.
    assert(es9038q2m_identity_matches(0x71U));
    assert(es9038q2m_identity_matches(0x73U));
    assert(!es9038q2m_identity_matches(0x00U));
    assert(!es9038q2m_identity_matches(0xFFU));
    assert(!es9038q2m_identity_matches(0x74U));
}

static void test_the_mute_keeps_the_filter(void)
{
    // 3'b100 in bits 7..5 is the power-on apodizing filter.
    assert(es9038q2m_filter_mute_word(0x80U, true) == 0x81U);
    assert(es9038q2m_filter_mute_word(0x81U, false) == 0x80U);
    assert(es9038q2m_filter_mute_word(0xE8U, true) == 0xE9U);
    assert(es9038q2m_filter_mute_word(0xE9U, true) == 0xE9U);
    assert(es9038q2m_filter_mute_word(0x00U, false) == 0x00U);
    assert(ES9038Q2M_I2C_ADDRESS_LOW == 0x90U >> 1 && ES9038Q2M_I2C_ADDRESS_HIGH == 0x92U >> 1);
    assert(ES9038Q2M_REG_FILTER_MUTE == 7U && ES9038Q2M_REG_CHIP_STATUS == 64U);
}

int main(void)
{
    test_the_chip_is_known_by_its_id_alone();
    test_the_mute_keeps_the_filter();
    puts("es9038q2m tests passed");
    return 0;
}
