// Effects on the whole picture, for scripts.
#ifndef EFFECTS_H
#define EFFECTS_H
#include <gb/gb.h>

// How the picture goes when a script moves the party. The numbers are the source's.
enum { LEAVE_PLAIN, LEAVE_DOOR, LEAVE_WHITE, LEAVE_FLASHING, LEAVE_WHIRL, LEAVE_STARS,
       LEAVE_IN_LINE, LEAVE_ENDING };

// Fades out and switches the display off, with all colours back.
void effect_leave(uint8_t how) BANKED;
// Everything turns into one colour, or from it into these: 32 for the background,
// 32 for sprites.
void effect_fade(uint16_t to) BANKED;
void effect_appear(uint16_t from, const uint16_t *colours) BANKED;
void effect_darken(void) BANKED; // the map, by a quarter each time
void effect_flash(void) BANKED;
void effect_shake(void) BANKED;
void effect_crash(void) BANKED; // grey and shaking; nothing with soft flashes
void effect_melody(uint8_t frames) BANKED;
void effect_sparks(uint8_t number) BANKED; // from an actor
void effect_concert(void) BANKED; // the party sings and dances
// For every tick: a short one, if the story wants any. Returns the keys pressed.
uint8_t effect_quake(void) BANKED;

#endif
