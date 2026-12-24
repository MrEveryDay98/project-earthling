#pragma bank 4
// What moves the party. As in the source game, everything here advances in
// ticks of one metatile step: first the actors on paths, which may tell the
// player how to move, then the player, then those who follow. See
// docs/objects-format.md.
#include "motion.h"

#include <string.h>

#include "actors.h"
#include "battle.h"
#include "effects.h"
#include "music.h"
#include "pack.h"
#include "screens.h"
#include "script.h"
#include "state.h"


// Path commands: a direction and
#define PATH_KEEP_FACING 0x08
#define PATH_VISIBLE 0x20
#define PATH_HOLD_PLAYER 0x40
#define PATH_STAY 0x80
#define PATH_COMMANDS 0x10 // smaller values end the path
#define FLEEING 0xFFFF // in place of a path

// In forced, with a direction or NOWHERE
#define THROUGH_SOLIDS 0x10
#define FORCED 0x70
#define AFTER_WARP 0xCF

#define CHR_TRAIN 0x70
#define CHR_ROBOT 0xFE // the converter puts the one large party member's tiles here
#define ROBOT 6
#define ROBOT_FRAMES (8 * ROBOT_SPRITES * 4) // bytes for one leg; the other's follow
#define NO_PARTY 255 // the event flag that keeps the party out of the picture
#define CHR_VEHICLES 0x74
#define FIGURE_SOOT 20 // in the asset, after opcode 6A's
#define ROUTES_CHUNK 2 // of the scripts, where the train's routes are
#define ROUTES 0x1DE6

// The aeroplane rises 3 metatiles above the player, whom the camera keeps
// following. In the source game it is 5, which would be off this screen.
#define TAKE_OFF 0x0F
#define LANDING 0xF8
#define CLIMB 3

typedef struct {
    uint8_t actor; // 0 = unused
    uint8_t command, ticks;
    uint16_t next;
    uint8_t resume;
    uint8_t flags, movement; // the actor's own
} path_t;

#define MAX_PATHS 8

uint8_t motion_busy, motion_resume, motion_in_line, motion_facing;
static path_t paths[MAX_PATHS];
static uint8_t running; // paths in use
static uint8_t forced; // what the player must do, or 0
// Each member does what the one ahead did a tick ago.
static uint8_t last_way[PARTY], last_facing[PARTY];
static uint8_t figures[PARTY]; // shown now: number in the asset + 1, 0 = nothing
uint8_t vehicle;
static uint8_t other_leg; // shown now, by the large member
static uint8_t height; // of the aeroplane: counts the ticks of taking off and landing
static asset_t rails;
static uint16_t rail; // offset of what the train does next
static uint8_t rail_command, rail_ticks;
// What happened in this tick
static uint8_t way; // the player's step
static uint8_t way_back; // after a warp, held keys for it do nothing
static uint8_t warped, finished, touched, waiting;
static uint8_t at_door; // the player is, but a script comes first
static uint16_t door_x, door_y;

static const int8_t way_x[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int8_t way_y[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
static const uint8_t facings[8] = {UP, UP, RIGHT, DOWN, DOWN, DOWN, LEFT, UP};
// For the D-pad's bits: right, left, up, down. Opposites cancel everything.
static const uint8_t pad_ways[16] = {
    NOWHERE, 2, 6, NOWHERE, 0, 1, 7, NOWHERE, 4, 3, 5, NOWHERE, NOWHERE, NOWHERE, NOWHERE, NOWHERE};
static const uint8_t paces[] = {1, 1, 4, 2, 1, 4, 1};

// For diagonal steps: what blocks them in the target, the cell beside the
// player, the one above or below, and the player's own.
static const uint8_t corners[4][4] = {
    {0x14, 0x08, 0x02, 0x01}, {0x18, 0x04, 0x01, 0x02},
    {0x11, 0x02, 0x08, 0x04}, {0x12, 0x01, 0x04, 0x08}};

// Collision bits 0-3 block one quadrant of a metatile, bit 4 blocks all of it,
// and bit 5 makes the quadrants block sideways movement too.
uint8_t motion_blocked(uint8_t way, uint16_t x, uint16_t y) BANKED {
    uint16_t to_x = x + way_x[way], to_y = y + way_y[way];
    uint8_t t = world_collision(to_x, to_y), h = world_collision(x, y);
    const uint8_t *corner;
    switch (way) {
        case 0: return (t & 0x16) || (h & 0x09);
        case 4: return (t & 0x19) || (h & 0x06);
        case 2:
            return (t & 0x30) == 0x10 || ((t & 0x20) && (t & 0x1C)) || ((h & 0x20) && (h & 0x03));
        case 6:
            return (t & 0x30) == 0x10 || ((t & 0x20) && (t & 0x13)) || ((h & 0x20) && (h & 0x0C));
    }
    corner = corners[way >> 1];
    return (t & corner[0]) || (h & corner[3]) || (world_collision(to_x, y) & corner[1])
        || (world_collision(x, to_y) & corner[2]);
}

static void update_busy(void) {
    motion_busy = 0;
    if (running || (vehicle && vehicle != TRAIN)) motion_busy = MOTION_KEEPS_ACTORS;
    if (forced || vehicle) motion_busy |= 1;
    if (vehicle == TRAIN) motion_busy |= MOTION_HIDES_ACTORS;
}

// The party

static uint8_t figure_of(uint8_t i) {
    uint8_t character = state.party[i];
    if (vehicle == ABSENT) return 0;
    if (vehicle == TRAIN) return i < 2 ? 2 * CHARACTERS + 4 + i : 0;
    if (i != (vehicle == AEROPLANE) && vehicle) return 0;
    if (vehicle >= AEROPLANE && vehicle <= BOAT) return 2 * CHARACTERS + 1 + vehicle - AEROPLANE;
    if (character && (MEMBER(i)->condition & CONDITION_FAINTED)) character += CHARACTERS;
    return character;
}

static void place(uint8_t i, uint8_t facing) {
    actors[i].r.x = PLAYER.r.x;
    actors[i].r.y = PLAYER.r.y;
    actors[i].offset_x = actors[i].offset_y = 0;
    actors[i].r.facing = last_facing[i] = facing;
    last_way[i] = NOWHERE;
}

static void gather(uint8_t facing) {
    uint8_t i;
    for (i = 0; i != PARTY; i++) {
        place(i, facing);
        actors[i].r.sprites = figures[i] = 0;
    }
}

static void show_party(void) {
    actor_t *actor = actors;
    figure_t figure;
    uint8_t i, number, bank, absent = event_flag(NO_PARTY);
    actors_front = 0;
    for (i = 0; i != PARTY; i++, actor++) {
        actor->hidden = absent;
        number = figure_of(i);
        if (number == ROBOT || number == ROBOT + CHARACTERS) actors_front = i;
        if (number == figures[i]) continue;
        if (!number) {
            actor->r.sprites = 0;
        } else {
            pack_read(ASSET_PLAYER, 1, (uint16_t)(number - 1) * sizeof(figure), &figure, sizeof(figure));
            actor->r.sprites = figure.sprites;
            actor->r.chunk = figure.chunk;
            actor->r.frames = figure.frames;
            if (figure.sprites > 4) {
                bank = CHR_VEHICLES;
                if (vehicle == TRAIN) bank = CHR_TRAIN;
                if (number <= 2 * CHARACTERS) {
                    bank = CHR_ROBOT;
                    other_leg = 0;
                }
                actors_load_chr(bank, 1);
            }
        }
        figures[i] = number;
    }
}

// Lines new members, or all, up behind the one before.
static void line_up(uint8_t all) {
    uint8_t i, facing;
    for (i = 1; i != PARTY; i++) {
        if (vehicle || !state.party[i] || (figures[i] && !all)) continue;
        facing = actors[i - 1].r.facing;
        place(i, facing);
        actors[i].r.x = actors[i - 1].r.x - step_x[facing];
        actors[i].r.y = actors[i - 1].r.y - step_y[facing];
        last_way[i] = facing << 1;
    }
}

void motion_party(void) BANKED {
    line_up(0);
    show_party();
}

void motion_return(void) BANKED {
    memset(figures, 0, sizeof(figures));
    show_party();
}

static void shift(actor_t *actor, uint8_t direction) {
    int8_t dx = way_x[direction], dy = way_y[direction];
    actor->r.x += dx;
    actor->r.y += dy;
    actor->offset_x = -(dx << 4);
    actor->offset_y = -(dy << 4);
    actor->pace = PLAYER.pace;
}

// They stand still when the player does, unless they are to gather.
static void move_followers(uint8_t gathering) {
    actor_t *actor = &actors[1];
    uint8_t i, ahead = way, facing = PLAYER.r.facing, mine;
    if (vehicle) return;
    for (i = 1; i != PARTY && figures[i]; i++, actor++) {
        if ((ahead & NOWHERE) && !gathering) return;
        mine = last_facing[i];
        last_facing[i] = facing;
        actor->r.facing = facing = mine;
        mine = last_way[i];
        last_way[i] = ahead;
        ahead = mine;
        if (!(mine & NOWHERE)) {
            shift(actor, mine);
            if (actor->r.sprites == ROBOT_SPRITES) {
                actor->r.frames += other_leg ? -ROBOT_FRAMES : ROBOT_FRAMES;
                other_leg ^= 1;
            }
        } else if (!gathering) return;
    }
}

// Paths

static void release(path_t *path) {
    actor_t *actor = actor_get(path->actor);
    if (path->next == FLEEING) {
        actor->r.flags = 0;
        actor->hidden = 1;
    } else {
        actor->r.flags = path->flags;
        actor->r.movement = path->movement;
        actor->hidden = 0;
        actors_refresh();
    }
    path->actor = 0;
    running--;
    forced = 0;
}

static path_t *path_of(uint8_t number) {
    actor_t *actor = actor_get(number);
    path_t *path, *unused = 0;
    for (path = paths; path != paths + MAX_PATHS; path++) {
        if (path->actor == number) return path;
        if (!path->actor) unused = path;
    }
    if (!unused) return 0;
    running++;
    unused->actor = number;
    unused->flags = actor->r.flags;
    unused->movement = actor->r.movement;
    actor->r.flags &= ACTOR_SOLID;
    actor->r.movement = STILL;
    return unused;
}

static uint8_t path_byte(uint16_t at) {
    asset_t scripts;
    pack_find(ASSET_SCRIPTS, actors_script_chunk, &scripts);
    return pack_byte(&scripts, at);
}

void motion_path(uint8_t actor, uint16_t start, uint8_t resume) BANKED {
    path_t *path = path_of(actor);
    if (!path) return;
    path->next = start;
    path->ticks = 0;
    path->resume = resume;
    // The player's first forced step.
    last_way[0] = (vehicle && vehicle != ROPEWAY ? facings[PLAYER.r.facing] : PLAYER.r.facing) << 1;
    update_busy();
}

void motion_flee(uint8_t actor) BANKED {
    path_t *path = path_of(actor);
    if (!path) return;
    path->next = FLEEING;
    path->command = 0; // has not turned round yet
    update_busy();
}

static uint8_t flee(actor_t *actor) {
    if ((uint16_t)(actor->r.x - PLAYER.r.x + 6) > 12 || (uint16_t)(actor->r.y - PLAYER.r.y + 6) > 12)
        return 0;
    shift(actor, actor->r.facing << 1);
    shift(actor, actor->r.facing << 1);
    actor->offset_x <<= 1;
    actor->offset_y <<= 1;
    actor->pace = 2;
    return 1;
}

static void move_paths(void) {
    path_t *path;
    actor_t *actor;
    uint8_t command, last = 0;
    if (!running) return;
    for (path = paths; path != paths + MAX_PATHS; path++) {
        if (!path->actor) continue;
        actor = actor_get(path->actor);
        if (path->next == FLEEING) {
            if (!path->command) actor->r.facing ^= 2;
            path->command = 1;
            if (flee(actor)) forced = FORCED | NOWHERE;
            else release(path);
            continue;
        }
        if (!path->ticks) {
            command = path_byte(path->next);
            if (command < PATH_COMMANDS) continue;
            path->command = command;
            path->ticks = path_byte(path->next + 1);
            path->next += 2;
        }
        command = path->command;
        // Of several, the last one in the list has its way.
        if (!--path->ticks && path->actor > finished && path_byte(path->next) < PATH_COMMANDS) {
            finished = path->actor;
            motion_resume = path->resume;
        }
        actor->hidden = !(command & PATH_VISIBLE);
        if (!(command & PATH_KEEP_FACING)) actor->r.facing = facings[command & 7];
        if (!(command & PATH_STAY)) shift(actor, command & 7);
        if (path->actor < last) continue;
        last = path->actor;
        forced = FORCED;
        if (command & (PATH_HOLD_PLAYER | PATH_STAY)) forced |= NOWHERE;
        else forced |= command & 7;
    }
}

// Lets go of the actors whose path has ended.
static void end_paths(void) {
    path_t *path;
    for (path = paths; path != paths + MAX_PATHS; path++)
        if (path->actor && path->next != FLEEING && !path->ticks
            && path_byte(path->next) < PATH_COMMANDS)
            release(path);
}

// The player and vehicles

static void walk(void) {
    uint16_t x, y;
    uint8_t number, solid, blocked, collision;
    PLAYER.r.facing = facings[way];
    motion_facing = way & 1 ? NOWHERE : PLAYER.r.facing;
    while (1) {
        x = PLAYER.r.x + way_x[way];
        y = PLAYER.r.y + way_y[way];
        blocked = motion_blocked(way, PLAYER.r.x, PLAYER.r.y);
        // Doors and triggers inside walls work too, but not for diagonal steps.
        solid = way & 1 && blocked ? DOOR_SHUT : world_door(x, y, !finished);
        if (solid == DOOR_OPEN) {
            if (finished) {
                at_door = 1;
                door_x = x;
                door_y = y;
                way = NOWHERE;
            } else {
                warped = 1;
            }
            return;
        }
        number = actor_at(x, y, ACTOR_TALKS | ACTOR_SOLID);
        if (number) {
            solid |= actor_get(number)->r.flags & ACTOR_SOLID;
            if (!(actor_get(number)->r.flags & ACTOR_TALKS)) number = 0;
        }
        if (number && !(solid && (way & 1))) touched = number;
        if ((solid && !(forced & THROUGH_SOLIDS)) || blocked) {
            way = NOWHERE;
            return;
        }
        collision = world_collision(x, y);
        if (!(collision & 0x80)) return;
        if (collision & 0x40) { // ladder
            PLAYER.r.facing = UP;
            return;
        }
        if (!way) return;
        way--; // stairs: right becomes up and right, left becomes down and left
    }
}

static void drive(void) {
    uint16_t x = PLAYER.r.x + way_x[way], y = PLAYER.r.y + way_y[way];
    uint8_t number = actor_at(x, y, ACTOR_TALKS);
    PLAYER.r.facing = way;
    motion_facing = way & 1 ? NOWHERE : way >> 1;
    if (number) touched = number;
    if ((actor_at(x, y, ACTOR_SOLID) && !(forced & THROUGH_SOLIDS))
        || (!forced && !(world_collision(x, y) & 0x40)))
        way = NOWHERE;
}

static void fly(void) {
    uint8_t climb = 0;
    if (height & 0x80) {
        if (height++ < LANDING + CLIMB) climb = 5;
    } else if (height && --height < CLIMB) {
        climb = 7;
    }
    actors[1].r.facing = PLAYER.r.facing = way;
    shift(&actors[1], climb ? climb : way);
}

static uint8_t rail_byte(void) {
    return pack_byte(&rails, rail++);
}

static uint16_t rail_word(void) {
    uint8_t low = rail_byte();
    return low | ((uint16_t)rail_byte() << 8);
}

static void ride_train(void) {
    uint16_t x, y;
    if (!rail_ticks) {
        rail_command = rail_byte();
        if (rail_command < PATH_COMMANDS) { // to the next stretch, or out
            x = rail_word();
            y = rail_word();
            if (!rail_command) vehicle = ON_FOOT;
            update_busy();
            world_music((uint8_t)x & 63);
            world_warp(x >> 6, y >> 6, vehicle ? (uint8_t)y & 7 : ((uint8_t)y & 7) >> 1);
            warped = 1;
            return;
        }
        rail_ticks = rail_byte();
    }
    rail_ticks--;
    if (rail_command & PATH_STAY) return;
    way = rail_command & 7;
    PLAYER.r.facing = way;
    actors[1].r.facing = last_way[1] ^ 4; // the last car faces backwards
    shift(&actors[1], last_way[1]);
    last_way[1] = way;
}

static void move_player(uint8_t wanted) {
    way = wanted;
    if (vehicle == TRAIN) {
        ride_train();
        return;
    }
    if (forced) {
        way = NOWHERE;
        if (!(forced & NOWHERE)) {
            way = last_way[0];
            last_way[0] = forced & 7;
            waiting = way; // for one tick, after a warp
        }
    }
    if (vehicle == ABSENT) way = NOWHERE;
    if (way & NOWHERE) return;
    switch (vehicle) {
        case ON_FOOT: walk(); break;
        case TANK: case BOAT: drive(); break;
        case AEROPLANE: fly(); break;
    }
}

uint8_t motion_button(uint8_t keys) BANKED {
    uint8_t what = BUTTON_NONE;
    if (keys & J_B) what = state.buttons[BUTTON_B];
    else if (keys & J_SELECT) what = state.buttons[BUTTON_SELECT];
    if (vehicle == ON_FOOT) PLAYER.pace = what == BUTTON_RUN ? 2 : 1;
    return what;
}

// Moves everything by a tick. Returns whether there was anything to move.
static uint8_t tick(uint8_t wanted) {
    warped = finished = touched = waiting = 0;
    way = NOWHERE;
    motion_button(joypad());
    move_paths();
    move_player(wanted);
    if (warped) return 1;
    if (way & NOWHERE) {
        if (!running && !waiting && vehicle != TRAIN) return 0;
        effect_quake();
        world_advance(0, 0);
        return 1;
    }
    effect_quake();
    move_followers(0);
    world_advance(way_x[way], way_y[way]);
    return 1;
}

uint8_t motion_run(void) BANKED {
    uint8_t moved;
    if (at_door) world_door(door_x, door_y, 1);
    motion_party();
    while (1) {
        end_paths();
        if (!running && !forced && vehicle != TRAIN) break;
        moved = tick(NOWHERE);
        if (finished) return finished;
        motion_resume = 0;
        if (touched) return touched;
        if (!moved) forced = 0; // something is in the way
    }
    update_busy();
    world_settle();
    return 0;
}

uint8_t motion_step(uint8_t wanted) BANKED {
    uint8_t moved, number;
    motion_party();
    moved = tick(wanted);
    if (touched) {
        script_run(touched, EVENT_TOUCH, motion_facing);
    } else if (!(way & NOWHERE) && !warped && !motion_busy) {
        number = battle_meet(world_objects());
        // Where a defeat leads, something is in the way.
        if (number && !battle_run(number, 0)) motion_step(PLAYER.r.facing << 1);
    }
    return moved;
}

uint8_t motion_walk(uint8_t keys) BANKED {
    uint8_t wanted = pad_ways[keys & 15];
    if (wanted == way_back) return 0;
    way_back = NOWHERE;
    return wanted != NOWHERE && motion_step(wanted);
}

void motion_arrive(void) BANKED {
    uint8_t facing = PLAYER.r.facing;
    way_back = (vehicle ? facing : facing << 1) ^ 4;
    memset(paths, 0, sizeof(paths));
    running = at_door = 0;
    forced &= AFTER_WARP;
    if (vehicle == ON_FOOT) PLAYER.pace = 1;
    gather(facing);
    if (motion_in_line) line_up(1);
    motion_in_line = 0;
    if (vehicle == TRAIN) {
        rail_ticks = 0;
        shift(&actors[1], facing ^ 4);
        actors[1].offset_x = actors[1].offset_y = 0;
        actors[1].r.facing = facing ^ 4;
        last_way[1] = facing;
    }
    show_party();
    update_busy();
}

// The others walk to where the player is before all get in.
static void board(void) {
    uint8_t i;
    motion_party();
    way = NOWHERE;
    for (i = 1; i != PARTY && figures[i]; i++) {
        move_followers(1);
        world_advance(0, 0);
    }
    for (i = 0; i != 3; i++) {
        PLAYER.pace = 2; // half a tick
        world_advance(0, 0);
    }
}

void motion_ride(uint8_t new_vehicle, uint8_t argument) BANKED {
    if (!vehicle && new_vehicle && new_vehicle != TRAIN) board();
    vehicle = new_vehicle;
    PLAYER.pace = paces[vehicle];
    PLAYER.r.movement = vehicle == BOAT ? ANIMATED : STILL; // it rocks on the waves
    height = vehicle == AEROPLANE ? TAKE_OFF : 0;
    if (vehicle == TRAIN) {
        pack_find(ASSET_SCRIPTS, ROUTES_CHUNK, &rails);
        rail = ROUTES + (argument << 1);
        rail = rail_word() & 0x1FFF;
    } else if (vehicle == ON_FOOT) {
        gather(argument >> 1);
    } else if (vehicle == ROPEWAY) {
        PLAYER.r.facing = argument >> 1;
    } else if (vehicle != ABSENT) {
        PLAYER.r.facing = argument;
        if (vehicle == AEROPLANE) place(1, argument);
    }
    show_party();
    update_busy();
}

void motion_land(void) BANKED {
    height = LANDING;
}

// PSI Teleport

#define RUN 45 // steps, of which the first few are left out at the start
#define RUN_START 5
#define RUN_THROUGH 40 // from here on, through everything
#define RUN_OUT 10 // more steps, out of the picture

// One step of the run, which gets faster with its number. Returns 0 if it is
// blocked. Doors and people count as walls.
static uint8_t dash(uint8_t direction, uint8_t step) {
    static const uint8_t from[] = {40, 28, 20, 14, 10, 5, 0}, pace[] = {16, 8, 6, 4, 3, 2, 1};
    uint8_t i;
    for (i = 0; step < from[i]; i++) {}
    PLAYER.pace = pace[i];
    way = direction;
    if (step < RUN_THROUGH) {
        finished = 1; // stay out of doors
        walk();
        at_door = 0;
    } else {
        PLAYER.r.facing = facings[way];
    }
    if (way & NOWHERE) {
        world_advance(0, 0);
        return 0;
    }
    move_followers(0);
    world_advance(way_x[way], way_y[way]);
    return 1;
}

// Everybody goes on the way of their last step, twice as fast as the camera.
static void leave(const uint8_t *ways) {
    uint8_t i, j;
    for (i = 0; i != RUN_OUT; i++) {
        for (j = 1; j != PARTY; j++) {
            if (!figures[j] || (ways[j] & NOWHERE)) continue;
            shift(&actors[j], ways[j]);
            actors[j].r.x += way_x[ways[j]];
            actors[j].r.y += way_y[ways[j]];
        }
        actors_sway_x += way_x[way] << 4;
        actors_sway_y += way_y[way] << 4;
        world_advance(way_x[way], way_y[way]);
    }
}

static void crash(void) {
    uint8_t i, keys, before = 0xFF, facing[PARTY];
    figure_t soot;
    sound_play(SOUND_NOISE + 2);
    pack_read(ASSET_PLAYER, 1, FIGURE_SOOT * sizeof(soot), &soot, sizeof(soot));
    for (i = 0; i != PARTY; i++) {
        facing[i] = actors[i].r.facing;
        if (!figures[i] || figures[i] >= ROBOT) continue; // nor who has fainted
        actors[i].r.sprites = soot.sprites;
        actors[i].r.chunk = soot.chunk;
        actors[i].r.frames = soot.frames;
        actors[i].r.facing = UP;
    }
    actors_redraw();
    effect_crash();
    while (1) { // until a key is pressed
        keys = joypad();
        if (keys & ~before) break;
        before = keys;
        vsync();
    }
    for (i = 0; i != PARTY; i++) actors[i].r.facing = facing[i];
    motion_return();
}

void motion_teleport(uint16_t x, uint16_t y) BANKED {
    uint8_t i, wanted, last[PARTY], direction = PLAYER.r.facing << 1, next = direction;
    uint16_t blue;
    music_play(0x3F);
    sound_play(SOUND_BOTH + 1);
    motion_party();
    for (i = RUN_START; i != RUN; i++) {
        memcpy(last, last_way, sizeof(last));
        if (!dash(direction, i)) {
            crash();
            break;
        }
        direction = next; // steering takes effect a step later
        wanted = pad_ways[joypad() & 15];
        if (wanted != NOWHERE && wanted != (next ^ 4)) next = wanted;
    }
    if (i == RUN) {
        leave(last);
        sound_play(SOUND_TRIANGLE + 1);
        pack_read(ASSET_RULES, 0, RULES_COLORS + 0x22 * sizeof(blue), &blue, sizeof(blue));
        screen_hide(blue);
        for (i = 20; i; i--) vsync();
        actors_sway_x = actors_sway_y = 0;
        state.song = (uint8_t)x & 63;
        world_warp(x >> 6, y >> 6, ((uint8_t)y & 7) >> 1);
        direction = PLAYER.r.facing << 1;
        for (i = RUN + 1; i; ) {
            i -= 2;
            dash(direction, i);
        }
    }
    PLAYER.pace = 1;
    finished = 0;
    music_play(state.song);
}
