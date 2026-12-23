// Battles. The rules follow docs/battle-format.md; data from earthling/fights.py.
#ifndef BATTLE_H
#define BATTLE_H
#include <gb/cgb.h>
#include <gb/gb.h>

#include "pack.h"
#include "state.h"

#define FIGHTERS 8
#define FIRST_ENEMY 4 // slots before it are the party's
#define NOBODY 0xFF

// The source game's own layout.
typedef struct {
    uint8_t present, condition, resistance;
    uint16_t hp, pp, offense, defense;
    uint8_t fight, speed, wisdom, strength, force;
    uint8_t actions[8]; // of an enemy; a member has the next two here
    uint8_t enemy;      // number of its record
    uint8_t letter;     // behind its name, 0 = none
    uint8_t unused[2];
    uint8_t target, action;
    uint8_t flags;
    uint8_t unused2;
} fighter_t;

#define USED_SLOT(fighter) ((fighter)->actions[0]) // of the bag
#define CHARACTER_OF(fighter) ((fighter)->actions[1])
// Characters 6 and 7 act by themselves.
#define ACTS_ALONE(fighter) (((fighter)->actions[1] & 6) == 6)

#define CONDITION_LOST 0x04 // day-dreaming
#define CONDITION_CONFUSED 0x08
#define CONDITION_ASLEEP 0x10
#define CONDITION_PARALYSED 0x20
#define CONDITION_NO_CHOICE 0xF4
#define CONDITION_AFTER 0xC3 // those that outlast the battle

#define FIGHTER_BLINDED 0x80
#define FIGHTER_BLOCKED 0x40
#define FIGHTER_ROPED 0x20
#define FIGHTER_SHIELD 0x10
#define FIGHTER_GUARD 0x08
#define FIGHTER_REFLECTS 0x04
#define FIGHTER_ASTHMA 0x02
#define FIGHTER_WAITING 0x01

enum { KIND_NORMAL, KIND_DUEL, KIND_2, KIND_3, KIND_4, KIND_FINAL, KIND_SONG };
enum { WON, FLED, ENDED, LOST_STORY, LOST };

#define ACTION_NONE 0
#define ACTION_FIGHT 0x01
#define ACTION_SING 0x1C
#define ACTION_RUN 0x48
#define ACTION_GUARD_2 0x53
#define ACTION_GUARD 0x59
#define ACTION_APPEAR 0x5E
#define ACTION_CHECK 0x6F
#define ACTION_DONE 0xFF

#define TARGET_NONE 0
#define TARGET_OWN 1
#define TARGET_OTHER 2

typedef struct {
    uint16_t random;
    uint8_t actor, target; // slots
    uint16_t amount;
    uint16_t shown, shown2; // numbers in messages
    uint8_t item; // named in messages: number, PSI from ITEM_PSI on
    uint8_t kind, element, speech;
    uint8_t automatic; // the party fights by itself
    uint8_t rounds; // left
    uint8_t result;
    uint8_t scripted; // not a random battle
    uint8_t tank;
    uint32_t experience;
    uint16_t money;
    uint8_t drop; // the item an enemy left
    uint8_t message; // the last one
} battle_t;

extern fighter_t fighters[FIGHTERS];
extern battle_t battle;

// Offsets in ASSET_BATTLE number 0
#define DATA_ENEMIES 0
#define ENEMY_SIZE 32
#define ENEMY_NAME 0x18
#define ENEMY_EXPERIENCE 0x1A
#define ENEMY_MONEY 0x1C
#define ENEMY_ITEM 0x1E
#define ENEMY_CHR 0x1F
#define DATA_GROUPS 3904
#define GROUP_SIZE 16
#define DATA_PALETTES 6544
#define DATA_SHAPES 7568
#define DATA_OVERLAYS 7600
#define DATA_RATES 7634
#define DATA_AREAS 7643
#define DATA_LISTS 7707
#define DATA_REPEL 8219
#define DATA_GROWTH 8384
#define DATA_ACTIONS 8448 // at this address in the source game:
#define ACTIONS_ADDRESS 0x97FB
#define ACTION_TARGETS (0x9EC7 - ACTIONS_ADDRESS + DATA_ACTIONS)
// What is heard at a cue: kind and number of the sound, frames to wait. 4 bytes each
#define DATA_CUES (0x9EE9 - ACTIONS_ADDRESS + DATA_ACTIONS)

typedef struct {
    struct {
        uint8_t enemy, letter; // letter: bit 7 = waiting
        uint8_t place; // bits 0-4 tile column, bits 5-7 rows it is moved up
    } places[4];
    uint8_t kind, palettes, song;
    uint8_t scroll; // pixels to the left, for the whole group
} group_t;

#define ITEM_PSI 0xC0

// For every step in an object list: whether a battle starts. Returns its number
// or 0.
uint8_t battle_meet(uint8_t objects) BANKED;
// Fights it. Returns 0 if the party lost: it then is where defeats lead, and has
// to take a step ahead for what happens there.
uint8_t battle_run(uint8_t number, uint8_t scripted) BANKED;
// The experience that a character still lacks.
uint16_t battle_to_next_level(uint8_t character) BANKED;

// battle.c, bank 8: the rules
void battle_fight(void) BANKED; // until it is over
uint8_t battle_random(void) BANKED;
uint8_t battle_target_kind(uint8_t action) BANKED;
uint8_t battle_byte(uint16_t offset) BANKED; // of ASSET_BATTLE number 0
void battle_prepare(uint8_t number) BANKED;
void battle_earn(uint8_t slot, uint32_t experience) BANKED;
#define CUE_HIT 2 // on an enemy
#define CUE_STRUCK 16 // a member
void battle_cue(uint8_t cue) BANKED;

// battle_menu.c, bank 10
// Asks what the actor should do. Returns 0 if the player wants to go back.
uint8_t battle_choose(void) BANKED;

// battle_screen.c, bank 10
extern group_t battle_group;
void battle_say(uint8_t message) BANKED;
void battle_open(uint8_t number) BANKED; // of the battle
void battle_draw(void) BANKED; // the enemies that are present
void battle_status(void) BANKED; // names, HP and PP
void battle_close(void) BANKED; // the picture of the world
// The target is hit: its side's way to show it, in one of the source's colours.
#define SHOW_HIT 2
#define SHOW_SWAY 3
#define SHOW_LAST 11
void battle_show(uint8_t how) BANKED;
#define SONG_SUNG 0x19
void battle_sing(uint8_t turns) BANKED;
void battle_rage(uint8_t times) BANKED; // of the last enemy
// For code in bank 10 only.
extern uint8_t battle_rows; // members in the upper box
void battle_name(uint8_t slot, uint8_t *to); // ends in a zero
void battle_point(uint8_t slot); // NOBODY: takes the arrow away
void battle_write_number(uint8_t *end, uint32_t value); // end: the last digit
void battle_clear(void); // empties the window
palette_color_t battle_dim(palette_color_t colour, uint8_t strength); // of 32
void battle_wait(uint8_t frames) BANKED; // or a button

#endif
