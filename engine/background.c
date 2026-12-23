#pragma bank 10
#include "background.h"

#include <gb/cgb.h>
#include <string.h>

#include "battle.h"
#include "pack.h"
#include "state.h"

// ASSET_BACKGROUNDS 0, from earthling/backgrounds.py
#define MAX_PALETTES 5
typedef struct {
    uint8_t number;
    palette_color_t colour;
    uint8_t palettes[MAX_PALETTES]; // where << 4 | of the enemy << 2 | colour to replace
    uint16_t black; // offset of cells that have to stay as they are, or 0
} choice_t;
#define EDGES (165 * sizeof(choice_t)) // offsets for each enemy
#define EDGE_SIZE 10 // tile number, colours it can spare, 8 rows
#define NO_ENEMY 1 // instead of colours, if there is only the background and black
// The others have the frames of 4 backgrounds each and fill their banks.
#define FRAMES 32
#define SHOWN 3 // times that each frame is, or more if there are many edges
#define AT_ONCE 24 // edges to draw
#define COPIED 64 // edges that the DMA can do in one VBlank

#define INK 1 // the background's colour, in all palettes that have it

uint8_t background_on, background_motion;
uint8_t background_palettes[MAX_EDGES], background_sprites[MAX_EDGES];

static asset_t data;
static choice_t choice;
static uint8_t edges; // tiles that have an edge
static uint8_t origins[MAX_EDGES]; // the enemy's own tile
static uint8_t phases[MAX_EDGES]; // offset of the background's tile below, of 16 bytes

#define MAX_COVERS 32
static struct {
    uint8_t edge, place, cell, instead;
} covers[MAX_COVERS];
static uint8_t cover_count;

static uint8_t frame, part, parts;
static uint8_t frames_bank, frames_page;

// Each edge has 16 bytes in WRAM bank 2 at MASKS: 8 times the row's mask and the enemy's
// lower bits. At DRAWN is the tile as the next frame shows it.
// The stack is in bank 1, so while bank 2 is there, nothing can be called or interrupt,
// and only variables below 0xD000 exist. These are:
#define MASKS 0xD0
#define DRAWN 0xD8
static uint8_t bytes[16], bytes_edge, bytes_page;
static struct { // for draw_tiles()
    uint8_t edge, count;
    const uint8_t *phase;
    uint8_t low, high; // address of the frame
} job;
static uint8_t blocks; // for copy_edges()

// bytes[] to or from an edge
static void put_bytes(void) NONBANKED __naked {
    __asm
    ld a, (_bytes_edge)
    swap a
    ld e, a
    and a, #0x0F
    ld hl, #_bytes_page
    or a, (hl)
    ld d, a
    ld a, e
    and a, #0xF0
    ld e, a
    ld hl, #_bytes
    ld c, #16
    ld a, #2
    ldh (_SVBK_REG), a
00001$:
    ld a, (hl+)
    ld (de), a
    inc de
    dec c
    jr NZ, 00001$
    ld a, #1
    ldh (_SVBK_REG), a
    ret
    __endasm;
}

static void get_bytes(void) NONBANKED __naked {
    __asm
    ld a, (_bytes_edge)
    swap a
    ld e, a
    and a, #0x0F
    ld hl, #_bytes_page
    or a, (hl)
    ld d, a
    ld a, e
    and a, #0xF0
    ld e, a
    ld hl, #_bytes
    ld c, #16
    ld a, #2
    ldh (_SVBK_REG), a
00001$:
    ld a, (de)
    ld (hl+), a
    inc de
    dec c
    jr NZ, 00001$
    ld a, #1
    ldh (_SVBK_REG), a
    ret
    __endasm;
}

// Puts the background into edges. MASKS and DRAWN only differ in the upper half of the
// address, and 16 bytes never cross a page.
static void draw_tiles(void) NONBANKED __naked {
    __asm
    ld a, (_job)
    swap a
    ld l, a
    and a, #0x0F
    or a, #0xD0
    ld h, a
    ld a, l
    and a, #0xF0
    ld l, a
    ld a, #2
    ldh (_SVBK_REG), a
00001$:
    ld a, (_job + 2)
    ld e, a
    ld a, (_job + 3)
    ld d, a
    ld a, (de)
    ld b, a
    inc de
    ld a, e
    ld (_job + 2), a
    ld a, d
    ld (_job + 3), a
    ld a, (_job + 5)
    ld d, a
    ld a, (_job + 4)
    or a, b
    ld e, a         ; de = row of the background
    ld a, h
    add a, #0x08
    ld b, a
    ld c, l         ; bc = the tile
    .rept 8
    ld a, (de)
    inc e
    inc e
    and a, (hl)
    inc l
    or a, (hl)
    inc l
    ld (bc), a
    inc c
    inc c
    .endm
    ld a, l
    or a, a
    jr NZ, 00002$
    inc h
00002$:
    ld a, (_job + 1)
    dec a
    ld (_job + 1), a
    jr NZ, 00001$
    ld a, #1
    ldh (_SVBK_REG), a
    ret
    __endasm;
}

// Starts the DMA, which is set up, for as many blocks.
static void copy_edges(void) NONBANKED __naked {
    __asm
    ld a, (_blocks)
    dec a
    ld b, a
    ld a, #2
    ldh (_SVBK_REG), a
    ld a, b
    ldh (_HDMA5_REG), a
    ld a, #1
    ldh (_SVBK_REG), a
    ret
    __endasm;
}

// Draws AT_ONCE edges from this one on, for the next frame. Without interrupts!
static void draw_edges(uint8_t first) NONBANKED {
    uint8_t mapped = _current_bank;
    if (first >= edges) return;
    job.count = edges - first;
    if (job.count > AT_ONCE) job.count = AT_ONCE;
    job.edge = first;
    job.phase = phases + first;
    job.low = frame << 7;
    job.high = frames_page | frame >> 1;
    SWITCH_ROM_MBC5(frames_bank);
    draw_tiles();
    SWITCH_ROM_MBC5(mapped);
}

// Copies COPIED edges from this one on.
static void show_edges(uint8_t first) NONBANKED {
    if (first >= edges) return;
    blocks = edges - first;
    if (blocks > COPIED) blocks = COPIED;
    HDMA1_REG = DRAWN | first >> 4;
    HDMA2_REG = (uint8_t)(first << 4);
    first += BACKGROUND_EDGES;
    HDMA3_REG = 0x90 | first >> 4;
    HDMA4_REG = (uint8_t)(first << 4);
    copy_edges();
}

// Runs in the display's interrupt, as battles wait in too many places. Nothing else may
// use the DMA meanwhile. While a frame is shown, the next one's edges are drawn in parts.
static void animate(void) NONBANKED {
    uint8_t mapped, vram;
    if (!background_motion) return;
    vram = VBK_REG;
    VBK_REG = VBK_BANK_0;
    if (!part) {
        mapped = _current_bank;
        SWITCH_ROM_MBC5(frames_bank);
        HDMA1_REG = frames_page | frame >> 1;
        HDMA2_REG = (uint8_t)(frame << 7);
        HDMA3_REG = 0x90;
        HDMA4_REG = 0;
        HDMA5_REG = BACKGROUND_EDGES - 1;
        SWITCH_ROM_MBC5(mapped);
        show_edges(0);
        frame = frame + 1 & FRAMES - 1;
    } else if (part == 1) {
        show_edges(COPIED);
        if (background_motion == BACKGROUND_STILL) background_motion = 0;
    }
    VBK_REG = vram;
    if (background_motion != BACKGROUND_STILL) draw_edges(part * AT_ONCE);
    if (++part == parts) part = 0;
}

static void put(uint8_t page, uint8_t edge) {
    bytes_page = page;
    bytes_edge = edge;
    CRITICAL { put_bytes(); }
}

// Makes an edge with this mask. Unless a sprite has the enemy, its two colours become 2
// and 3.
static void make(uint8_t edge, uint8_t chr, uint8_t number, uint8_t spare, uint16_t mask) {
    uint8_t rows[16], tile[16], i, low, high;
    memset(rows, 0, sizeof(rows));
    if (spare) pack_read(ASSET_CHR, chr >> 2, (uint16_t)(chr & 3) << 10 | (uint16_t)number << 4, rows, 16);
    for (i = 0; i != 16; i += 2) {
        low = rows[i];
        high = rows[i + 1];
        tile[i] = 0;
        tile[i + 1] = low | high;
        bytes[i] = pack_byte(&data, mask++);
        bytes[i + 1] = spare == 3 ? high & ~low : low & high;
    }
    put(MASKS, edge);
    memcpy(bytes, tile, sizeof(bytes));
    put(DRAWN, edge);
}

// Returns where the palette is that this enemy's palette becomes if it can spare one of
// these colours, and which it is in the lower half, or 0.
static uint8_t find_palette(uint8_t palette, uint8_t spares) {
    uint8_t i, what;
    if (spares == NO_ENEMY) return BACKGROUND_PALETTE << 4;
    for (i = 0; i != MAX_PALETTES; i++) {
        what = choice.palettes[i];
        if (what && (what >> 2 & 3) == palette && (spares >> (what & 3) & 1))
            return (what & 0xF0) | (what & 3);
    }
    return 0;
}

static uint8_t tile_used[16]; // bits, for 128 on

static void find_used(const place_t *place) {
    uint8_t i, tile;
    if (place->tile < 128) return;
    for (i = 0; i != (uint8_t)(place->rows * place->columns); i++) {
        tile = battle_byte(place->shape + i) + place->tile & 127;
        tile_used[tile >> 3] |= 1 << (tile & 7);
    }
}

// Which tile sprites can use for this one of an enemy. Those of a third kind of enemy are
// out of their reach, so they get a place that the others leave unused.
static uint8_t find_sprite(uint8_t tile, uint8_t chr, uint8_t number) {
    uint8_t i, rows[16];
    if (tile >= 128) return tile;
    for (i = 0; i != edges; i++)
        if (origins[i] == tile && background_sprites[i]) return background_sprites[i];
    for (i = 0; tile_used[i >> 3] >> (i & 7) & 1; i++)
        if (i == 127) return 0;
    tile_used[i >> 3] |= 1 << (i & 7);
    pack_read(ASSET_CHR, chr >> 2, (uint16_t)(chr & 3) << 10 | (uint16_t)number << 4, rows, 16);
    i |= 128;
    VBK_REG = VBK_BANK_1;
    set_sprite_data(i, 1, rows);
    VBK_REG = VBK_BANK_0;
    return i;
}

static uint8_t stays_black(uint8_t number, uint8_t cell) {
    uint16_t at = choice.black;
    uint8_t count;
    if (!at) return 0;
    for (count = pack_byte(&data, at++); count; count--, at += 2)
        if (pack_byte(&data, at) == number && pack_byte(&data, at + 1) == cell) return 1;
    return 0;
}

static uint16_t find_enemy(uint8_t enemy) {
    uint16_t at = EDGES + ((uint16_t)enemy << 1);
    return pack_byte(&data, at) | (uint16_t)pack_byte(&data, at + 1) << 8;
}

static void load_edges(uint8_t number, place_t *place) {
    uint8_t numbers[64], empty[8]; // which edge a tile has + 1
    uint8_t enemy = battle_group.places[number].enemy;
    uint8_t chr, count, i, j, x, y, tile, phase, what, sprite, *cell = place->cells;
    uint16_t from, at, edge;
    from = find_enemy(enemy);
    memset(numbers, 0, sizeof(numbers));
    for (i = 0; i != 8; i++) empty[i] = pack_byte(&data, from++);
    count = pack_byte(&data, from++);
    for (i = 0, at = from; i != count; i++, at += EDGE_SIZE) numbers[pack_byte(&data, at)] = i + 1;
    chr = battle_byte(((uint16_t)enemy << 5) + ENEMY_CHR);
    at = place->shape;
    for (y = 0; y != place->rows; y++) {
        for (x = 0; x != place->columns; x++, cell++) {
            tile = battle_byte(at++);
            *cell = empty[tile >> 3] >> (tile & 7) & 1 ? CELL_EMPTY : 0;
            if (*cell || !numbers[tile]) continue;
            if (stays_black(number, cell - place->cells)) continue;
            edge = from + (uint16_t)(uint8_t)(numbers[tile] - 1) * EDGE_SIZE + 1;
            what = find_palette(place->palette, pack_byte(&data, edge));
            sprite = 0;
            i = tile + place->tile;
            if (!what) {
                sprite = find_sprite(i, chr, tile);
                if (!sprite) continue;
                what = BACKGROUND_PALETTE << 4;
            }
            phase = BACKGROUND_TILE(place->x + x, place->y + y) << 4;
            for (j = 0; j != edges; j++)
                if (origins[j] == i && phases[j] == phase && background_palettes[j] == what >> 4) break;
            if (j == edges) {
                if (edges == MAX_EDGES) continue;
                origins[j] = i;
                phases[j] = phase;
                background_palettes[j] = what >> 4;
                background_sprites[j] = sprite;
                make(j, chr, tile, what & 3, edge + 1);
                edges++;
            }
            *cell = BACKGROUND_EDGES + j;
        }
    }
}

// Where this place is in front of edges of the other one, there are edges that leave out
// both enemies.
static void load_covers(uint8_t number, const place_t *place, const place_t *behind) {
    uint8_t x, y, i, edge, tile, count, cell = 0, rows[8];
    uint16_t list = find_enemy(battle_group.places[number].enemy) + 8, at;
    for (y = place->y; y != place->y + place->rows; y++) {
        for (x = place->x; x != place->x + place->columns; x++, cell++) {
            i = x - behind->x;
            edge = y - behind->y;
            if (i >= behind->columns || edge >= behind->rows || place->cells[cell] == CELL_EMPTY) continue;
            edge = behind->cells[(uint8_t)(edge * behind->columns) + i];
            if (!edge || edge == CELL_EMPTY) continue;
            if (edges == MAX_EDGES || cover_count == MAX_COVERS) return;
            memset(rows, 0, sizeof(rows));
            tile = battle_byte(place->shape + cell);
            at = list;
            for (count = pack_byte(&data, at++); count; count--, at += EDGE_SIZE) {
                if (pack_byte(&data, at) != tile) continue;
                for (i = 0; i != 8; i++) rows[i] = pack_byte(&data, at + 2 + i);
                break;
            }
            covers[cover_count].edge = edge;
            covers[cover_count].place = number;
            covers[cover_count].cell = cell;
            covers[cover_count].instead = BACKGROUND_EDGES + edges;
            cover_count++;
            edge -= BACKGROUND_EDGES;
            origins[edges] = 0;
            phases[edges] = phases[edge];
            background_palettes[edges] = background_palettes[edge];
            background_sprites[edges] = background_sprites[edge];
            bytes_edge = edge;
            bytes_page = MASKS;
            CRITICAL { get_bytes(); }
            for (i = 0; i != 8; i++) bytes[(uint8_t)(i << 1)] &= rows[i];
            put(MASKS, edges);
            bytes_edge = edge;
            bytes_page = DRAWN;
            CRITICAL { get_bytes(); }
            put(DRAWN, edges);
            edges++;
        }
    }
}

uint8_t background_cover(uint8_t edge, uint8_t place, uint8_t cell) {
    uint8_t i;
    for (i = 0; i != cover_count; i++)
        if (covers[i].edge == edge && covers[i].place == place && covers[i].cell == cell)
            return covers[i].instead;
    return edge;
}

// The palettes with this strength of the background's colour, of 32
static void colour(uint8_t strength) {
    palette_color_t tone = battle_dim(choice.colour, strength);
    uint8_t i;
    vsync();
    set_bkg_palette_entry(BACKGROUND_PALETTE, INK, tone);
    for (i = 0; i != MAX_PALETTES; i++)
        if (choice.palettes[i]) set_bkg_palette_entry(choice.palettes[i] >> 4, INK, tone);
}

static void load_palettes(void) {
    palette_color_t own[4], mixed[4];
    uint8_t i, j, what, *to;
    memset(mixed, 0, sizeof(mixed));
    set_bkg_palette(BACKGROUND_PALETTE, 1, mixed);
    for (i = 0; i != MAX_PALETTES; i++) {
        what = choice.palettes[i];
        if (!what) continue;
        pack_read(ASSET_BATTLE, 0, DATA_PALETTES + ((uint16_t)battle_group.palettes << 6)
                  + (uint8_t)((what & 0x0C) << 1), own, sizeof(own));
        to = (uint8_t *)(mixed + INK + 1);
        for (j = 1; j != 4; j++) {
            if (j == (what & 3)) continue;
            *(palette_color_t *)to = own[j];
            to += sizeof(palette_color_t);
        }
        set_bkg_palette(what >> 4, 1, mixed);
    }
}

void background_open(uint8_t battle, place_t *places) {
    static uint8_t ready;
    uint8_t row[16], i, y;
    asset_t frames;
    background_on = state.backgrounds != BACKGROUND_OFF;
    if (!background_on) return;
    pack_find(ASSET_BACKGROUNDS, 0, &data);
    pack_read(ASSET_BACKGROUNDS, 0, (uint16_t)battle * sizeof(choice), &choice, sizeof(choice));
    pack_find(ASSET_BACKGROUNDS, 1 + (choice.number >> 2), &frames);
    frames_bank = frames.bank;
    frames_page = 0x40 | (choice.number & 3) << 4;
    edges = cover_count = 0;
    memset(tile_used, 0, sizeof(tile_used));
    for (i = 0; i != PLACES; i++)
        if (battle_group.places[i].enemy != NOBODY) find_used(places + i);
    for (i = 0; i != PLACES; i++)
        if (battle_group.places[i].enemy != NOBODY) load_edges(i, places + i);
    for (i = 0; i != PLACES; i++) {
        if (battle_group.places[i].enemy == NOBODY || places[i].behind) continue;
        for (y = 0; y != PLACES; y++)
            if (battle_group.places[y].enemy != NOBODY && places[y].behind) load_covers(i, places + i, places + y);
    }
    load_palettes();
    // The whole layer, as it shakes
    for (y = 0; y != 32; y++) {
        for (i = 0; i != 16; i++) row[i] = BACKGROUND_TILE(i, y);
        set_bkg_tiles(0, y, 16, 1, row);
        set_bkg_tiles(16, y, 16, 1, row);
    }
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(0, 0, 32, 32, BACKGROUND_PALETTE);
    VBK_REG = VBK_TILES;
    frame = part = 0;
    parts = (edges + AT_ONCE - 1) / AT_ONCE;
    if (parts < SHOWN) parts = SHOWN;
    for (i = 0; i != parts; i++) CRITICAL { draw_edges(i * AT_ONCE); }
    if (!ready) {
        CRITICAL { add_VBL(animate); }
        ready = 1;
    }
    background_motion = state.backgrounds;
}

void background_appear(void) {
    uint8_t strength;
    if (!background_on) return;
    for (strength = 2; strength != 34; strength += 2) colour(strength);
}
