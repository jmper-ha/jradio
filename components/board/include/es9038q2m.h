#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The ES9038Q2M's registers as numbers, for the decoder boards someone has
 * wired SDA and SCL out of. Pure, so the bits are checked on the host;
 * putting them on the bus is board_es9038q2m.c.
 *
 * Every value is from the datasheet (Rev. 0.9, "Serial Control Interface"
 * and "Register Settings"). Most boards bring out only the I2S pins and play
 * as they come up; the firmware asks one thing more of a chip it can reach -
 * its soft mute, which ramps the output down and back up by itself - and
 * leaves every other register alone. Not the soft reset either: it puts the
 * volume back at its power-on -40 dB, which whatever set the board up has
 * already moved. */

/* ADDR low and high: 0x90 and 0x92 in the datasheet's 8-bit form. */
#define ES9038Q2M_I2C_ADDRESS_LOW 0x48U
#define ES9038Q2M_I2C_ADDRESS_HIGH 0x49U

// Register 7, "Filter Bandwidth and System Mute": mute is bit 0.
#define ES9038Q2M_REG_FILTER_MUTE 0x07U
// Register 64, read-only: chip_id in bits 7..2.
#define ES9038Q2M_REG_CHIP_STATUS 0x40U

// Whether register 64's answer is this chip's: chip_id 6'b011100.
bool es9038q2m_identity_matches(uint8_t chip_status);

/* Register 7 with the mute bit as asked and the filter bits as they were:
 * the filter shape lives in the same register. */
uint8_t es9038q2m_filter_mute_word(uint8_t current, bool muted);
