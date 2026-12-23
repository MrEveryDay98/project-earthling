// Everything that makes up a saved game.
#ifndef STATE_H
#define STATE_H
#include <gb/gb.h>

#define PARTY 4
#define BAG 8
#define STORAGE 80
#define NO_ITEM 0
#define CHARACTERS 7
#define EQUIPMENT 4 // weapon, coin, ring, pendant
#define NAME_LENGTH 7
#define FOOD_LENGTH 11
#define PLAYER_LENGTH 17

#define CONDITION_COLD 0x01
#define CONDITION_POISON 0x02
#define CONDITION_STONE 0x40
#define CONDITION_FAINTED 0x80
#define CONDITION_UNABLE 0xF0

// The source game's own record.
typedef struct {
    uint8_t unused, condition;
    uint8_t resistance; // bit n + 1: the pendant's bit n
    uint16_t max_hp, max_pp, offense, defense;
    uint8_t fight, speed, wisdom, strength, force, level;
    uint8_t experience[3];
    uint16_t hp, pp;
    uint8_t unused2[8];
    uint8_t bag[BAG];
    uint8_t equipment[EQUIPMENT];
    uint16_t trail_x, trail_y; // where the crumbs lead: x << 6 | song, y << 6 | facing
    uint8_t psi[8]; // a bit for each, most significant first
    uint8_t name[NAME_LENGTH + 1]; // zero-terminated characters
} character_t;

#define MELODY_FLAGS 30 // the event flag byte that holds the eight melodies

typedef struct {
    uint8_t event_flags[32], gift_flags[64], counters[32];
    uint8_t party[PARTY]; // character numbers from the front, 0 = nobody
    character_t characters[CHARACTERS]; // number 1 first
    uint8_t storage[STORAGE];
    uint16_t cash;
    uint32_t account; // money in the bank
    uint16_t x, y; // the player
    uint8_t facing;
    uint8_t song;
    uint8_t herbs; // left in the bag that holds many
    uint8_t repel; // weak enemies still to keep away
    // Zero-terminated characters: the favourite food, and who holds the console
    uint8_t food[FOOD_LENGTH + 1], player[PLAYER_LENGTH + 1];
    // Encounters of two areas and two blocks of the map: bytes 1C, 1D, 1E and 1B of
    // the source's state. The lower two bits are the index.
    uint8_t story[4];
    uint8_t kept_weapon; // taken away for a while
    uint32_t earned; // in battles since the last report
    uint16_t home_x, home_y; // where the party last reported
    uint8_t home_facing, home_song;
    // Choices of the player: what B and SELECT do on the map, how long battles show
    // their messages, from 0 (short) to SPEEDS - 1, and what is behind the enemies.
    // Saves from before the backgrounds have 0 there.
    uint8_t buttons[2];
    uint8_t speed : 4;
    uint8_t backgrounds : 4;
} state_t;

enum { BUTTON_B, BUTTON_SELECT };
enum { BUTTON_STATE, BUTTON_MAP, BUTTON_RUN, BUTTON_NONE };
#define SPEEDS 5
enum { BACKGROUND_OFF, BACKGROUND_STILL, BACKGROUND_MOVES };

extern state_t state;

#define FLAG_BIT(number) ((uint8_t)(0x80 >> ((uint8_t)(number) & 7)))

#define MEMBER(index) (state.characters + (uint8_t)(state.party[index] - 1))

uint8_t event_flag(uint8_t flag);
uint8_t gift_flag(uint16_t flag);

#define SLOTS 3
extern uint8_t state_slot; // where state_save() puts the game

// saves.c, bank 12
void state_new(void) BANKED;
void state_set_home(void) BANKED; // here, and nothing has been earned since
void state_save(void) BANKED;
// Returns 0, leaving the state alone, if the slot is empty.
uint8_t state_load(uint8_t slot) BANKED;
// Besides its saved game, each slot may have one that the player made on the way.
void state_save_quick(void) BANKED;
uint8_t state_load_quick(uint8_t slot) BANKED;
void state_erase(uint8_t slot) BANKED; // both

#endif
