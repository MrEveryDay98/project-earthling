// Menus shown above the dialogue window. All wait for A or B.
#ifndef MENU_H
#define MENU_H
#include <gb/gb.h>

#define MENU_CANCEL 0xFF

// Lists items, 0 for gaps to leave out, in a buffer in RAM. Returns an index
// into it or MENU_CANCEL.
uint8_t menu_items(const uint8_t *items, uint8_t count, uint8_t prices) BANKED;
// Returns the index of a party member or MENU_CANCEL.
uint8_t menu_party(void) BANKED;
// Asks for an amount up to 9999. Returns 0 if cancelled.
uint8_t menu_number(uint16_t *value) BANKED;
// At power-on. Loads the saved game, or starts a new one.
void menu_start(void) BANKED;

// For code in bank 2 only.
uint8_t menu_pressed(void); // waits a frame, then returns the newly pressed keys
void menu_open(uint8_t rows); // with menu_text empty
// Opens a box that menus share instead of opening their own; 0 ends that.
void menu_keep_open(uint8_t rows);
void menu_write(uint8_t *to, const char *text);
void menu_write_number(uint8_t *end, uint32_t value); // end: the last digit

#endif
