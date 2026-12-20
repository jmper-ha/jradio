#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The ES8311's registers as numbers: what to write to bring it up as the
 * DAC. Pure, so the sequence is checked on the host; putting it on the bus
 * is board_es8311.c.
 *
 * The sequence is Espressif's es8311.c (esp-bsp, components/es8311): its
 * reset, its clock words for a master clock of 256 x Fs and its power-up
 * writes, in its order. What the firmware asks of the codec is little: a
 * slave on the I2S it is sent, the master clock from its MCLK pin, 16-bit
 * words, the DAC on at 0 dB. The volume, the tone and the levelling stay the
 * samples', as on every other DAC; the microphone and the ADC are left as the
 * reset leaves them. */

// The CE pin's two straps.
#define ES8311_I2C_ADDRESS_LOW 0x18U
#define ES8311_I2C_ADDRESS_HIGH 0x19U

#define ES8311_REG_RESET 0x00U
#define ES8311_REG_DAC_CTRL 0x31U
#define ES8311_REG_DAC_VOLUME 0x32U
#define ES8311_REG_CHIP_ID1 0xFDU
#define ES8311_REG_CHIP_ID2 0xFEU

#define ES8311_CHIP_ID1 0x83U
#define ES8311_CHIP_ID2 0x11U

/* DAC_VOLUME's 0 dB: 0.5 dB a step from -95.5 dB at 0x00 (the datasheet's
 * register table). */
#define ES8311_VOLUME_0DB 0xBFU
// DAC_CTRL's two mute bits; the rest of it is zero after the reset.
#define ES8311_DAC_MUTE_BITS 0x60U

/* After the reset word, before the codec is let go of it: Espressif's 20 ms. */
#define ES8311_RESET_HOLD_MS 20U

typedef struct {
    uint8_t reg;
    uint8_t value;
    // A pause after this write, in ms.
    uint8_t delay_ms;
} es8311_write_t;

/* The writes that bring a reset codec up as a slave DAC: 16-bit Philips I2S
 * and a master clock of 256 x Fs on its pin. The clock words are the same
 * for every rate at that ratio - Espressif's table has one row for each of
 * 8 to 64 kHz and they are all alike - so a new rate needs nothing written.
 * Returns the count and points `writes` at them. */
size_t es8311_bring_up(const es8311_write_t **writes);

// Whether the two ID registers read as an ES8311.
bool es8311_identity_matches(uint8_t id1, uint8_t id2);

// DAC_CTRL with the mute on or off.
uint8_t es8311_dac_ctrl_word(bool muted);
