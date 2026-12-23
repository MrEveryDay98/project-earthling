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
    uint8_t flag; // the event flag that hides or shows it
    uint16_t script; // gift boxes: opened-flag number
    uint8_t start;   // gift boxes: item
} actor_record_t;

typedef struct {
    actor_record_t r;
    uint16_t home_x, home_y;
    uint8_t home_facing;
    int8_t offset_x, offset_y; // pixels still to walk
    uint8_t walk_frame; // gift boxes: open
    uint8_t hidden;
} actor_t;

extern uint8_t actors_script_chunk; // the ASSET_SCRIPTS id for this list

// Loads an object list and its sprite tiles, waiting for vblank if display_on.
void actors_load(uint8_t list, uint8_t display_on);
// Advances every actor by one frame.
void actors_update(uint16_t player_x, uint16_t player_y);
// Rebuilds all hardware sprites, the player's (4 at screen centre) included.
void actors_draw(uint16_t camera_x, uint16_t camera_y, const uint8_t *player);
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
// In world.c: the number of the actor in front of the player that has any of
// these flags, or 0.
uint8_t world_ahead(uint8_t flag);
// In world.c: the area the player is in; 1 and 2 are the outdoor world.
uint8_t world_area(void);
// In world.c: copies the player's position to the state, for saving.
void world_store(void);

// In world.c: whether the map blocks a step from this position.
uint8_t world_blocked(uint8_t direction, uint16_t from_x, uint16_t from_y);
// Whether a position is in the area on screen and has the object list now loaded.
uint8_t world_in_list(uint16_t x, uint16_t y);

#endif
