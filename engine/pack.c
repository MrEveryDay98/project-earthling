#include "pack.h"
#include <gb/cgb.h>
#include <string.h>

// Code in bank 0 may map any bank at any time. Banked code cannot, and only calls
// functions that put back the bank they found (KEEP_BANK, RESTORE_BANK).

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
    KEEP_BANK;
    const asset_t *entry;
    uint8_t left;
    SWITCH_ROM(PACK_BANK);
    entry = HEADER->entries;
    for (left = HEADER->count; left; left--, entry++) {
        if (entry->type == type && entry->id == id) {
            memcpy(out, entry, sizeof(asset_t));
            break;
        }
    }
    RESTORE_BANK;
    return left != 0;
}

void pack_map(const asset_t *asset) {
    SWITCH_ROM_MBC5(asset->bank);
}

void pack_read(uint8_t type, uint8_t id, uint16_t offset, void *to, uint8_t length) {
    KEEP_BANK;
    asset_t asset;
    if (pack_find(type, id, &asset)) {
        pack_map(&asset);
        memcpy(to, asset.data + offset, length);
    }
    RESTORE_BANK;
}

uint8_t pack_byte(const asset_t *asset, uint16_t offset) {
    KEEP_BANK;
    uint8_t value;
    pack_map(asset);
    value = asset->data[offset];
    RESTORE_BANK;
    return value;
}

void pack_load_chr(uint8_t id) {
    KEEP_BANK;
    asset_t chr;
    if (!pack_find(ASSET_CHR, id, &chr)) {
        RESTORE_BANK;
        return;
    }
    pack_map(&chr);
    VBK_REG = VBK_BANK_1;
    set_bkg_data(0, 128, chr.data);
    set_bkg_data(128, 128, chr.data + 0x800);
    VBK_REG = VBK_BANK_0;
    RESTORE_BANK;
}

void pack_load_chr_bank(uint8_t bank, uint8_t page) {
    asset_t chr;
    uint16_t source;
    uint8_t line, fits;
    if (!pack_find(ASSET_CHR, bank >> 2, &chr)) return;
    pack_map(&chr);
    source = (uint16_t)chr.data + ((uint16_t)(bank & 3) << 10);
    VBK_REG = VBK_BANK_1;
    HDMA1_REG = source >> 8;
    HDMA2_REG = (uint8_t)source;
    HDMA3_REG = page;
    HDMA4_REG = 0;
    // 64 tiles by general-purpose DMA take half of the vertical blank. An
    // interrupt may have used up the first half, so then wait for the next.
    while (1) {
        CRITICAL {
            line = LY_REG;
            fits = !(LCDC_REG & LCDCF_ON) || (line >= 144 && line < 148);
            if (fits) HDMA5_REG = 63;
        }
        if (fits) break;
        vsync();
    }
    VBK_REG = VBK_BANK_0;
}
