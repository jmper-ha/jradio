#pragma once

#include <stdbool.h>

#include "esp_err.h"

/* The ES9038Q2M on I2C0, when board.csv names it as the DAC and its SDA and
 * SCL are wired. Nothing to set: board.csv says neither, and a board without
 * them is the usual one - so the chip is looked for at both of its
 * addresses, and not finding it is the quiet case. The register bits are
 * es9038q2m.h's; this is the bus. */

/* Looks for the chip and reads its mute register. ESP_ERR_NOT_FOUND - and one
 * informational log line - when it is not there; the sound goes on over I2S
 * as before, only the mute is the samples' own. */
esp_err_t board_es9038q2m_init(void);

// Whether init found it.
bool board_es9038q2m_present(void);

// The chip's soft mute: it ramps the output down and up itself.
void board_es9038q2m_set_muted(bool muted);
