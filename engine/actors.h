// People and things on the map. Records come from earthling/actors.py.
#ifndef ACTORS_H
#define ACTORS_H
#include <gb/gb.h>

enum { UP, RIGHT, DOWN, LEFT };
extern const int8_t step_x[4], step_y[4];

#define ACTOR_SOLID 1
#define ACTOR_TALKS 2

// Loads an object list and its sprite tiles, waiting for vblank if display_on.
void actors_load(uint8_t list, uint8_t display_on);
// Advances every actor by one frame.
void actors_update(uint16_t player_x, uint16_t player_y);
// Rebuilds all hardware sprites, the player's (4 at screen centre) included.
void actors_draw(uint16_t camera_x, uint16_t camera_y, const uint8_t *player);
// Hides sprites that reach below a screen line, where the window will open.
void actors_hide_below(uint8_t line);
// 1-based number of the actor with this flag at a position, or 0.
uint8_t actor_at(uint16_t x, uint16_t y, uint8_t flag);

void actor_face(uint8_t number, uint8_t direction);

// In world.c: whether the map blocks a step from this position.
uint8_t world_blocked(uint8_t direction, uint16_t from_x, uint16_t from_y);
// Whether a position belongs to the object list now loaded.
uint8_t world_in_list(uint16_t x, uint16_t y);

#endif
