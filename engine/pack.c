#include "pack.h"
#include <gb/cgb.h>
#include <string.h>

// All engine code lives in bank 0, so any bank may be mapped at any time.

typedef struct {
    char magic[4];
    uint8_t version;
    uint8_t count;
    asset_t entries[];
} pack_header_t;

#define HEADER ((const pack_header_t *)0x4000)

uint8_t pack_valid(void) {
    SWITCH_ROM(PACK_BANK);
    return memcmp(HEADER->magic, "ELPK", 4) == 0 && HEADER->version == PACK_VERSION;
}

uint8_t pack_find(uint8_t type, uint8_t id, asset_t *out) {
    const asset_t *entry;
    uint8_t left;
    SWITCH_ROM(PACK_BANK);
    entry = HEADER->entries;
    for (left = HEADER->count; left; left--, entry++) {
        if (entry->type == type && entry->id == id) {
            memcpy(out, entry, sizeof(asset_t));
            return 1;
        }
    }
    return 0;
}

void pack_map(const asset_t *asset) {
    SWITCH_ROM_MBC5(asset->bank);
}

void pack_load_chr(uint8_t id) {
    asset_t chr;
    if (!pack_find(ASSET_CHR, id, &chr)) return;
    pack_map(&chr);
    VBK_REG = VBK_BANK_1;
    set_bkg_data(0, 128, chr.data);
    set_bkg_data(128, 128, chr.data + 0x800);
    VBK_REG = VBK_BANK_0;
}

void pack_load_chr_bank(uint8_t bank, uint8_t upper) {
    asset_t chr;
    uint16_t source;
    if (!pack_find(ASSET_CHR, bank >> 2, &chr)) return;
    pack_map(&chr);
    source = (uint16_t)chr.data + ((uint16_t)(bank & 3) << 10);
    VBK_REG = VBK_BANK_1;
    HDMA1_REG = source >> 8;
    HDMA2_REG = (uint8_t)source;
    HDMA3_REG = upper ? 0x94 : 0x90;
    HDMA4_REG = 0;
    HDMA5_REG = 63; // general-purpose DMA, 64 tiles
    VBK_REG = VBK_BANK_0;
}
