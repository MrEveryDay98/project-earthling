// Pictures from the source game's ROM. For code in bank 6 only.
#ifndef PICTURE_H
#define PICTURE_H
#include <gb/gb.h>

enum { PICTURE_PRODUCER, PICTURE_AUTHOR, PICTURE_TITLE, PICTURE_MAP };

#define PICTURE_SPRITE_PALETTE 4

// ASSET_PICTURE starts with this. Then follow four background palettes and the
// one for sprites, tile numbers, palette numbers, both by row, and the tiles.
typedef struct {
    uint8_t width, height; // in tiles
    uint8_t tiles; // 0 = 256
    uint8_t first; // tile that only sprites use, in VRAM bank 1
    uint8_t sprite_x, sprite_y; // where they belong, in tiles
    uint8_t song; // 0 = keep playing
} picture_t;

void picture_hide(void); // makes the screen black, without sprites and window
// Shows a picture at the background's top left. Returns 0 if it does not exist.
uint8_t picture_show(uint8_t id, picture_t *out);

#endif
