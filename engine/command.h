// The command menu.
#ifndef COMMAND_H
#define COMMAND_H
#include <gb/gb.h>

// Opens it over the world, and carries out what the player picks.
void command_menu(void) BANKED;
void command_button(uint8_t what) BANKED; // BUTTON_STATE or BUTTON_MAP

#endif
