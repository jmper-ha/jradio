#include "es9038q2m.h"

#define CHIP_ID_MASK 0xFCU
// The datasheet's default for register 64, the status bits clear.
#define CHIP_ID_ES9038Q2M 0x70U
#define FILTER_MUTE_MUTE 0x01U

bool es9038q2m_identity_matches(uint8_t chip_status)
{
    return (chip_status & CHIP_ID_MASK) == CHIP_ID_ES9038Q2M;
}

uint8_t es9038q2m_filter_mute_word(uint8_t current, bool muted)
{
    return muted ? (uint8_t)(current | FILTER_MUTE_MUTE)
                 : (uint8_t)(current & (uint8_t)~FILTER_MUTE_MUTE);
}
