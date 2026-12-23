#pragma bank 12
// Saved games in the cartridge's memory.
#include <string.h>

#include "pack.h"
#include "state.h"

// Increase when state_t changes, so that older saves are not misread.
#define SAVE_VERSION 7

typedef struct {
    char magic[4]; // "ELSV", or "ELQ" and the slot's digit for a quick save
    uint8_t version;
    uint16_t sum;
    state_t state;
} save_t;

// Two copies of each, so that switching off while saving can only ruin one.
#define COPIES 2
#define SAVES ((save_t *)0xA000)
#define SAVE(slot) (SAVES + (uint8_t)((slot) * COPIES))
// Quick saves are anywhere in the rest. As there are more places than slots, a new one
// is complete before the old one goes.
#define QUICK_SAVES (SAVES + COPIES * SLOTS)
#define PLACES 5
_Static_assert(PLACES > SLOTS + 1, "no place for a quick save");
_Static_assert(sizeof(save_t) * (COPIES * SLOTS + PLACES) <= 0x2000,
               "saved games exceed the cartridge's RAM");

void state_new(void) BANKED {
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
    state.buttons[BUTTON_B] = BUTTON_RUN;
    state.buttons[BUTTON_SELECT] = BUTTON_MAP;
    state.speed = SPEEDS / 2;
    state_set_home();
}

void state_set_home(void) BANKED {
    state.home_x = state.x;
    state.home_y = state.y;
    state.home_facing = state.facing;
    state.home_song = state.song;
    state.earned = 0;
}

static void open(void) {
    ENABLE_RAM;
    SWITCH_RAM(0);
}

static uint16_t sum(const uint8_t *data) {
    uint16_t total = 0x1234, left;
    for (left = sizeof(state_t); left; left--) total = (total << 1 | total >> 15) + *data++;
    return total;
}

static void store(save_t *save, char kind, char number) {
    save->magic[0] = 0;
    memcpy(&save->state, &state, sizeof(state));
    save->sum = sum((const uint8_t *)&state);
    save->version = SAVE_VERSION;
    save->magic[1] = 'L';
    save->magic[2] = kind;
    save->magic[3] = number;
    save->magic[0] = 'E'; // last, as it makes the rest count
}

static uint8_t is(const save_t *save, char kind, char number) {
    return save->magic[0] == 'E' && save->magic[1] == 'L' && save->magic[2] == kind
        && save->magic[3] == number;
}

static uint8_t load(const save_t *save) {
    if (save->version != SAVE_VERSION || save->sum != sum((const uint8_t *)&save->state)) return 0;
    memcpy(&state, &save->state, sizeof(state));
    return 1;
}

void state_save(void) BANKED {
    save_t *save = SAVE(state_slot);
    uint8_t i;
    open();
    for (i = 0; i != COPIES; i++, save++) store(save, 'S', 'V');
    DISABLE_RAM;
}

uint8_t state_load(uint8_t slot) BANKED {
    const save_t *save = SAVE(slot);
    uint8_t i, found = 0;
    open();
    for (i = 0; i != COPIES && !found; i++, save++)
        if (is(save, 'S', 'V')) found = load(save);
    DISABLE_RAM;
    return found;
}

static uint8_t is_free(const save_t *save) {
    uint8_t slot;
    for (slot = 0; slot != SLOTS; slot++)
        if (is(save, 'Q', '0' + slot)) return 0;
    return 1;
}

// All but the one at keep.
static void erase_quick(uint8_t slot, const save_t *keep) {
    save_t *save = QUICK_SAVES;
    uint8_t i;
    for (i = 0; i != PLACES; i++, save++)
        if (save != keep && is(save, 'Q', '0' + slot)) save->magic[0] = 0;
}

void state_save_quick(void) BANKED {
    save_t *save = QUICK_SAVES;
    uint8_t i;
    open();
    for (i = 0; i != PLACES - 1 && !is_free(save); i++) save++;
    store(save, 'Q', '0' + state_slot);
    erase_quick(state_slot, save);
    DISABLE_RAM;
}

uint8_t state_load_quick(uint8_t slot) BANKED {
    const save_t *save = QUICK_SAVES;
    uint8_t i, found = 0;
    open();
    for (i = 0; i != PLACES && !found; i++, save++)
        if (is(save, 'Q', '0' + slot)) found = load(save);
    DISABLE_RAM;
    return found;
}

void state_erase(uint8_t slot) BANKED {
    save_t *save = SAVE(slot);
    uint8_t i;
    open();
    for (i = 0; i != COPIES; i++, save++) save->magic[0] = 0;
    erase_quick(slot, 0);
    DISABLE_RAM;
}
