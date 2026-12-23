#ifndef SCREENS_H
#define SCREENS_H
#include <gb/gb.h>

#define TEXT_PALETTE 7
#define DIALOGUE_PALETTE 6

void draw_text(uint8_t x, uint8_t y, const char *text);
void world_init(void); // new game
// Both run until SELECT is pressed.
void world_run(void);
void viewer_run(void);


void dialogue_init(void);
// Shows a message in the window and returns once the player has dismissed it.
void dialogue_show(uint16_t message);

#endif
