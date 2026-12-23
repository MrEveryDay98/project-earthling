#include "actors.h"

#include <gb/cgb.h>
#include <rand.h>
#include <string.h>

#include "pack.h"
#include "state.h"

#define MAX_ACTORS 40
#define MAX_CHUNKS 4
#define ACTIVE_RANGE 8 // metatiles from the player within which actors move
#define TICK 16        // frames per metatile step, as for the player

enum { STILL, WANDER, WANDER_OFTEN, TURN }; // others are drawn standing still

static actor_t actors[MAX_ACTORS];
static asset_t chunks[MAX_CHUNKS];
uint8_t actors_script_chunk;
static uint8_t count;
static uint8_t timer;
static uint8_t used; // hardware sprites filled so far

void actors_load(uint8_t list, uint8_t display_on) {
    asset_t asset;
    const actor_record_t *record;
    actor_t *actor;
    uint8_t bank[2];
    uint8_t i;

    count = 0;
    for (i = 0; i != MAX_CHUNKS; i++)
        if (!pack_find(ASSET_FRAMES, i, &chunks[i])) break;
    if (!pack_find(ASSET_ACTORS, list, &asset)) return;
    pack_map(&asset);
    bank[0] = asset.data[1];
    bank[1] = asset.data[2];
    actors_script_chunk = asset.data[3];
    record = (const actor_record_t *)(asset.data + 4);
    actor = actors;
    for (i = asset.data[0]; i; i--, record++, actor++) {
        memcpy(&actor->r, record, sizeof(actor_record_t));
        actor->home_x = record->x;
        actor->home_y = record->y;
        actor->home_facing = record->facing;
        actor->offset_x = actor->offset_y = 0;
        actor->walk_frame = actor->hidden = 0;
    }
    count = asset.data[0];
    actors_refresh();
    for (i = 0; i != 2; i++) { // sprite tiles 0-127 and 128-255 of VRAM bank 1
        if (!bank[i]) continue;
        if (display_on) vsync();
        pack_load_chr_bank(bank[i], i ? 0x88 : 0x80);
        if (display_on) vsync();
        pack_load_chr_bank(bank[i] + 1, i ? 0x8C : 0x84);
    }
    initrand(DIV_REG);
}

uint8_t actor_at(uint16_t x, uint16_t y, uint8_t flag) {
    const actor_t *actor = &actors[count];
    uint8_t i;
    // Where several share a place, only the last one counts.
    for (i = count; i; i--) {
        actor--;
        if (actor->r.x == x && actor->r.y == y && !actor->hidden)
            return actor->r.flags & flag ? i : 0;
    }
    return 0;
}

uint8_t actor_in_slot(uint8_t slot) {
    uint8_t i;
    for (i = 0; i != count; i++)
        if (actors[i].r.slot == slot) return i + 1;
    return 0;
}

actor_t *actor_get(uint8_t number) {
    return &actors[number - 1];
}

void actors_refresh(void) {
    actor_t *actor = actors;
    uint8_t i;
    for (i = count; i; i--, actor++) {
        if (actor->r.flags & ACTOR_GIFT) actor->walk_frame = gift_flag(actor->r.script) != 0;
        else if (actor->r.flags & ACTOR_HIDE_IF_SET) actor->hidden = event_flag(actor->r.flag) != 0;
        else if (actor->r.flags & ACTOR_HIDE_IF_CLEAR) actor->hidden = !event_flag(actor->r.flag);
    }
}

static void think(actor_t *actor, uint16_t player_x, uint16_t player_y) {
    uint8_t direction, chance = rand();
    uint16_t x, y;
    if (actor->hidden) return;
    switch (actor->r.movement) {
        case WANDER: if (chance & 7) return; break;
        case WANDER_OFTEN:
        case TURN: if (chance & 1) return; break;
        default: return;
    }
    // Unsigned wrap-around makes each pair of comparisons a distance check.
    if ((uint16_t)(actor->r.x - player_x + ACTIVE_RANGE) > 2 * ACTIVE_RANGE) return;
    if ((uint16_t)(actor->r.y - player_y + ACTIVE_RANGE) > 2 * ACTIVE_RANGE) return;
    direction = (uint8_t)rand() & 3;
    actor->r.facing = direction;
    if (actor->r.movement == TURN) return;
    x = actor->r.x + step_x[direction];
    y = actor->r.y + step_y[direction];
    if ((x == player_x && y == player_y) || actor_at(x, y, ACTOR_SOLID)
        || !world_in_list(x, y) || world_blocked(direction, actor->r.x, actor->r.y))
        return;
    actor->r.x = x;
    actor->r.y = y;
    actor->offset_x = -(step_x[direction] << 4);
    actor->offset_y = -(step_y[direction] << 4);
}

void actors_update(uint16_t player_x, uint16_t player_y) {
    actor_t *actor = actors;
    uint8_t i;
    timer = (timer + 1) & (TICK - 1);
    for (i = 0; i != count; i++, actor++) {
        if (actor->offset_x) actor->offset_x += actor->offset_x < 0 ? 1 : -1;
        else if (actor->offset_y) actor->offset_y += actor->offset_y < 0 ? 1 : -1;
        // Spread decisions over the tick so they never pile up in one frame.
        else if (timer == (i & (TICK - 1))) {
            think(actor, player_x, player_y);
            continue;
        }
        else continue;
        if (((actor->offset_x | actor->offset_y) & 15) == 8) actor->walk_frame ^= 1;
    }
}

static void put(uint8_t x, uint8_t y, const uint8_t *sprite, uint8_t n) {
    OAM_item_t *item = &shadow_OAM[used];
    for (; n && used != 40; n--, sprite += 4, item++, used++) {
        item->y = y + sprite[1];
        item->x = x + sprite[0];
        item->tile = sprite[2];
        item->prop = sprite[3];
    }
}

static void draw_side(uint16_t left, uint16_t top, uint16_t camera_y, uint8_t front) {
    const actor_t *actor = actors;
    const asset_t *chunk;
    uint16_t x, y;
    uint8_t i;
    for (i = count; i; i--, actor++) {
        if (!actor->r.sprites || actor->hidden) continue;
        x = (actor->r.x << 4) + actor->offset_x - left;
        if (x >= DEVICE_SCREEN_PX_WIDTH + 32) continue;
        y = (actor->r.y << 4) + actor->offset_y;
        if ((y > camera_y) != front) continue;
        y -= top;
        if (y >= DEVICE_SCREEN_PX_HEIGHT + 32) continue;
        chunk = &chunks[actor->r.chunk];
        pack_map(chunk);
        put((uint8_t)x - 16, (uint8_t)y - 16 + 8, chunk->data + actor->r.frames
                + (uint16_t)((actor->r.facing << 1 | actor->walk_frame) * actor->r.sprites) * 4,
            actor->r.sprites);
    }
}

void actors_draw(uint16_t camera_x, uint16_t camera_y, const uint8_t *player) {
    KEEP_BANK;
    // 16 pixels beyond the screen's top left, so that partly visible actors count.
    uint16_t left = camera_x - DEVICE_SCREEN_PX_WIDTH / 2 - 16;
    uint16_t top = camera_y - DEVICE_SCREEN_PX_HEIGHT / 2 - 16;
    uint8_t i;
    used = 0;
    // Earlier sprites are drawn on top: those nearer the viewer go first.
    draw_side(left, top, camera_y, 1);
    put(DEVICE_SCREEN_PX_WIDTH / 2, DEVICE_SCREEN_PX_HEIGHT / 2 + 8, player, 4);
    draw_side(left, top, camera_y, 0);
    for (i = used; i != 40; i++) shadow_OAM[i].y = 0;
    RESTORE_BANK;
}

void actors_hide_below(uint8_t line) {
    uint8_t i;
    for (i = 0; i != 40; i++)
        if (shadow_OAM[i].y > line + 8) shadow_OAM[i].y = 0;
}
