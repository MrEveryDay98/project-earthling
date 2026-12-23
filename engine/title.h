// What comes before the game, and questions answered letter by letter.
#ifndef TITLE_H
#define TITLE_H
#include <gb/gb.h>

// Shows the title. Then loads one of the saved games, or starts a new one with
// the names the player chooses. Without a title picture in the asset pack, a new
// game starts at once and without names.
void title_run(void) BANKED;
// Asks for the player's own name, in a box above the dialogue window.
void title_ask_player(void) BANKED;

#endif
