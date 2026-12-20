#include "board_amplifier.h"

bool board_amplifier_should_play(bool i2s_output_enabled, bool bus_released_to_module,
                                 bool dac_muted, bool source_paused)
{
    if (dac_muted || source_paused) return false;
    return i2s_output_enabled || bus_released_to_module;
}
