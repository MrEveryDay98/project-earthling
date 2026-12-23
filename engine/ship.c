#pragma bank 4
// The scenes before and after the last battle: something rises behind the horizon, sinks
// and rushes past. Data from earthling/ship.py.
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
#define BRIGHT 66 // frames in one colour, or black, and loading
#define AFTER 180
#define DARK 60 // before the battle
#define AFTER_RUSH 130

// A script: pairs of frames and what happens; ends with 0 frames.
#define SCRIPT_MOVE 0x80 // up, by a line every 4 frames
#define SCRIPT_DOWN 0x40 // the other way
#define SCRIPT_FAST 0x20 // a line every frame, and twice as fast with each of these
#define SCRIPT_SHAKE 0x04
#define SCRIPT_FLASH 0x03 // first, in this colour
#define SHAKE 2 // pixels
#define SOUND_SHAKE (SOUND_NOISE + 10)
#define SOUND_RUSH (SOUND_NOISE + 9)
#define SOUND_RUSH_TOO (SOUND_BOTH + 1)

#define FLASH 2 // frames
#define GLOW 8 // soft flashes: steps up and down, up to a quarter of the colour

typedef struct {
    palette_color_t flashes[4]; // 0: the one the world fades to
    palette_color_t colours[16];
    uint8_t tiles, blank;
    uint8_t rows; // of the ship, below the sky
    uint8_t risen; // how many are up after the battle
    uint8_t scripts[56];
} scene_t;

static scene_t scene;
static palette_color_t colours[64];
static uint8_t cells[ROW];
static uint8_t glow; // steps left
static palette_color_t glowing;
static int16_t top; // the line of the picture at the top of the screen, 0: all of it is sky
static const uint8_t *script;

static void read_row(uint8_t row) {
    pack_read(ASSET_BATTLE, SCENE, sizeof(scene) + (uint16_t)row * ROW, cells, ROW);
}

static void draw_row(uint8_t at) { // from the top of the picture, sky included
    uint8_t row = at & 31;
    at -= SKY; // a large number if it is negative
    if (at >= scene.rows) {
        VBK_REG = VBK_TILES;
        fill_bkg_rect(0, row, COLUMNS, 1, scene.blank);
        return;
    }
    read_row(at + GROUND);
    VBK_REG = VBK_ATTRIBUTES;
    set_bkg_tiles(0, row, COLUMNS, 1, cells + COLUMNS);
    VBK_REG = VBK_TILES;
    set_bkg_tiles(0, row, COLUMNS, 1, cells);
}

static void load(uint8_t risen) {
    uint8_t i;
    uint16_t at = sizeof(scene) + (uint16_t)(GROUND + scene.rows) * ROW;
    for (i = 0; i != 4; i++) pack_load_chr_bank(CHR + i, i < 2 ? 0x90 + (i << 2) : 0x80 + (i << 2));
    for (i = 0; i != scene.tiles; i++, at += 16) {
        pack_read(ASSET_BATTLE, SCENE, at, cells, 16);
        set_bkg_data(i, 1, cells);
    }
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(0, 0, 32, 32, BKGF_BANK1);
    VBK_REG = VBK_TILES;
    fill_bkg_rect(0, 0, 32, 32, scene.blank);
    top = risen << 3;
    move_bkg(0, top);
    for (i = risen; i != risen + SKY; i++) draw_row(i);
    for (i = 0; i != GROUND; i++) {
        read_row(i);
        VBK_REG = VBK_ATTRIBUTES;
        set_win_tiles(0, i, COLUMNS, 1, cells + COLUMNS);
        set_win_tile_xy(COLUMNS, i, cells[ROW - 1]); // seen while it shakes
        VBK_REG = VBK_TILES;
        set_win_tiles(0, i, COLUMNS, 1, cells);
        set_win_tile_xy(COLUMNS, i, cells[COLUMNS - 1]);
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

static void move(uint8_t mode) {
    if (mode & SCRIPT_DOWN) {
        if (!top) return;
        if (!(top & 7)) draw_row((uint8_t)(top >> 3) - 1); // the next one comes into view
        top--;
    } else {
        if (top == (scene.rows + SKY) << 3) return; // all of it is gone
        if (!(top & 7)) draw_row((uint8_t)(top >> 3) + SKY);
        top++;
    }
    SCY_REG = top;
}

// Goes on with the next script.
static void run(void) {
    uint8_t soft, count, mode, i, fast = 0;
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
        if (mode & SCRIPT_FAST) fast = fast ? fast << 1 : 1;
        while (count--) {
            wait(1);
            if (mode & SCRIPT_MOVE) {
                if (fast) for (i = fast; i; i--) move(mode);
                else if (!(count & 3)) move(mode);
            }
            if ((mode & SCRIPT_SHAKE) && (count & 1)) {
                SCX_REG ^= SHAKE;
                WX_REG ^= DEVICE_WINDOW_PX_OFFSET_X ^ (DEVICE_WINDOW_PX_OFFSET_X - SHAKE);
                sound_play(SOUND_SHAKE);
            }
        }
    }
}

// Everything stands still in the first picture.
static void open(uint8_t after) {
    uint8_t i;
    music_play(SONG);
    load(after ? scene.risen : 0);
    place_party();
    for (i = 0; i != 16; i++) colours[i] = scene.colours[i];
    pack_read(ASSET_PLAYER, 0, 0, colours + 32, 32);
    wait(BRIGHT);
    SHOW_WIN;
    SHOW_SPRITES;
    effect_appear(after ? 0 : scene.flashes[0], colours);
}

static void close(void) {
    effect_fade(0);
    screen_hide(0);
    HIDE_WIN;
}

void ship_rise(void) BANKED {
    pack_read(ASSET_BATTLE, SCENE, 0, &scene, sizeof(scene));
    glow = 0;
    effect_fade(scene.flashes[0]);
    screen_hide(scene.flashes[0]);
    script = scene.scripts;
    open(0);
    run();
    music_play(SILENCE);
    wait(AFTER);
    close();
    wait(DARK);
    dialogue_colours();
}

void ship_sink(void) BANKED {
    pack_read(ASSET_BATTLE, SCENE, 0, &scene, sizeof(scene));
    glow = 0;
    script = scene.scripts;
    while (*script) script += 2; // the one before the battle
    script++;
    actors_load_tiles(); // the battle had other ones
    open(1);
    run();
    music_play(SILENCE);
    run();
    sound_play(SOUND_RUSH);
    sound_play(SOUND_RUSH_TOO);
    run();
    wait(AFTER_RUSH);
    close();
    dialogue_colours();
}
