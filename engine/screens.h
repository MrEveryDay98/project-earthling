#ifndef SCREENS_H
#define SCREENS_H
#include <gb/gb.h>

#define TEXT_PALETTE 7

void draw_text(uint8_t x, uint8_t y, const char *text);
void world_init(void); // new game
// Both run until SELECT is pressed.
void world_run(void);
void viewer_run(void);

#endif
