// Interaction scripts: talking to, checking and walking into map objects.
#ifndef SCRIPT_H
#define SCRIPT_H
#include <gb/gb.h>

#define EVENT_TALK 0x0A
#define EVENT_CHECK 0x0B
#define EVENT_TOUCH 0x35 // the player walked into it

void script_init(void); // new game
// Runs an object's script for an event (actor: 1-based number, see actors.h).
// Returns whether it showed any text.
uint8_t script_run(uint8_t actor, uint8_t event, uint8_t player_facing);
void script_open_gift(uint8_t actor);

uint8_t event_flag(uint8_t flag);
uint8_t gift_flag(uint16_t flag);

// Values that messages can include.
extern uint16_t script_number;
// Zero-terminated characters. Maps the bank they are in.
const uint8_t *script_item_name(void);

#endif
