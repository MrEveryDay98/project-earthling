#include "state.h"

#include <string.h>

#include "pack.h"

// Increase when state_t changes, so that older saves are not misread.
#define SAVE_VERSION 7

typedef struct {
    char magic[4];
    uint8_t version;
    uint16_t sum;
    state_t state;
} save_t;

// Two copies of each, so that switching off while saving can only ruin one.
#define COPIES 2
#define SAVE(slot) ((save_t *)0xA000 + (uint8_t)((slot) * COPIES))
_Static_assert(sizeof(save_t) * COPIES * SLOTS <= 0x2000, "saved games exceed the cartridge's RAM");

state_t state;
uint8_t state_slot;

uint8_t event_flag(uint8_t flag) {
    return state.event_flags[flag >> 3] & FLAG_BIT(flag);
}

uint8_t gift_flag(uint16_t flag) {
    return state.gift_flags[(uint8_t)(flag >> 3)] & FLAG_BIT(flag);
}

void state_new(void) {
    uint8_t start[START_SIZE], i;
    pack_read(ASSET_START, 0, 0, start, START_SIZE);
    memset(&state, 0, sizeof(state));
    state.party[0] = 1;
    state.x = *(uint16_t *)start;
    state.y = *(uint16_t *)(start + 2);
    state.facing = 2; // down
    state.song = start[START_SONG];
    for (i = 0; i != CHARACTERS; i++)
        pack_read(ASSET_CHARACTERS, 0, (uint16_t)i * sizeof(character_t), state.characters + i,
                  sizeof(character_t));
    pack_read(ASSET_RULES, 0, RULES_HERBS, &state.herbs, 1);
    pack_read(ASSET_RULES, 0, RULES_STORY, state.story, sizeof(state.story));
    state.setup[SETUP_B] = BUTTON_RUN;
    state.setup[SETUP_SELECT] = BUTTON_MAP;
    state.setup[SETUP_SPEED] = SPEEDS / 2;
    state_set_home();
}

void state_set_home(void) {
    state.home_x = state.x;
    state.home_y = state.y;
    state.home_facing = state.facing;
    state.home_song = state.song;
    state.earned = 0;
}

static uint16_t sum(const uint8_t *data) {
    uint16_t total = 0x1234, left;
    for (left = sizeof(state_t); left; left--) total = (total << 1 | total >> 15) + *data++;
    return total;
}

void state_save(void) {
    save_t *save = SAVE(state_slot);
    uint8_t i;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i != COPIES; i++, save++) {
        save->magic[0] = 0;
        memcpy(&save->state, &state, sizeof(state));
        save->sum = sum((const uint8_t *)&state);
        save->version = SAVE_VERSION;
        memcpy(save->magic, "ELSV", 4);
    }
    DISABLE_RAM;
}

uint8_t state_load(uint8_t slot) {
    const save_t *save = SAVE(slot);
    uint8_t i, found = 0;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i != COPIES && !found; i++, save++) {
        if (memcmp(save->magic, "ELSV", 4) || save->version != SAVE_VERSION
            || save->sum != sum((const uint8_t *)&save->state))
            continue;
        memcpy(&state, &save->state, sizeof(state));
        found = 1;
    }
    DISABLE_RAM;
    return found;
}

void state_erase(uint8_t slot) {
    save_t *save = SAVE(slot);
    uint8_t i;
    ENABLE_RAM;
    SWITCH_RAM(0);
    for (i = 0; i != COPIES; i++, save++) save->magic[0] = 0;
    DISABLE_RAM;
}
