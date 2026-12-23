#pragma bank 4
// The scene before the last battle: something rises behind the horizon. Data from
// earthling/ship.py.
#include "ship.h"

#include <gb/cgb.h>

#include "actors.h"
#include "effects.h"
#include "music.h"
#include "pack.h"
#include "screens.h"

#define SCENE 2 // number in ASSET_BATTLE
#define CHR 0x50 // of the picture; the first rows of the ship have their own tiles
#define COLUMNS 20
#define SKY 12 // rows
#define GROUND 7
#define ABOVE 2 // lines the ground starts higher, as grass leaves them black
#define ROW (2 * COLUMNS) // bytes: tiles, then attributes

#define SONG 0x0B
#define SILENCE 0x3F
#define BRIGHT 66 // frames in one colour, and loading
#define AFTER 180
#define DARK 60 // before the battle

// The script: pairs of frames and what happens; ends with 0 frames.
#define SCRIPT_RISE 0x80 // a line every 4 frames
#define SCRIPT_FLASH 0x03 // first, in this colour

#define FLASH 2 // frames
#define GLOW 8 // soft flashes: steps up and down, up to a quarter of the colour

typedef struct {
    palette_color_t flashes[4]; // 0: the one the world fades to
    palette_color_t colours[16];
    uint8_t tiles, blank;
    uint8_t script[24];
} scene_t;

static scene_t scene;
static palette_color_t colours[64];
static uint8_t cells[ROW];
static uint8_t glow; // steps left
static palette_color_t glowing;

static void read_row(uint8_t row) {
    pack_read(ASSET_BATTLE, SCENE, sizeof(scene) + (uint16_t)row * ROW, cells, ROW);
}

static void load(void) {
    uint8_t i;
    uint16_t at = 0;
    for (i = 0; i != 4; i++) pack_load_chr_bank(CHR + i, i < 2 ? 0x90 + (i << 2) : 0x80 + (i << 2));
    for (i = 0; scene.script[i]; i += 2)
        if (scene.script[i + 1] & SCRIPT_RISE) at += scene.script[i] >> 2;
    at = sizeof(scene) + (GROUND + (at >> 3)) * ROW;
    for (i = 0; i != scene.tiles; i++, at += 16) {
        pack_read(ASSET_BATTLE, SCENE, at, cells, 16);
        set_bkg_data(i, 1, cells);
    }
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(0, 0, 32, 32, BKGF_BANK1);
    VBK_REG = VBK_TILES;
    fill_bkg_rect(0, 0, 32, 32, scene.blank);
    move_bkg(0, 0);
    for (i = 0; i != GROUND; i++) {
        read_row(i);
        VBK_REG = VBK_ATTRIBUTES;
        set_win_tiles(0, i, COLUMNS, 1, cells + COLUMNS);
        VBK_REG = VBK_TILES;
        set_win_tiles(0, i, COLUMNS, 1, cells);
    }
    move_win(DEVICE_WINDOW_PX_OFFSET_X, (SKY << 3) - ABOVE);
}

// The party stands on the horizon and looks up.
static void place_party(void) {
    static const uint8_t place_x[FIRST_ACTOR] = {72, 56, 88, 72};
    static const uint8_t place_y[FIRST_ACTOR] = {89, 105, 105, 121};
    const actor_t *actor = actors;
    OAM_item_t *item = shadow_OAM;
    uint8_t i, j, sprite[4];
    for (i = 0; i != 40; i++) shadow_OAM[i].y = 0;
    for (i = 0; i != FIRST_ACTOR; i++, actor++) {
        if (actor->r.sprites != 4) continue;
        for (j = 0; j != 16; j += 4, item++) {
            pack_read(ASSET_FRAMES, actor->r.chunk, actor->r.frames + j, sprite, 4);
            item->x = place_x[i] + 8 + sprite[0];
            item->y = place_y[i] + 16 + sprite[1];
            item->tile = sprite[2];
            item->prop = sprite[3];
        }
    }
}

static palette_color_t dim(palette_color_t colour, uint8_t strength) {
    uint8_t red = (uint8_t)colour & 31, green = (uint8_t)(colour >> 5) & 31;
    uint8_t blue = (uint8_t)(colour >> 10);
    return RGB(red * strength >> 5, green * strength >> 5, blue * strength >> 5);
}

static void backdrop(palette_color_t colour) {
    uint8_t i;
    vsync();
    for (i = 0; i != 4; i++) set_bkg_palette_entry(i, 0, colour);
}

static void wait(uint8_t frames) {
    for (; frames; frames--) {
        if (glow) {
            glow--;
            backdrop(dim(glowing, glow < GLOW ? glow : 2 * GLOW - glow));
        } else {
            vsync();
        }
    }
}

static void rise(void) {
    uint8_t soft, count, mode, row = SKY;
    const uint8_t *script = scene.script;
    pack_read(ASSET_RULES, 0, RULES_SOFT, &soft, 1);
    while ((count = *script++)) {
        mode = *script++;
        if (mode & SCRIPT_FLASH) {
            glowing = scene.flashes[mode & SCRIPT_FLASH];
            if (soft) glow = 2 * GLOW;
            else backdrop(glowing);
            wait(FLASH - 1);
            if (soft) wait(1);
            else backdrop(0);
        }
        for (; count; count -= 4) {
            wait(4);
            if (!(mode & SCRIPT_RISE)) continue;
            if (!(SCY_REG & 7)) { // the next one comes up
                read_row(row - SKY + GROUND);
                VBK_REG = VBK_ATTRIBUTES;
                set_bkg_tiles(0, row & 31, COLUMNS, 1, cells + COLUMNS);
                VBK_REG = VBK_TILES;
                set_bkg_tiles(0, row & 31, COLUMNS, 1, cells);
                row++;
            }
            SCY_REG++;
        }
    }
}

void ship_rise(void) BANKED {
    uint8_t i;
    pack_read(ASSET_BATTLE, SCENE, 0, &scene, sizeof(scene));
    glow = 0;
    effect_fade(scene.flashes[0]);
    screen_hide(scene.flashes[0]);
    music_play(SONG);
    load();
    place_party();
    for (i = 0; i != 16; i++) colours[i] = scene.colours[i];
    pack_read(ASSET_PLAYER, 0, 0, colours + 32, 32);
    wait(BRIGHT);
    SHOW_WIN;
    SHOW_SPRITES;
    effect_appear(scene.flashes[0], colours);
    rise();
    music_play(SILENCE);
    wait(AFTER);
    effect_fade(0);
    screen_hide(0);
    HIDE_WIN;
    wait(DARK);
    dialogue_colours();
}
