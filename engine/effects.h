// Effects on the whole picture, for scripts.
#ifndef EFFECTS_H
#define EFFECTS_H
#include <gb/gb.h>

// How the picture goes when a script moves the party. The numbers are the source's.
enum { LEAVE_PLAIN, LEAVE_DOOR, LEAVE_WHITE, LEAVE_FLASHING, LEAVE_WHIRL, LEAVE_STARS,
       LEAVE_IN_LINE, LEAVE_ENDING };

// Fades out and switches the display off, with all colours back.
void effect_leave(uint8_t how) BANKED;
void effect_darken(void) BANKED; // the map, by a quarter each time
void effect_flash(void) BANKED;
void effect_shake(void) BANKED;

#endif
