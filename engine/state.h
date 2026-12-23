// Everything that makes up a saved game.
#ifndef STATE_H
#define STATE_H
#include <gb/gb.h>

#define PARTY 4
#define BAG 8
#define STORAGE 80
#define NO_ITEM 0

typedef struct {
    uint8_t event_flags[32], gift_flags[64], counters[32];
    uint8_t party[PARTY]; // character numbers from the front, 0 = nobody
    uint8_t bags[PARTY][BAG];
    uint8_t storage[STORAGE];
    uint16_t cash;
    uint32_t account; // money in the bank
    uint16_t x, y; // the player
    uint8_t facing;
    uint8_t song;
} state_t;

extern state_t state;

#define FLAG_BIT(number) ((uint8_t)(0x80 >> ((uint8_t)(number) & 7)))

uint8_t event_flag(uint8_t flag);
uint8_t gift_flag(uint16_t flag);

void state_new(void);
void state_save(void);
uint8_t state_load(void); // returns 0, leaving the state alone, if nothing is saved

#endif
