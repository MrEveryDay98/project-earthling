// The map that one of the items shows.
#ifndef MAP_H
#define MAP_H
#include <gb/gb.h>

uint8_t map_here(void) BANKED; // whether the player is somewhere on it
// Shows it until a button is pressed, then redraws the world.
void map_run(void) BANKED;

#endif
