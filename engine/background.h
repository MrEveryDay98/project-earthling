// What moves behind the enemies in battles, if the player wants it: see
// earthling/backgrounds.py for how it is made.
#ifndef BACKGROUND_H
#define BACKGROUND_H
#include <gb/gb.h>

#define PLACES 4 // for enemies

typedef struct {
    uint8_t x, y; // tiles
    uint8_t rows, columns;
    uint8_t tile; // the first of its CHR bank
    uint8_t palette;
    uint16_t shape; // offset of its tile numbers
    uint8_t behind;
    // For each of its tiles, if there is a background: 0 for its own, CELL_EMPTY for
    // none, or an edge, the one that has the background around the enemy
    uint8_t cells[64];
} place_t;
#define CELL_EMPTY 0xFF

// In VRAM bank 0: 2x4 tiles that repeat, then those with edges of enemies
#define BACKGROUND_TILE(x, y) ((uint8_t)((y) & 3) << 1 | (uint8_t)((x) & 1))
#define BACKGROUND_EDGES 8
#define BACKGROUND_PALETTE 5
#define MAX_EDGES 112

extern uint8_t background_on;
extern uint8_t background_motion; // 0 stops it
// Of each edge: the palette, and the tile of the sprite that has the enemy if the edge has
// no colours left for it, or 0
extern uint8_t background_palettes[MAX_EDGES];
extern uint8_t background_sprites[MAX_EDGES];

// For code in bank 10 only.
// Loads and starts it, if there is one, but in black.
void background_open(uint8_t battle, place_t *places);
void background_appear(void);
// The tile to show instead of this edge where an enemy in front uses a sprite, which is
// see-through where it is black. The cell is that enemy's.
uint8_t background_cover(uint8_t edge, uint8_t place, uint8_t cell);

#endif
