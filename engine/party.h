// Rules about the party's health. For code in bank 2 only.
#ifndef PARTY_H
#define PARTY_H
#include <gb/gb.h>

uint8_t party_random(void);
// Varies an amount by up to 24%, usually much less.
uint16_t party_vary(uint16_t amount);
// Adds to HP or PP up to the maximum. Returns how much that was.
uint16_t party_restore(uint16_t *value, uint16_t maximum, uint16_t amount);
// Ends conditions of the member at an index. Reviving restores all HP.
void party_cure(uint8_t index, uint8_t conditions);

#endif
