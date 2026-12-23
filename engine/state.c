#include "state.h"

state_t state;
uint8_t state_slot;

uint8_t event_flag(uint8_t flag) {
    return state.event_flags[flag >> 3] & FLAG_BIT(flag);
}

uint8_t gift_flag(uint16_t flag) {
    return state.gift_flags[(uint8_t)(flag >> 3)] & FLAG_BIT(flag);
}
