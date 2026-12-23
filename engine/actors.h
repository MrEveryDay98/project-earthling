// People and things on the map. Records come from earthling/actors.py.
#ifndef ACTORS_H
#define ACTORS_H
#include <gb/gb.h>

enum { UP, RIGHT, DOWN, LEFT };
extern const int8_t step_x[4], step_y[4];

#define ACTOR_SOLID 1
#define ACTOR_TALKS 2
#define ACTOR_TURNS 4 // to face the player when talked to
#define ACTOR_GIFT 8
#define ACTOR_HIDE_IF_SET 16
#define ACTOR_HIDE_IF_CLEAR 32

typedef struct {
    uint16_t x, y; // metatiles; the destination while walking
    uint8_t facing;
    uint8_t movement;
    uint8_t flags;
    uint8_t sprites;
    uint8_t chunk;
    uint16_t frames;
    uint8_t slot; // how scripts refer to it
    uint8_t flag; // the event flag that hides or shows it, or that it sets
    uint16_t script; // gift boxes: opened-flag number
    uint8_t start;   // gift boxes: item
} actor_record_t;

// What they do by themselves; anything else is standing still.
enum { STILL, WANDER, WANDER_OFTEN, TURN, TREMBLE, TREMBLE_WANDER, ANIMATED, MARK };

typedef struct {
    actor_record_t r;
    uint16_t home_x, home_y;
    uint8_t home_facing;
    int8_t offset_x, offset_y; // pixels still to walk
    uint8_t shake; // frames still to tremble
    uint8_t pace; // pixels per frame
    uint8_t walk_frame; // gift boxes: open
    uint8_t hidden;
} actor_t;

// The party comes first, led by the player, on whom the camera is centred.
// Members without sprites are not there. engine/motion.c moves them.
#define FIRST_ACTOR 4
#define MAX_ACTORS (FIRST_ACTOR + 40)
#define ROBOT_SPRITES 10 // the one large party member's
typedef struct {
    uint8_t chunk, sprites;
    uint16_t frames;
} figure_t; // ASSET_PLAYER 1

extern actor_t actors[MAX_ACTORS];
extern uint8_t actors_front; // the large member, who is in front of everybody, or 0
#define PLAYER (actors[0])

extern uint8_t actors_script_chunk; // the ASSET_SCRIPTS id for this list

// Loads an object list and its sprite tiles.
void actors_load(uint8_t list);
void actors_load_tiles(void); // only the tiles, once more
// Advances every actor by one frame.
void actors_update(void);
// Centres the camera on the player and rebuilds all hardware sprites.
void actors_draw(void);
extern uint16_t camera_x, camera_y; // in pixels
extern int16_t actors_sway_x, actors_sway_y; // the player's way from the centre
// Loads 128 sprite tiles into half 0 or 1 of VRAM bank 1; safe in banked code.
void actors_load_chr(uint8_t bank, uint8_t half);
// Hides sprites that reach below a screen line, where the window will open.
void actors_hide_below(uint8_t line);
// Applies the story flags that decide which actors exist.
void actors_refresh(void);
// 1-based number of the actor at a position if it has any of these flags, or 0.
uint8_t actor_at(uint16_t x, uint16_t y, uint8_t flag);

uint8_t actor_in_slot(uint8_t slot); // likewise, present or not
actor_t *actor_get(uint8_t number);
// In world.c: redraws the sprites where they are.
void actors_redraw(void);
// In world.c: moves the player to another place.
void world_warp(uint16_t x, uint16_t y, uint8_t direction);
// In world.c: shows the world again after another screen; nobody has moved.
void world_return(void);
// In world.c: the number of the actor in front of the player that has any of
// these flags, or 0.
uint8_t world_ahead(uint8_t flag);
// In world.c: the area the player is in; 1 and 2 are the outdoor world.
uint8_t world_area(void);
uint8_t world_objects(void); // the number of the object list
// In world.c: copies the player's position to the state, for saving.
void world_store(void);

// In world.c, for engine/motion.c. All leave the mapped bank alone.
// Moves the player and the view by up to a metatile each way, or lets the time
// of a step pass.
void world_advance(int8_t dx, int8_t dy);
uint8_t world_collision(uint16_t x, uint16_t y);
// Whether there is a door that opens for someone who faces like the player.
enum { DOOR_NONE, DOOR_OPEN, DOOR_SHUT };
uint8_t world_door(uint16_t x, uint16_t y, uint8_t enter);
// Catches up on the object list after MOTION_KEEPS_ACTORS.
void world_settle(void);
// Whether a position is in the area on screen and has the object list now loaded.
uint8_t world_in_list(uint16_t x, uint16_t y);

#endif
