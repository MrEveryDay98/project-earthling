#include "actors.h"

#include <gb/cgb.h>
#include <rand.h>
#include <string.h>

#include "motion.h"
#include "pack.h"
#include "state.h"

#define MAX_CHUNKS 4
#define ACTIVE_RANGE 8 // metatiles from the player within which actors move
#define TICK 16        // frames per metatile step, as for the player
#define VIEW 7         // metatiles from the player within which actors may show

actor_t actors[MAX_ACTORS];
uint8_t actors_front;
static asset_t chunks[MAX_CHUNKS];
uint8_t actors_script_chunk;
static uint8_t sprite_banks[2];
uint16_t camera_x, camera_y;
int16_t actors_sway_x, actors_sway_y;
static uint8_t count = FIRST_ACTOR; // the party's places included
static uint8_t timer;
static uint8_t used; // hardware sprites filled so far

// Which way each odd frame of trembling displaces an actor
static const uint8_t shakes[TICK / 2] = {UP, DOWN, UP, LEFT, UP, UP, LEFT, UP};

void actors_load_chr(uint8_t bank, uint8_t half) {
    KEEP_BANK;
    pack_load_chr_bank(bank, half ? 0x88 : 0x80);
    pack_load_chr_bank(bank + 1, half ? 0x8C : 0x84);
    RESTORE_BANK;
}

void actors_load_tiles(void) {
    uint8_t i;
    for (i = 0; i != 2; i++) // sprite tiles 0-127 and 128-255 of VRAM bank 1
        if (sprite_banks[i]) actors_load_chr(sprite_banks[i], i);
}

void actors_load(uint8_t list) {
    asset_t asset;
    const actor_record_t *record;
    actor_t *actor;
    uint8_t i;

    count = FIRST_ACTOR;
    sprite_banks[0] = sprite_banks[1] = 0;
    for (i = 0; i != MAX_CHUNKS; i++)
        if (!pack_find(ASSET_FRAMES, i, &chunks[i])) break;
    if (!pack_find(ASSET_ACTORS, list, &asset)) return;
    pack_map(&asset);
    sprite_banks[0] = asset.data[1];
    sprite_banks[1] = asset.data[2];
    actors_script_chunk = asset.data[3];
    record = (const actor_record_t *)(asset.data + 4);
    actor = &actors[FIRST_ACTOR];
    for (i = asset.data[0]; i; i--, record++, actor++) {
        memset(actor, 0, sizeof(actor_t));
        memcpy(&actor->r, record, sizeof(actor_record_t));
        actor->home_x = record->x;
        actor->home_y = record->y;
        actor->home_facing = record->facing;
        actor->pace = 1;
    }
    count += asset.data[0];
    actors_refresh();
    actors_load_tiles();
    initrand(DIV_REG);
}

uint8_t actor_at(uint16_t x, uint16_t y, uint8_t flag) {
    const actor_t *actor = &actors[count];
    uint8_t i;
    // Where several share a place, only the last one counts.
    for (i = count; i != FIRST_ACTOR; i--) {
        actor--;
        if ((uint8_t)actor->r.y != (uint8_t)y) continue; // the quick test
        if (actor->r.x == x && actor->r.y == y && !actor->hidden)
            return actor->r.flags & flag ? i : 0;
    }
    return 0;
}

uint8_t actor_in_slot(uint8_t slot) {
    uint8_t i;
    for (i = FIRST_ACTOR; i != count; i++)
        if (actors[i].r.slot == slot) return i + 1;
    return 0;
}

actor_t *actor_get(uint8_t number) {
    return &actors[number - 1];
}

void actors_refresh(void) {
    actor_t *actor = &actors[FIRST_ACTOR];
    uint8_t i;
    for (i = count; i != FIRST_ACTOR; i--, actor++) {
        if (actor->r.flags & ACTOR_GIFT) actor->walk_frame = gift_flag(actor->r.script) != 0;
        else if (actor->r.flags & ACTOR_HIDE_IF_SET) actor->hidden = event_flag(actor->r.flag) != 0;
        else if (actor->r.flags & ACTOR_HIDE_IF_CLEAR) actor->hidden = !event_flag(actor->r.flag);
    }
}

static void think(actor_t *actor) {
    uint8_t direction, i, chance, movement = actor->r.movement;
    uint16_t x, y;
    if (!movement) return;
    // Unsigned wrap-around makes each pair of comparisons a distance check.
    if ((uint16_t)(actor->r.x - PLAYER.r.x + ACTIVE_RANGE) > 2 * ACTIVE_RANGE) return;
    if ((uint16_t)(actor->r.y - PLAYER.r.y + ACTIVE_RANGE) > 2 * ACTIVE_RANGE) return;
    if (movement == MARK) state.event_flags[actor->r.flag >> 3] |= FLAG_BIT(actor->r.flag);
    if (actor->hidden || PLAYER.pace > 2) return; // too busy when going fast
    chance = rand();
    switch (movement) {
        case WANDER: if (chance & 7) return; break;
        case WANDER_OFTEN:
        case TURN: if (chance & 1) return; break;
        case TREMBLE: if (chance & 15) return; actor->shake = TICK; return;
        case TREMBLE_WANDER: if (chance & 3) { actor->shake = TICK; return; } break;
        default: return;
    }
    direction = (uint8_t)rand() & 3;
    actor->r.facing = direction;
    if (movement == TURN) return;
    x = actor->r.x + step_x[direction];
    y = actor->r.y + step_y[direction];
    for (i = 0; i != FIRST_ACTOR; i++)
        if (x == actors[i].r.x && y == actors[i].r.y) return;
    if (actor_at(x, y, ACTOR_SOLID) || !world_in_list(x, y)
        || motion_blocked(direction << 1, actor->r.x, actor->r.y))
        return;
    actor->r.x = x;
    actor->r.y = y;
    actor->offset_x = -(step_x[direction] << 4);
    actor->offset_y = -(step_y[direction] << 4);
    actor->pace = PLAYER.pace;
}

static int8_t approach(int8_t offset, uint8_t pace) {
    if (offset > 0) return offset > (int8_t)pace ? offset - pace : 0;
    offset += pace;
    return offset < 0 ? offset : 0;
}

static void advance(actor_t *actor) {
    if (actor->shake) {
        if (--actor->shake & 1) {
            actor->offset_x = step_x[shakes[actor->shake >> 1]];
            actor->offset_y = step_y[shakes[actor->shake >> 1]];
        } else {
            actor->offset_x = actor->offset_y = 0;
        }
        return;
    }
    if (actor->offset_x) actor->offset_x = approach(actor->offset_x, actor->pace);
    if (actor->offset_y) actor->offset_y = approach(actor->offset_y, actor->pace);
    // The second picture shows for the first half of a step.
    if (actor->r.movement != ANIMATED)
        actor->walk_frame = (uint8_t)(actor->offset_x + 7) > 14 || (uint8_t)(actor->offset_y + 7) > 14;
}

void actors_update(void) {
    actor_t *actor = actors;
    uint8_t i, twice = PLAYER.pace == 2;
    timer = (timer + 1 + twice) & (TICK - 1);
    for (i = count; i; i--, actor++) // most of them are at rest
        if (actor->offset_x | actor->offset_y | actor->shake) advance(actor);
    if ((timer & 7) <= twice) {
        for (i = 0; i != count; i++)
            if (actors[i].r.movement == ANIMATED) actors[i].walk_frame = timer < 8;
    }
    // Spread decisions over the tick so they never pile up in one frame.
    do {
        for (i = timer ^ twice; i < count; i += TICK) {
            actor = &actors[i];
            if (!(actor->offset_x | actor->offset_y | actor->shake)) think(actor);
        }
    } while (twice--);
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

static void draw(const actor_t *actor, uint8_t x, uint8_t y) {
    const asset_t *chunk = &chunks[actor->r.chunk];
    pack_map(chunk);
    // As in the source, a person covers the metatile at their position.
    put(x + 8, y + 8, chunk->data + actor->r.frames
            + (uint16_t)((actor->r.facing << 1 | actor->walk_frame) * actor->r.sprites) * 4,
        actor->r.sprites);
}

void actors_draw(void) {
    KEEP_BANK;
    static struct {
        const actor_t *actor;
        uint8_t x, y;
    } behind[MAX_ACTORS], *last, *next;
    const actor_t *actor = actors + actors_front;
    uint16_t left, top, x, y;
    uint8_t i, near_x = PLAYER.r.x - VIEW, near_y = PLAYER.r.y - VIEW;
    camera_x = (PLAYER.r.x << 4) + PLAYER.offset_x;
    camera_y = (PLAYER.r.y << 4) + PLAYER.offset_y;
    left = camera_x - DEVICE_SCREEN_PX_WIDTH / 2;
    top = camera_y - DEVICE_SCREEN_PX_HEIGHT / 2;
    used = 0;
    last = behind;
    // Earlier sprites are drawn on top: those nearer the viewer go first.
    for (i = count; i; i--, actor++) {
        if (i == actors_front) actor = actors; // after the last one
        // Low bytes will do to skip most of those out of sight.
        if ((uint8_t)((uint8_t)actor->r.x - near_x) > 2 * VIEW) continue;
        if ((uint8_t)((uint8_t)actor->r.y - near_y) > 2 * VIEW) continue;
        if (!actor->r.sprites || actor->hidden) continue;
        x = (actor->r.x << 4) + actor->offset_x - left;
        y = (actor->r.y << 4) + actor->offset_y;
        if (actor == actors) {
            x += actors_sway_x;
            y += actors_sway_y;
        }
        if ((uint16_t)(x + 16) >= DEVICE_SCREEN_PX_WIDTH + 32) continue;
        if ((uint16_t)(y - top + 16) >= DEVICE_SCREEN_PX_HEIGHT + 32) continue;
        if (y > camera_y || actor->r.sprites == ROBOT_SPRITES) {
            draw(actor, x, y - top);
        } else {
            last->actor = actor;
            last->x = x;
            last->y = y - top;
            last++;
        }
    }
    for (next = behind; next != last; next++) draw(next->actor, next->x, next->y);
    for (i = used; i != 40; i++) shadow_OAM[i].y = 0;
    RESTORE_BANK;
}

void actors_hide_below(uint8_t line) {
    uint8_t i;
    for (i = 0; i != 40; i++)
        if (shadow_OAM[i].y > line + 8) shadow_OAM[i].y = 0;
}
