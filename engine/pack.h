// Asset pack reader. Keep in sync with earthling/pack.py.
#ifndef PACK_H
#define PACK_H
#include <gb/gb.h>

#define PACK_BANK 16
#define PACK_VERSION 1

// First and last lines of functions that map banks but may be called from
// banked code.
#define KEEP_BANK uint8_t kept_bank = _current_bank
#define RESTORE_BANK SWITCH_ROM(kept_bank)

enum {
    ASSET_CHR = 1,
    ASSET_REGION,
    ASSET_TILESET,
    ASSET_AREA,
    ASSET_DOORS,
    ASSET_PLAYER,
    ASSET_START,
    ASSET_TEXT_INDEX,
    ASSET_TEXT,
    ASSET_ACTORS,
    ASSET_FRAMES,
    ASSET_SCRIPTS,
    ASSET_ITEMS,
    ASSET_MUSIC,
    ASSET_CHARACTERS,
    ASSET_RULES,
    ASSET_PICTURE,
    ASSET_NAMES,
    ASSET_BATTLE, // 0: data, see battle.h; 1: texts; 2: see ship.c; from 3: see ending.c
    ASSET_BACKGROUNDS, // see background.c
    ASSET_SOUNDS = 32
};

#define PLAYER_TILES 32 // where the tiles in ASSET_PLAYER 0 start, after four palettes

// ASSET_START: x, y, experience to level 2 for characters 0-7, song
#define START_EXPERIENCE 4
#define START_SONG 12
#define START_SIZE 13

// ASSET_RULES: variation in percent, destination (x, y, facing, song), herbs,
// what the story changes (see state.h), two more destinations,
// all colours of the NES, whether flashes are soft
#define RULES_HOOK 128
#define RULES_HERBS 134
#define RULES_STORY 135
#define RULES_DEFEAT 139
#define RULES_COLORS 151
#define RULES_SOFT 279

typedef struct {
    uint8_t name[16]; // zero-terminated characters
    uint8_t flags; // for PSI: the level at which character 1 learns it...
    uint8_t equipment; // ...and character 2
    uint8_t action, battle_action;
    uint16_t price; // for PSI: its cost in the upper byte
    uint8_t unused[10];
} item_t;
#define ITEM_PLACE 16 // offset of a place's destination, x and y as in a door

typedef struct {
    uint8_t type;
    uint8_t id;
    uint16_t bank;
    const uint8_t *data;
    uint16_t length;
} asset_t;

uint8_t pack_valid(void);
// These leave the mapped bank alone, so banked code may call them.
// Copies the matching entry to *out. Returns 0 if there is none.
uint8_t pack_find(uint8_t type, uint8_t id, asset_t *out);
void pack_read(uint8_t type, uint8_t id, uint16_t offset, void *to, uint8_t length);
uint8_t pack_byte(const asset_t *asset, uint16_t offset);
// Maps the asset's bank so asset->data can be read directly.
void pack_map(const asset_t *asset);
// Copies one 64-tile NES CHR bank to VRAM bank 1 at address (page << 8). With the
// display on it waits for vertical blank.
void pack_load_chr_bank(uint8_t bank, uint8_t page);

#endif
