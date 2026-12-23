#pragma bank 6
#include "picture.h"

#include <gb/cgb.h>

#include "pack.h"

#define TILE 16
#define CHUNK 8 // tiles copied at once

static const palette_color_t black[16] = {0};

void picture_hide(void) {
    uint8_t i;
    vsync();
    HIDE_WIN;
    set_bkg_palette(0, 4, black);
    for (i = 0; i != 40; i++) move_sprite(i, 0, 0);
}

uint8_t picture_show(uint8_t id, picture_t *out) {
    static uint8_t buffer[CHUNK * TILE];
    asset_t asset;
    uint8_t y, i;
    uint16_t at = sizeof(picture_t) + 5 * 8;
    if (!pack_find(ASSET_PICTURE, id, &asset)) return 0;
    picture_hide();
    move_bkg(0, 0);
    pack_read(ASSET_PICTURE, id, 0, out, sizeof(picture_t));
    for (y = 0; y != out->height; y++, at += out->width) {
        pack_read(ASSET_PICTURE, id, at, buffer, out->width);
        set_bkg_tiles(0, y, out->width, 1, buffer);
    }
    VBK_REG = VBK_ATTRIBUTES;
    for (y = 0; y != out->height; y++, at += out->width) {
        pack_read(ASSET_PICTURE, id, at, buffer, out->width);
        for (i = 0; i != out->width; i++) buffer[i] |= BKGF_BANK1;
        set_bkg_tiles(0, y, out->width, 1, buffer);
    }
    i = 0; // still in VRAM bank 1
    do {
        pack_read(ASSET_PICTURE, id, at, buffer, sizeof(buffer));
        set_bkg_data(i, CHUNK, buffer);
        at += sizeof(buffer);
        i += CHUNK;
    } while (i && (!out->tiles || i < out->tiles));
    VBK_REG = VBK_TILES;
    pack_read(ASSET_PICTURE, id, sizeof(picture_t), buffer, 5 * 8);
    vsync();
    set_bkg_palette(0, 4, (const palette_color_t *)buffer);
    set_sprite_palette(PICTURE_SPRITE_PALETTE, 1, (const palette_color_t *)(buffer + 4 * 8));
    SHOW_BKG;
    DISPLAY_ON;
    return 1;
}
