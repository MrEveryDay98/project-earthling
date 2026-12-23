// Asset pack reader. Keep in sync with earthling/pack.py.
#ifndef PACK_H
#define PACK_H
#include <gb/gb.h>

#define PACK_BANK 4
#define PACK_VERSION 1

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
    ASSET_ITEMS
};

typedef struct {
    uint8_t type;
    uint8_t id;
    uint16_t bank;
    const uint8_t *data;
    uint16_t length;
} asset_t;

uint8_t pack_valid(void);
// Copies the matching entry to *out. Returns 0 if there is none.
uint8_t pack_find(uint8_t type, uint8_t id, asset_t *out);
// Maps the asset's bank so asset->data can be read directly.
void pack_map(const asset_t *asset);
void pack_load_chr(uint8_t id); // 256 tiles into VRAM bank 1
// Copies one 64-tile NES CHR bank to VRAM bank 1 at address (page << 8). With the
// display on, call it right after vsync(): the DMA fits inside vertical blank.
void pack_load_chr_bank(uint8_t bank, uint8_t page);

#endif
