#pragma bank 2
#include "party.h"

#include "pack.h"
#include "state.h"

static uint8_t low, high;

uint8_t party_random(void) {
    uint16_t value;
    low ^= DIV_REG;
    high += low;
    value = (low | (uint16_t)high << 8) + 0x6375;
    low = (uint8_t)value;
    high = value >> 8;
    return high;
}

uint16_t party_vary(uint16_t amount) {
    uint8_t percent, number = party_random();
    uint16_t change;
    pack_read(ASSET_RULES, 0, number >> 1, &percent, 1);
    amount <<= 6; // the source game's precision
    change = amount / 100 * percent;
    return (number & 1 ? amount - change : amount + change) >> 6;
}

uint16_t party_restore(uint16_t *value, uint16_t maximum, uint16_t amount) {
    if (amount > maximum - *value) amount = maximum - *value;
    *value += amount;
    return amount;
}

void party_cure(uint8_t index, uint8_t conditions) {
    character_t *who = MEMBER(index);
    if (who->condition & conditions & CONDITION_FAINTED) who->hp = who->max_hp;
    who->condition &= ~conditions;
}
