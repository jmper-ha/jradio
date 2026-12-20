#include "es8311.h"

static const es8311_write_t k_bring_up[] = {
    // es8311_init(): all of it reset, then let go and powered on, as a slave.
    {ES8311_REG_RESET, 0x1FU, ES8311_RESET_HOLD_MS},
    {ES8311_REG_RESET, 0x00U, 0U},
    {ES8311_REG_RESET, 0x80U, 0U},
    /* The clock manager: every clock on, the master clock from the MCLK pin,
     * none inverted. */
    {0x01U, 0x3FU, 0U},
    /* The row for MCLK = 256 x Fs: pre_div 1, pre_multi x1, adc_div and
     * dac_div 1, single speed, OSR 0x10 both ways, LRCK divider 0x00ff, BCLK
     * divider 4 - which a slave does not use, written for the same bits. */
    {0x02U, 0x00U, 0U},
    {0x03U, 0x10U, 0U},
    {0x04U, 0x10U, 0U},
    {0x05U, 0x00U, 0U},
    {0x06U, 0x03U, 0U},
    {0x07U, 0x00U, 0U},
    {0x08U, 0xFFU, 0U},
    // es8311_fmt_config(): slave (bit 6 clear), 16-bit words in and out.
    {ES8311_REG_RESET, 0x80U, 0U},
    {0x09U, 0x0CU, 0U},
    {0x0AU, 0x0CU, 0U},
    // The analogue side up, the DAC powered, the headphone driver on.
    {0x0DU, 0x01U, 0U},
    {0x0EU, 0x02U, 0U},
    {0x12U, 0x00U, 0U},
    {0x13U, 0x10U, 0U},
    {0x1CU, 0x6AU, 0U},
    {0x37U, 0x08U, 0U},
    // Unmuted at 0 dB: the samples carry the volume.
    {ES8311_REG_DAC_CTRL, 0x00U, 0U},
    {ES8311_REG_DAC_VOLUME, ES8311_VOLUME_0DB, 0U},
};

size_t es8311_bring_up(const es8311_write_t **writes)
{
    if (writes != NULL) *writes = k_bring_up;
    return sizeof(k_bring_up) / sizeof(k_bring_up[0]);
}

bool es8311_identity_matches(uint8_t id1, uint8_t id2)
{
    return id1 == ES8311_CHIP_ID1 && id2 == ES8311_CHIP_ID2;
}

uint8_t es8311_dac_ctrl_word(bool muted)
{
    return muted ? ES8311_DAC_MUTE_BITS : 0x00U;
}
