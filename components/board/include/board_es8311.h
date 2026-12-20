#pragma once

#include <stdint.h>

#include "esp_err.h"

/* The ES8311 codec on I2C0, for a board whose board.csv names it as the DAC
 * (the ES3C28P's). The register words are es8311.h's; this is the bus.
 *
 * Set up once, at boot, before the I2S channel exists: a slave DAC on the
 * master clock board.c sends it, at 0 dB. Nothing is written again - the
 * clock words hold for every rate at 256 x Fs, and the speaker amplifier
 * behind it has an enable pin of its own (amp_enable) for the mute. */

/* Opens the codec at `address`, resets it and writes the bring-up. An error
 * leaves the board playing into a codec that was never set up - silence -
 * and says so in the log; the rest of the firmware runs on. */
esp_err_t board_es8311_init(uint8_t address);
