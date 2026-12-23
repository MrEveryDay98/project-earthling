// The scrolling world: map decoding, collision, doors and the player.
//
// Positions are metatile corners, as in the source game: the player is drawn
// centred on (x*16, y*16). The camera keeps that point mid-screen, so 10x10
// metatiles cover the view at rest and each step draws one incoming edge. The
// 32x32 hardware tilemap acts as a 16x16-metatile ring buffer.
#include <gb/cgb.h>
#include <gb/gb.h>
#include <string.h>

#include "actors.h"
#include "command.h"
#include "music.h"
#include "pack.h"
#include "screens.h"
#include "script.h"
#include "state.h"

#define WORLD_SIZE 1024 // metatiles per side
#define REGIONS 8
#define NONE 0xFF

// Region layout
#define SECTORS 0x2000
// Tileset layout
#define BLOCK_PALETTES 0x400
#define METATILE_TILES 0x800
#define METATILE_COLLISION 0xA00
// Area layout
#define AREA_FILL_BLOCK 32
#define AREA_SIZE 33
// Player layout
#define PLAYER_FRAMES 32
#define PLAYER_TILES (PLAYER_FRAMES + 8 * 16)

#define VIEW 10
#define VIEW_BEFORE 5 // metatiles left of / above the player's corner

typedef struct {
    uint8_t area;
    uint8_t objects;
    uint8_t chr[2];
} sector_t;

typedef struct {
    uint16_t x, y;
    uint16_t to_x, to_y;
    uint8_t to_facing;
    uint8_t song;
} door_t;

typedef struct {
    uint8_t tiles[4];
    uint8_t attributes;
    uint8_t collision;
} cell_t;

static asset_t regions[REGIONS]; // data == 0 where a region does not exist
static asset_t tilesets[2];
static asset_t doors;
static asset_t player;
static uint8_t frames[8 * 16];

static sector_t current; // the sector the player is in
static uint8_t fill_block;
static uint16_t player_x, player_y;
static uint8_t facing, walk_frame;
static uint16_t pixel_x, pixel_y;

#define MESSAGE_NOBODY_THERE 901

const int8_t step_x[4] = {0, 1, 0, -1};
const int8_t step_y[4] = {-1, 0, 1, 0};

static uint8_t in_world(uint16_t x, uint16_t y) {
    return x < WORLD_SIZE && y < WORLD_SIZE && regions[(uint8_t)(y >> 7)].data;
}

static void read_sector(uint16_t x, uint16_t y, sector_t *out) {
    const asset_t *region = &regions[(uint8_t)(y >> 7)];
    pack_map(region);
    memcpy(out, region->data + SECTORS + ((uint16_t)((uint8_t)(y >> 4) & 7) << 8)
                    + ((uint8_t)(x >> 4) << 2), sizeof(sector_t));
}

static void read_cell(uint16_t x, uint16_t y, cell_t *out) {
    uint8_t block = fill_block, set, id, i;
    uint16_t index;
    const asset_t *asset;
    const uint8_t *tiles;
    sector_t sector;

    if (in_world(x, y)) {
        read_sector(x, y, &sector);
        // Neighbouring areas are hidden behind the fill block.
        if (sector.area == current.area) {
            asset = &regions[(uint8_t)(y >> 7)]; // still mapped
            block = asset->data[((uint16_t)((uint8_t)(y >> 2) & 31) << 8) + (uint8_t)(x >> 2)];
        }
    }
    set = (block >> 6) & 1;
    index = ((uint16_t)(block & 63) << 4) | (((uint8_t)y & 3) << 2) | ((uint8_t)x & 3);
    asset = &tilesets[set];
    pack_map(asset);
    id = asset->data[index];
    out->attributes = BKGF_BANK1 | asset->data[BLOCK_PALETTES + index];
    if (id & 0x80) { // metatile borrowed from the other tileset
        set ^= 1;
        id &= 0x7F;
        asset = &tilesets[set];
        pack_map(asset);
    }
    tiles = asset->data + METATILE_TILES + ((uint16_t)id << 2);
    for (i = 0; i != 4; i++) out->tiles[i] = tiles[i] | (set ? 64 : 0);
    out->collision = asset->data[METATILE_COLLISION + id];
}

static void draw_cell(uint16_t x, uint16_t y) {
    cell_t cell;
    uint8_t tx = ((uint8_t)x & 15) << 1, ty = ((uint8_t)y & 15) << 1;
    read_cell(x, y, &cell);
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(tx, ty, 2, 2, cell.attributes);
    VBK_REG = VBK_TILES;
    set_bkg_tiles(tx, ty, 2, 2, cell.tiles);
}

static void draw_edge(uint8_t direction) {
    uint16_t x = player_x - VIEW_BEFORE, y = player_y - VIEW_BEFORE;
    uint8_t i;
    if (direction == RIGHT) x += VIEW - 1;
    if (direction == DOWN) y += VIEW - 1;
    for (i = 0; i != VIEW; i++) {
        draw_cell(x, y);
        if (direction == LEFT || direction == RIGHT) y++;
        else x++;
    }
}

// Makes the player's sector current, loading whatever differs from the last.
static void enter_sector(uint8_t force) {
    sector_t next;
    asset_t area;
    uint8_t i;

    if (!in_world(player_x, player_y)) return;
    read_sector(player_x, player_y, &next);
    if (!force && next.area != current.area) return; // only doors change area
    for (i = 0; i != 2; i++) {
        if (force || next.chr[i] != current.chr[i]) {
            pack_find(ASSET_TILESET, next.chr[i], &tilesets[i]);
            if (!force) vsync();
            pack_load_chr_bank(next.chr[i], i ? 0x94 : 0x90);
        }
    }
    if (force || next.objects != current.objects) {
        if (!pack_find(ASSET_DOORS, next.objects, &doors)) doors.data = 0;
        actors_load(next.objects, !force);
    }
    if (force && pack_find(ASSET_AREA, 0, &area)) {
        pack_map(&area);
        area.data += (uint16_t)next.area * AREA_SIZE;
        set_bkg_palette(0, 4, (const palette_color_t *)area.data);
        fill_block = area.data[AREA_FILL_BLOCK];
    }
    current = next;
}

static void present(void) {
    actors_update(player_x, player_y);
    actors_draw(pixel_x, pixel_y, frames + ((uint8_t)(facing << 1 | walk_frame) << 4));
    vsync();
    move_bkg((uint8_t)pixel_x - DEVICE_SCREEN_PX_WIDTH / 2,
             (uint8_t)pixel_y - DEVICE_SCREEN_PX_HEIGHT / 2);
}

static void show(void) {
    uint8_t i, j;
    DISPLAY_OFF;
    enter_sector(1);
    pixel_x = player_x << 4;
    pixel_y = player_y << 4;
    for (j = 0; j != VIEW; j++)
        for (i = 0; i != VIEW; i++)
            draw_cell(player_x - VIEW_BEFORE + i, player_y - VIEW_BEFORE + j);
    SPRITES_8x8;
    SHOW_BKG;
    SHOW_SPRITES;
    DISPLAY_ON;
    present();
}

// Collision bits 0-3 block one quadrant of a metatile, bit 4 blocks all of it,
// and bit 5 makes the quadrants block sideways movement too.
uint8_t world_blocked(uint8_t direction, uint16_t from_x, uint16_t from_y) {
    cell_t target, here;
    uint8_t t, h;
    read_cell(from_x + step_x[direction], from_y + step_y[direction], &target);
    read_cell(from_x, from_y, &here);
    t = target.collision;
    h = here.collision;
    switch (direction) {
        case UP: return (t & 0x16) || (h & 0x09);
        case DOWN: return (t & 0x19) || (h & 0x06);
        case RIGHT:
            return (t & 0x30) == 0x10 || ((t & 0x20) && (t & 0x1C)) || ((h & 0x20) && (h & 0x03));
        default:
            return (t & 0x30) == 0x10 || ((t & 0x20) && (t & 0x13)) || ((h & 0x20) && (h & 0x0C));
    }
}

uint8_t world_in_list(uint16_t x, uint16_t y) {
    sector_t sector;
    if (!in_world(x, y)) return 0;
    read_sector(x, y, &sector);
    return sector.objects == current.objects && sector.area == current.area;
}

static uint8_t take_door(uint16_t x, uint16_t y) {
    const door_t *door;
    uint8_t left;
    if (!doors.data) return 0;
    pack_map(&doors);
    door = (const door_t *)(doors.data + 1);
    for (left = doors.data[0]; left; left--, door++) {
        if (door->x == x && door->y == y) {
            player_x = door->to_x;
            player_y = door->to_y;
            facing = door->to_facing;
            world_music(door->song);
            show();
            return 1;
        }
    }
    return 0;
}

static void step(uint8_t direction) {
    uint16_t x = player_x + step_x[direction], y = player_y + step_y[direction];
    uint8_t i, touched;
    facing = direction;
    if (take_door(x, y)) return;
    touched = actor_at(x, y, ACTOR_TALKS);
    if (actor_at(x, y, ACTOR_SOLID) || world_blocked(direction, player_x, player_y)) {
        // Triggers inside walls work too.
        if (touched) script_run(touched, EVENT_TOUCH, facing);
        return;
    }
    player_x = x;
    player_y = y;
    enter_sector(0);
    draw_edge(direction);
    for (i = 0; i != 16; i++) {
        pixel_x += step_x[direction];
        pixel_y += step_y[direction];
        if (i == 8) walk_frame ^= 1;
        present();
    }
    if (touched) script_run(touched, EVENT_TOUCH, facing);
}

void actors_redraw(void) {
    actors_draw(pixel_x, pixel_y, frames + ((uint8_t)(facing << 1 | walk_frame) << 4));
    vsync();
}

void world_warp(uint16_t x, uint16_t y, uint8_t direction) {
    KEEP_BANK;
    player_x = x;
    player_y = y;
    facing = direction;
    show();
    RESTORE_BANK;
}

void world_music(uint8_t song) {
    if (song) state.song = song;
    music_play(song);
}

void world_store(void) {
    state.x = player_x;
    state.y = player_y;
    state.facing = facing;
}

uint8_t world_area(void) {
    return current.area;
}

uint8_t world_ahead(uint8_t flag) {
    return actor_at(player_x + step_x[facing], player_y + step_y[facing], flag);
}

// The source game has separate commands for talking and checking. Here one
// button talks, and checks if there was no answer.
static void talk(void) {
    uint8_t number = world_ahead(ACTOR_TALKS | ACTOR_GIFT);
    actor_t *actor;
    if (number) {
        actor = actor_get(number);
        if (actor->r.flags & ACTOR_GIFT) {
            script_open_gift(number);
            return;
        }
        if (actor->r.flags & ACTOR_TURNS) {
            actor->r.facing = facing ^ 2;
            actors_redraw();
        }
        if (script_run(number, EVENT_TALK, facing)) return;
        if (script_run(number, EVENT_CHECK, facing)) return;
    }
    dialogue_show(MESSAGE_NOBODY_THERE);
    dialogue_close();
}

void world_init(void) {
    uint8_t i;
    for (i = 0; i != REGIONS; i++)
        if (!pack_find(ASSET_REGION, i, &regions[i])) regions[i].data = 0;
    if (pack_find(ASSET_PLAYER, 0, &player)) {
        pack_map(&player);
        set_sprite_palette(0, 4, (const palette_color_t *)player.data);
        memcpy(frames, player.data + PLAYER_FRAMES, sizeof(frames));
        set_sprite_data(0, 128, player.data + PLAYER_TILES);
    }
    player_x = state.x;
    player_y = state.y;
    facing = state.facing;
    world_music(state.song);
}

void world_run(void) {
    uint8_t keys, previous = J_SELECT;
    show();
    while (1) {
        keys = joypad();
        if (keys & ~previous & J_SELECT) return;
        if (keys & ~previous & J_A) {
            talk();
            keys = joypad();
        }
        if (keys & ~previous & J_START) {
            command_menu();
            keys = joypad();
        }
        previous = keys;
        if (keys & J_DOWN) step(DOWN);
        else if (keys & J_UP) step(UP);
        else if (keys & J_LEFT) step(LEFT);
        else if (keys & J_RIGHT) step(RIGHT);
        present();
    }
}
