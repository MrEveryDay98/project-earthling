#ifndef SCREENS_H
#define SCREENS_H
#include <gb/gb.h>

#define TEXT_PALETTE 7
#define DIALOGUE_PALETTE 6

void draw_text(uint8_t x, uint8_t y, const char *text);
void world_music(uint8_t song); // 0 = keep playing
void world_init(void); // puts the player where the state says
// Both run until SELECT is pressed.
void world_run(void);
void viewer_run(void) BANKED;

void dialogue_init(void);
// Characters of the game's font
#define CHAR_SPACE 0xA0
#define CHAR_DOLLAR 0xA4
#define CHAR_ZERO 0xB0
#define CHAR_MARK 0xFE
#define CHAR_CURSOR 0xFF

#define DIALOGUE_COLUMNS 18
#define DIALOGUE_ROWS 4

// All of these may be called from banked code.

// Prints a message, opening the window if need be. If the window already holds
// one, waits for a button first.
void dialogue_show(uint16_t message);
// Prints a line with two options below the last message. Returns 0 or 1 for the
// option picked with A, or 2 for B.
uint8_t dialogue_choose(uint16_t options);
uint8_t dialogue_is_open(void);
// Waits until the player has dismissed the last message, then closes the window.
void dialogue_close(void);
void dialogue_show_cash(void); // in the window's top border, until it closes
void dialogue_name(uint8_t *to); // writes a party member's name

// A second box above the window, with the same number of rows and columns.
extern uint8_t menu_text[DIALOGUE_ROWS][DIALOGUE_COLUMNS];
void dialogue_open_menu(void);
void dialogue_draw_menu(void); // after changing menu_text
void dialogue_close_menu(void);

#endif
