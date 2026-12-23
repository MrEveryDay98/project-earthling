// Interaction scripts: talking to, checking and walking into map objects.
#ifndef SCRIPT_H
#define SCRIPT_H
#include <gb/gb.h>

#define EVENT_TALK 0x0A
#define EVENT_CHECK 0x0B
#define EVENT_TOUCH 0x35 // the player walked into it

// Runs an object's script for an event (actor: 1-based number, see actors.h).
// Returns whether it showed any text.
uint8_t script_run(uint8_t actor, uint8_t event, uint8_t player_facing) BANKED;
void script_open_gift(uint8_t actor) BANKED;

// Values that messages can include.
extern uint16_t script_number;
extern uint8_t script_item_name[12]; // zero-terminated characters

#endif
