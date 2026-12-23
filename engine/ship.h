#ifndef SHIP_H
#define SHIP_H
#include <gb/gb.h>

// The scenes before and after the last battle. Both leave the screen black, but the
// first expects the map and the second a black screen.
void ship_rise(void) BANKED;
void ship_sink(void) BANKED;

#endif
