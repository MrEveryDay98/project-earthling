#pragma bank 4
// Effects on the whole picture. The NES changes colours by whole steps of
// brightness, four from white to black; so does this.
#include "effects.h"

#include <gb/cgb.h>
#include <rand.h>

#include "actors.h"
#include "music.h"
#include "pack.h"
#include "screens.h"
#include "state.h"

#define COLORS 64 // 32 for the background, 32 for sprites
#define MAP_COLORS 16
#define STEPS 4
#define CHR_STRIPES 0x46 // every tile is the same there
#define CHR_SPARKS 0x6A
#define FIGURE_SPARK 19 // after the characters' and vehicles'; its second picture appears then
#define SPARKS_WAY 90   // pixels
#define SONG_CONCERT 0x23
#define SINGERS 3 // even in a larger party
#define QUAKES 248 // the event flag that makes the ground shake now and then

static palette_color_t kept[COLORS];

static void keep(void) {
    uint8_t *to = (uint8_t *)kept;
    uint8_t i;
    vsync();
    for (i = 0; i != 64; i++) {
        BCPS_REG = i;
        *to++ = BCPD_REG;
    }
    vsync();
    for (i = 0; i != 64; i++) {
        OCPS_REG = i;
        *to++ = OCPD_REG;
    }
}

static palette_color_t mix(palette_color_t from, palette_color_t to, uint8_t step) {
    palette_color_t out = 0;
    uint8_t i, a, b;
    for (i = 3; i; i--) {
        a = (uint8_t)(from >> 10) & 31;
        b = (uint8_t)(to >> 10) & 31;
        out <<= 5;
        out |= (uint8_t)(a * (STEPS - step) + b * step) / STEPS;
        from <<= 5;
        to <<= 5;
    }
    return out;
}

// Moves the first colours towards one; step STEPS reaches it. Mixing takes about as
// long as a step in the source, 4 frames.
static void tint(palette_color_t to, uint8_t step, uint8_t count) {
    static palette_color_t mixed[COLORS];
    uint8_t i;
    for (i = 0; i != count; i++) mixed[i] = step == STEPS ? to : step ? mix(kept[i], to, step) : kept[i];
    vsync();
    set_bkg_palette(0, count == COLORS ? 8 : count >> 2, mixed);
    if (count == COLORS) set_sprite_palette(0, 8, mixed + COLORS / 2);
}

static void wait(uint8_t frames) {
    while (frames--) vsync();
}

static uint8_t soft(void) {
    uint8_t chosen; // when the ROM was built
    pack_read(ASSET_RULES, 0, RULES_SOFT, &chosen, 1);
    return chosen;
}

void effect_flash(void) BANKED {
    static const palette_color_t tints[3] = {RGB(31, 23, 31), RGB(28, 28, 15), RGB(31, 31, 31)};
    uint8_t i;
    sound_play(SOUND_FLASH);
    keep();
    if (soft()) { // one tint comes and goes in the same time
        for (i = 1; i != 2 * STEPS; i++) {
            tint(tints[0], i < STEPS ? i : 2 * STEPS - i, COLORS);
            wait(5); // mixing takes a while too
        }
    } else {
        for (i = 0; i != 60; i++) tint(tints[i % 3], STEPS, COLORS);
    }
    tint(0, 0, COLORS);
}

void effect_fade(palette_color_t to) BANKED {
    uint8_t i;
    keep();
    for (i = 1; i <= STEPS; i++) tint(to, i, COLORS);
}

void effect_appear(palette_color_t from, const palette_color_t *colours) BANKED {
    uint8_t i;
    for (i = 0; i != COLORS; i++) kept[i] = colours[i];
    for (i = STEPS; i--;) tint(from, i, COLORS);
}

void effect_leave(uint8_t how) BANKED {
    static const uint8_t sounds[] = {
        0, SOUND_DOOR, SOUND_PULSE + 16, 0, SOUND_NOISE + 9, SOUND_NOISE + 3, 0, 0};
    palette_color_t to = 0;
    sound_play(sounds[how]);
    if (how == LEAVE_FLASHING) effect_flash();
    if (how == LEAVE_WHITE) to = RGB(31, 31, 31);
    if (how == LEAVE_WHIRL || how == LEAVE_STARS) to = RGB(0, 12, 31);
    effect_fade(to);
    screen_hide(how == LEAVE_WHITE ? to : 0);
    set_sprite_palette(0, 8, kept + COLORS / 2);
}

static palette_color_t nes[64]; // all colours: a hue and 16 times the brightness

static void keep_nes(void) {
    keep();
    pack_read(ASSET_RULES, 0, RULES_COLORS, nes, sizeof(nes));
}

static uint8_t number_of(palette_color_t color) {
    uint8_t n;
    for (n = 63; n && nes[n] != color; n--);
    return n;
}

// The brightness goes down by one.
void effect_darken(void) BANKED {
    uint8_t i, n;
    keep_nes();
    for (i = 0; i != MAP_COLORS; i++) {
        if (i == 14) continue; // used by the original's windows
        n = number_of(kept[i]);
        kept[i] = nes[n < 16 ? 15 : n - 16];
    }
    tint(0, 0, MAP_COLORS);
}

void effect_shake(void) BANKED {
    uint8_t i;
    world_margin();
    for (i = 0; i != 16; i++) {
        SCX_REG ^= 4;
        wait(2);
    }
}

void effect_crash(void) BANKED {
    static palette_color_t before[COLORS];
    uint8_t i;
    if (soft()) return;
    world_margin();
    keep_nes();
    for (i = 0; i != COLORS; i++) {
        before[i] = kept[i];
        kept[i] = nes[kept[i] ? number_of(kept[i]) & 0x30 : 0]; // black has many numbers
    }
    tint(0, 0, COLORS);
    for (i = 0; i != 8; i++) {
        SCX_REG ^= 4;
        wait(1);
    }
    for (i = 0; i != COLORS; i++) kept[i] = before[i];
    tint(0, 0, COLORS);
}

uint8_t effect_quake(void) BANKED {
    static palette_color_t before[MAP_COLORS];
    uint8_t i, keys = 0;
    if (!event_flag(QUAKES) || (rand() & 0xC0)) return 0;
    world_margin();
    keep();
    for (i = 0; i != MAP_COLORS; i++) before[i] = kept[i];
    effect_darken();
    for (i = 0; i != 10; i++) {
        sound_play(SOUND_QUAKE);
        SCX_REG ^= 4;
        keys |= joypad();
        wait(1);
    }
    for (i = 0; i != MAP_COLORS; i++) kept[i] = before[i];
    tint(0, 0, MAP_COLORS);
    return keys;
}

// Stripes that move down and change colour, instead of the map.
void effect_melody(uint8_t frames) BANKED {
    static const uint8_t numbers[8] = {0x21, 0x22, 0x23, 0x24, 0x25, 0x24, 0x23, 0x22};
    static palette_color_t colors[8];
    uint8_t i, scroll = SCY_REG, still = soft();
    for (i = 0; i != 8; i++)
        pack_read(ASSET_RULES, 0, RULES_COLORS + numbers[i] * 2, &colors[i], 2);
    keep();
    world_tiles(CHR_STRIPES);
    for (; frames; frames--) {
        vsync();
        // The source has a set of tiles for each of the four places instead.
        if (!still) SCY_REG = scroll + (((frames >> 1) + 2) & 3); // else they would flicker
        for (i = 0; i != 4; i++) set_bkg_palette_entry(i, 1, colors[frames >> 3 & 7]);
    }
    world_tiles(0);
    SCY_REG = scroll;
    tint(0, 0, MAP_COLORS);
}

static uint8_t spark[4 * 4]; // four sprites

static void put_spark(OAM_item_t *item, uint8_t x, uint8_t y) {
    const uint8_t *from = spark;
    uint8_t i;
    for (i = 4; i; i--, item++, from += 4) {
        item->y = y + from[1];
        item->x = x + from[0];
        item->tile = from[2];
        item->prop = from[3];
    }
}

// Four sparks fly from the actor to the corners, and after a flash it has a
// picture. Borrows the first half of the actors' tiles.
void effect_sparks(uint8_t number) BANKED {
    actor_t *actor = actor_get(number);
    figure_t figure;
    uint8_t way, i, x = (uint8_t)(actor->r.x - PLAYER.r.x) * 16 + DEVICE_SCREEN_PX_WIDTH / 2 + 8,
                    y = (uint8_t)(actor->r.y - PLAYER.r.y) * 16 + DEVICE_SCREEN_PX_HEIGHT / 2 + 8;
    keep();
    pack_read(ASSET_PLAYER, 1, FIGURE_SPARK * sizeof(figure), &figure, sizeof(figure));
    pack_read(ASSET_FRAMES, figure.chunk, figure.frames, spark, sizeof(spark));
    actors_load_chr(CHR_SPARKS, 0);
    for (i = 39; i != 15; i--) shadow_OAM[i] = shadow_OAM[i - 16]; // the sparks are in front
    for (way = 1; way != SPARKS_WAY; way++) {
        for (i = 0; i != 4; i++)
            put_spark(&shadow_OAM[i << 2], i & 1 ? x + way : x - way, i & 2 ? y + way : y - way);
        vsync();
    }
    tint(RGB(31, 31, 31), soft() ? 1 : STEPS, COLORS);
    actor->r.sprites = figure.sprites;
    actor->r.chunk = figure.chunk;
    actor->r.frames = figure.frames + sizeof(spark);
    actor->r.facing = UP;
    actors_draw();
    vsync();
    tint(0, 0, COLORS);
    wait(60);
}

static void turn(uint8_t singer, uint8_t by) {
    actors[singer].r.facing = (actors[singer].r.facing + by) & 3;
}

static void turn_all(uint8_t by) {
    uint8_t i;
    for (i = 0; i != SINGERS; i++) { // one after the other
        turn(i, by);
        actors_draw();
        wait(48);
    }
    wait(48);
}

static void sway(void) {
    uint8_t i;
    for (i = 1; i != SINGERS; i++) {
        actors[i].offset_x = actors_sway_x;
        actors[i].offset_y = actors_sway_y;
    }
    actors_draw();
}

// The singers move, and everybody on the map takes the other picture for a while.
static void hop_once(int8_t dx, int8_t dy) {
    uint8_t half, i;
    for (half = 0; half != 2; half++) {
        for (i = 0; i != MAX_ACTORS; i++) actors[i].walk_frame ^= 1;
        for (i = 0; i != 2; i++) {
            if (!half) {
                actors_sway_x += dx;
                actors_sway_y += dy;
            }
            sway();
            wait(i ? 23 : 1);
        }
    }
}

static void hop(int8_t dx, int8_t dy) {
    hop_once(dx, dy);
    hop_once(dx, dy);
}

static void dance(uint8_t figure) {
    static const int8_t ways[4][8] = {
        {1, 0, -1, 0, 1, 0, -1, 0},
        {1, -1, -1, 0, 1, 1, -1, 0},
        {0, -1, 0, -1, 0, -1, 0, -1},
        {1, 1, -1, 1, 1, 1, -1, 1},
    };
    const int8_t *way = ways[figure];
    uint8_t i;
    for (i = 4; i; i--, way += 2) hop(way[0], way[1]);
}

void effect_concert(void) BANKED {
    static const uint8_t first[] = {0, 1, 0, 1}, second[] = {2, 3, 2, 3, 0xFF, 0, 1, 0};
    uint8_t i;
    music_play(0x3F);
    wait(60);
    music_play(SONG_CONCERT);
    vsync();
    turn_all(3);
    turn_all(2);
    for (i = 4; i; i--) hop(0, 0);
    for (i = 0; i != sizeof(first); i++) dance(first[i]);
    hop(0, 0);
    hop(0, 0);
    for (i = 0; i != sizeof(second); i++) {
        if (second[i] == 0xFF) wait(96);
        else dance(second[i]);
    }
    hop(0, 0);
    wait(96); // 24 of the 120 have passed
    for (i = 0; i != SINGERS; i++) turn(i, 3); // as before
}
