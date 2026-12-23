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
// Prints a message, opening the window if need be. If the window already holds
// one, waits for a button first.
void dialogue_show(uint16_t message);
// Prints a line with two options below the last message. Returns 0 or 1 for the
// option picked with A, or 2 for B.
uint8_t dialogue_choose(uint16_t options);
uint8_t dialogue_is_open(void);
// Waits until the player has dismissed the last message, then closes the window.
void dialogue_close(void);

#endif
