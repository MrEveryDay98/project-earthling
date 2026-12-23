#ifndef SCREENS_H
#define SCREENS_H
#include <gb/gb.h>

#define TEXT_PALETTE 7
#define DIALOGUE_PALETTE 6

// Fills the picture with one colour while the next one loads. A switched-off
// display would be white. world_warp() and world_return() call it if need be.
void screen_hide(uint16_t colour);
void load_font(void); // for draw_text(); switches the display off for a while
void draw_text(uint8_t x, uint8_t y, const char *text);
void world_music(uint8_t song); // 0 = keep playing
void world_tiles(uint8_t bank); // the map's, or one CHR bank for all of them
void world_margin(void); // draws what a shaking picture shows on its right
void world_init(void); // puts the player where the state says
// Both run until SELECT is pressed.
void world_run(void);
void viewer_run(void) BANKED;

void dialogue_init(void);
void dialogue_colours(void);
// Characters of the game's font
#define CHAR_SPACE 0xA0
#define CHAR_DOLLAR 0xA4
#define CHAR_ZERO 0xB0
#define CHAR_MARK 0xFE
#define CHAR_DOT 0xA5
#define CHAR_MELODY 0x96
#define CHAR_CURSOR 0xFF

#define SCREEN_HEIGHT 18
#define DIALOGUE_COLUMNS 18
#define DIALOGUE_ROWS 4
#define MENU_ROWS 8

// All of these may be called from banked code.

// Prints a message, opening the window if need be. If the window already holds
// one, waits for a button first.
void dialogue_show(uint16_t message);
// The same without waiting, for the second half of a sentence.
void dialogue_continue(uint16_t message);
// Prints a line with two options below the last message. Returns 0 or 1 for the
// option picked with A, or 2 for B.
uint8_t dialogue_choose(uint16_t options);
uint8_t dialogue_is_open(void);
// Waits until the player has dismissed the last message, then closes the window.
void dialogue_close(void);
void dialogue_show_cash(void); // in the window's top border, until it closes
void dialogue_name(uint8_t character, uint8_t *to); // without a zero at the end

// A second box above the window, with up to MENU_ROWS rows.
extern uint8_t menu_text[MENU_ROWS][DIALOGUE_COLUMNS];
extern uint8_t dialogue_lines[DIALOGUE_ROWS][DIALOGUE_COLUMNS]; // the window's text
void dialogue_open_menu(uint8_t rows);
void dialogue_draw_menu(void); // after changing menu_text
void dialogue_close_menu(void);
void dialogue_open_page(void); // an empty box that fills the screen

// For battles: a second box that shares its lower border with the window. The
// functions above that wait or scroll don't know about it.
void dialogue_open_battle(uint8_t rows);
void dialogue_clear(void); // empties the window, title in the border included
extern uint8_t dialogue_top; // the row of the window's upper border
extern uint8_t dialogue_unread; // lines since the last button; 0 = don't wait
void dialogue_draw_lines(void); // after changing dialogue_lines
void dialogue_put(uint8_t character);
void dialogue_new_line(void);
void dialogue_wait(void); // for A or B

#endif
