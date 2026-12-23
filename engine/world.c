// The scrolling world: map decoding, collision, doors and the player.
//
// Positions are metatiles, as in the source game. The camera keeps the top left
// corner of the player's metatile mid-screen, so 10x10 metatiles cover the view
// at rest and each step draws one incoming edge. The 32x32 hardware tilemap
// acts as a 16x16-metatile ring buffer.
#include <gb/cgb.h>
#include <gb/gb.h>
#include <string.h>

#include "actors.h"
#include "command.h"
#include "effects.h"
#include "motion.h"
#include "music.h"
#include "pack.h"
#include "screens.h"
#include "script.h"
#include "state.h"

#define WORLD_SIZE 1024 // metatiles per side
#define REGIONS 8
#define NONE 0xFF
#define DOOR_AUDIBLE 0x80
#define DOOR_ANY_SIDE 4

// Region layout
#define SECTORS 0x2000
// Tileset layout
#define BLOCK_PALETTES 0x400
#define METATILE_TILES 0x800
#define METATILE_COLLISION 0xA00
// Area layout
#define AREA_FILL_BLOCK 32
#define AREA_SIZE 33
#define PLAYER_TILES 32 // after the palettes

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
    uint8_t facing; // needed to go in, or DOOR_ANY_SIDE; bit 7: with a sound
} door_t;

typedef struct {
    uint8_t tiles[4];
    uint8_t attributes;
    uint8_t collision;
} cell_t;

static asset_t regions[REGIONS]; // data == 0 where a region does not exist
static asset_t tilesets[2];
static asset_t doors;

static sector_t current; // the sector the player is in
static uint8_t actor_list; // the object list loaded
static uint8_t fill_block;
static palette_color_t colours[16]; // of the area
static uint8_t hidden; // by screen_hide()
static uint8_t way_back; // after a warp, held keys for it do nothing

#define MESSAGE_NOBODY_THERE 901

const int8_t step_x[4] = {0, 1, 0, -1};
const int8_t step_y[4] = {-1, 0, 1, 0};

// 0 outside of the world. Bytes are shifted where possible: words take the CPU long.
static const asset_t *region_at(uint16_t x, uint16_t y) {
    const asset_t *region;
    if ((uint8_t)(x >> 8) >= WORLD_SIZE >> 8 || (uint8_t)(y >> 8) >= WORLD_SIZE >> 8) return 0;
    region = regions + (uint8_t)((uint8_t)(y >> 8) << 1 | (uint8_t)y >> 7);
    return region->data ? region : 0;
}

// Leaves the region mapped.
static const sector_t *find_sector(const asset_t *region, uint16_t x, uint8_t y) {
    uint8_t column = (uint8_t)(x >> 8) << 4 | (uint8_t)x >> 4;
    column <<= 2; // without this variable, SDCC takes the byte for a signed one
    pack_map(region);
    return (const sector_t *)(region->data + SECTORS + ((uint16_t)(y >> 4 & 7) << 8) + column);
}

static cell_t cell; // the last one read

static uint8_t find_block(uint16_t x, uint16_t y) {
    uint8_t block = fill_block;
    const asset_t *region = region_at(x, y);
    uint8_t column = (uint8_t)(x >> 8) << 6 | (uint8_t)x >> 2;
    // Neighbouring areas are hidden behind the fill block.
    if (region && find_sector(region, x, (uint8_t)y)->area == current.area)
        block = region->data[((uint16_t)((uint8_t)y >> 2 & 31) << 8) + column];
    if (block & 0x80) block = state.story[block & 3];
    return block;
}

// One of the 16 metatiles of a block.
static void read_cell(uint8_t block, uint8_t x, uint8_t y) {
    uint8_t half = block & 0x40, id;
    const uint8_t *tiles;
    const asset_t *asset = &tilesets[half != 0];
    pack_map(asset);
    tiles = asset->data + (((uint16_t)(block & 63) << 4) | ((y & 3) << 2) | (x & 3));
    id = *tiles;
    cell.attributes = BKGF_BANK1 | tiles[BLOCK_PALETTES];
    if (id & 0x80) { // borrowed from the other tileset
        half ^= 0x40;
        id &= 0x7F;
        asset = &tilesets[half != 0];
        pack_map(asset);
    }
    tiles = asset->data + METATILE_TILES + ((uint16_t)id << 2);
    cell.tiles[0] = *tiles++ | half;
    cell.tiles[1] = *tiles++ | half;
    cell.tiles[2] = *tiles++ | half;
    cell.tiles[3] = *tiles | half;
    cell.collision = asset->data[METATILE_COLLISION + id];
}

static uint16_t line_x, line_y; // what draw_line() draws next
static uint8_t line_down;       // whether that is a column

static void line_begin(uint8_t down) {
    line_x = PLAYER.r.x - VIEW_BEFORE;
    line_y = PLAYER.r.y - VIEW_BEFORE;
    line_down = down;
}

static void put_tiles(uint8_t x, uint8_t y, uint8_t count, const uint8_t *tiles) {
    if (line_down) set_bkg_tiles(x, y, 1, count, tiles);
    else set_bkg_tiles(x, y, count, 1, tiles);
}

// Draws metatiles to the right, or down.
static void draw_line(uint8_t count) {
    static uint8_t tiles[2][2 * VIEW], attributes[2 * VIEW]; // two rows or columns
    uint8_t x = ((uint8_t)line_x & 15) << 1, y = ((uint8_t)line_y & 15) << 1;
    uint8_t i, block = 0;
    count <<= 1;
    for (i = 0; i != count; i++) {
        if (!i || !((line_down ? (uint8_t)line_y : (uint8_t)line_x) & 3))
            block = find_block(line_x, line_y);
        read_cell(block, (uint8_t)line_x, (uint8_t)line_y);
        attributes[i] = cell.attributes;
        tiles[0][i] = cell.tiles[0];
        tiles[1][i] = cell.tiles[2 - line_down];
        i++;
        attributes[i] = cell.attributes;
        tiles[0][i] = cell.tiles[1 + line_down];
        tiles[1][i] = cell.tiles[3];
        if (line_down) line_y++;
        else line_x++;
    }
    for (i = 0; i != 2; i++) {
        VBK_REG = VBK_ATTRIBUTES;
        put_tiles(x, y, count, attributes);
        VBK_REG = VBK_TILES;
        put_tiles(x, y, count, tiles[i]);
        if (line_down) x++;
        else y++;
    }
}

// Makes the player's sector current, loading whatever differs from the last, or
// everything. RETURN does not put people back where they started.
enum { STEP, ARRIVE, RETURN };
static void enter_sector(uint8_t force) {
    sector_t next;
    asset_t area;
    uint8_t i, list;

    const asset_t *region = region_at(PLAYER.r.x, PLAYER.r.y);

    if (!region) return;
    memcpy(&next, find_sector(region, PLAYER.r.x, (uint8_t)PLAYER.r.y), sizeof(next));
    if (!force && next.area != current.area) return; // only doors change area
    for (i = 0; i != 2; i++) {
        if (force || next.chr[i] != current.chr[i]) {
            line_down = 0; // a column drawn ahead is no good any more
            pack_find(ASSET_TILESET, next.chr[i], &tilesets[i]);
            pack_load_chr_bank(next.chr[i], i ? 0x94 : 0x90);
        }
    }
    if (force || next.objects != current.objects) {
        if (!pack_find(ASSET_DOORS, next.objects, &doors)) doors.data = 0;
    }
    list = motion_busy & MOTION_HIDES_ACTORS ? NONE : next.objects;
    if (force == RETURN) {
        actors_load_tiles();
    } else if (force || (list != actor_list && !(motion_busy & MOTION_KEEPS_ACTORS))) {
        actor_list = list;
        actors_load(actor_list);
    }
    if (force && pack_find(ASSET_AREA, 0, &area)) {
        pack_map(&area);
        area.data += (uint16_t)next.area * AREA_SIZE;
        memcpy(colours, area.data, sizeof(colours));
        fill_block = area.data[AREA_FILL_BLOCK];
    }
    current = next;
}

static void present(void) {
    actors_update();
    actors_redraw();
    move_bkg((uint8_t)camera_x - DEVICE_SCREEN_PX_WIDTH / 2,
             (uint8_t)camera_y - DEVICE_SCREEN_PX_HEIGHT / 2);
}

void screen_hide(palette_color_t colour) {
    uint8_t i;
    vsync();
    HIDE_SPRITES;
    BCPS_REG = BCPSF_AUTOINC;
    for (i = 32; i; i--) {
        BCPD_REG = (uint8_t)colour;
        BCPD_REG = colour >> 8;
    }
    hidden = 1;
}

static void show(uint8_t back) {
    uint8_t i;
    if (!hidden) screen_hide(0);
    enter_sector(back ? RETURN : ARRIVE);
    if (back) motion_return();
    else {
        motion_arrive();
        way_back = PLAYER.r.facing ^ 2;
    }
    for (i = 0; i != VIEW; i++) {
        line_begin(0);
        line_y += i;
        draw_line(VIEW);
    }
    SPRITES_8x8;
    SHOW_BKG;
    present();
    set_bkg_palette(0, 4, colours); // still in vblank
    dialogue_colours();
    SHOW_SPRITES;
    hidden = 0;
}

uint8_t world_collision(uint16_t x, uint16_t y) {
    KEEP_BANK;
    read_cell(find_block(x, y), (uint8_t)x, (uint8_t)y);
    RESTORE_BANK;
    return cell.collision;
}

uint8_t world_in_list(uint16_t x, uint16_t y) {
    const sector_t *sector;
    const asset_t *region = region_at(x, y);
    if (!region) return 0;
    sector = find_sector(region, x, (uint8_t)y);
    return sector->objects == current.objects && sector->area == current.area;
}

uint8_t world_door(uint16_t x, uint16_t y, uint8_t enter) {
    KEEP_BANK;
    const door_t *door;
    uint8_t left, facing, found = DOOR_NONE;
    if (!doors.data) return DOOR_NONE;
    pack_map(&doors);
    door = (const door_t *)(doors.data + 1);
    for (left = doors.data[0]; left; left--, door++) {
        if (door->x == x && door->y == y) {
            found = DOOR_SHUT;
            facing = door->facing & 7;
            if (facing != PLAYER.r.facing && facing != DOOR_ANY_SIDE) break;
            found = DOOR_OPEN;
            if (!enter) break;
            if (door->facing & DOOR_AUDIBLE) sound_play(SOUND_DOOR);
            PLAYER.r.x = door->to_x;
            PLAYER.r.y = door->to_y;
            PLAYER.r.facing = door->to_facing;
            world_music(door->song);
            show(0);
            break;
        }
    }
    RESTORE_BANK;
    return found;
}

// Only the row or column that comes into view is drawn. There is no time for a column in
// the frame that begins to show it, so the next one is drawn ahead, in two halves.
void world_advance(int8_t dx, int8_t dy) {
    KEEP_BANK;
    uint8_t i, x, y, left = 0;
    if (dx | dy) {
        PLAYER.r.x += dx;
        PLAYER.r.y += dy;
        PLAYER.offset_x = -(dx << 4);
        PLAYER.offset_y = -(dy << 4);
        enter_sector(0);
        left = VIEW;
        if (dx) {
            x = line_down ? line_x : line_x + VIEW; // where the last line ended
            y = line_y;
            line_begin(1);
            if (dx > 0) line_x += VIEW - 1;
            if (x != (uint8_t)line_x || y != (uint8_t)(line_y + VIEW)) draw_line(VIEW);
            line_begin(1);
            line_x += dx > 0 ? VIEW : -1;
            // The next frame would begin while half of the sprites are moved.
            if (PLAYER.pace > 6) vsync();
        }
        if (dy) {
            line_begin(0);
            if (dy > 0) line_y += VIEW - 1; // cannot be seen yet
        }
    }
    for (i = 0; i < 16; i += PLAYER.pace) {
        present();
        if (left) {
            draw_line(PLAYER.pace > 4 ? VIEW : VIEW / 2);
            left -= PLAYER.pace > 4 ? VIEW : VIEW / 2;
        }
    }
    RESTORE_BANK;
}

void world_settle(void) {
    KEEP_BANK;
    enter_sector(0);
    RESTORE_BANK;
}

void actors_redraw(void) {
    actors_draw();
    vsync();
}

void world_warp(uint16_t x, uint16_t y, uint8_t direction) {
    KEEP_BANK;
    PLAYER.r.x = x;
    PLAYER.r.y = y;
    PLAYER.r.facing = direction;
    show(0);
    RESTORE_BANK;
}

void world_return(void) {
    KEEP_BANK;
    show(1);
    RESTORE_BANK;
}

void world_margin(void) {
    KEEP_BANK;
    line_begin(1);
    line_x += VIEW;
    draw_line(VIEW);
    RESTORE_BANK;
}

void world_tiles(uint8_t bank) {
    KEEP_BANK;
    pack_load_chr_bank(bank ? bank : current.chr[0], 0x90);
    pack_load_chr_bank(bank ? bank : current.chr[1], 0x94);
    RESTORE_BANK;
}

void world_music(uint8_t song) {
    if (song) state.song = song;
    music_play(song);
}

void world_store(void) {
    state.x = PLAYER.r.x;
    state.y = PLAYER.r.y;
    state.facing = PLAYER.r.facing;
}

uint8_t world_objects(void) {
    return current.objects;
}

uint8_t world_area(void) {
    return current.area;
}

uint8_t world_ahead(uint8_t flag) {
    return actor_at(PLAYER.r.x + step_x[PLAYER.r.facing], PLAYER.r.y + step_y[PLAYER.r.facing], flag);
}

// The source game has separate commands for talking and checking. Here one
// button talks, and checks if there was no answer.
static void talk(void) {
    uint8_t number = world_ahead(ACTOR_TALKS | ACTOR_GIFT);
    actor_t *actor;
    sound_play(SOUND_PRESS);
    if (number) {
        actor = actor_get(number);
        if (actor->r.flags & ACTOR_GIFT) {
            script_open_gift(number);
            return;
        }
        if (actor->r.flags & ACTOR_TURNS) {
            actor->r.facing = PLAYER.r.facing ^ 2;
            actors_redraw();
        }
        if (script_run(number, EVENT_TALK, PLAYER.r.facing)) return;
        if (script_run(number, EVENT_CHECK, PLAYER.r.facing)) return;
    }
    dialogue_show(MESSAGE_NOBODY_THERE);
    dialogue_close();
}

void world_init(void) {
    uint8_t i;
    asset_t player;
    for (i = 0; i != REGIONS; i++)
        if (!pack_find(ASSET_REGION, i, &regions[i])) regions[i].data = 0;
    if (pack_find(ASSET_PLAYER, 0, &player)) {
        pack_map(&player);
        set_sprite_palette(0, 4, (const palette_color_t *)player.data);
        set_sprite_data(0, 128, player.data + PLAYER_TILES);
    }
    PLAYER.r.x = state.x;
    PLAYER.r.y = state.y;
    PLAYER.r.facing = state.facing;
    world_music(state.song);
}

void world_run(void) {
    uint8_t keys, pressed, button, way, idle = 0, missed = 0, previous = 0xFF;
    show(0);
    while (1) {
        keys = joypad() | missed;
        missed = 0;
        button = motion_button(keys);
        pressed = motion_busy ? 0 : keys & ~previous;
        if (pressed & J_A) talk();
        else if (pressed & J_START) command_menu();
        else if ((pressed & (J_B | J_SELECT)) && button < BUTTON_RUN) command_button(button);
        if (pressed) keys = joypad();
        previous = keys;
        way = NONE;
        if (keys & J_DOWN) way = DOWN;
        else if (keys & J_UP) way = UP;
        else if (keys & J_LEFT) way = LEFT;
        else if (keys & J_RIGHT) way = RIGHT;
        if (way != way_back) {
            way_back = NONE;
            if (way != NONE && motion_step(way)) continue;
        }
        present();
        if (!(++idle & 15)) missed = effect_quake(); // standing still takes ticks too
    }
}
