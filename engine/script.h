// Interaction scripts: talking to, checking and walking into map objects.
#ifndef SCRIPT_H
#define SCRIPT_H
#include <gb/gb.h>

#define EVENT_TALK 0x0A
#define EVENT_CHECK 0x0B
#define EVENT_PSI 0x0C
#define EVENT_ITEM 0x0D
#define EVENT_TOUCH 0x35 // the player walked into it

// Runs an object's script for an event (actor: 1-based number, see actors.h).
// Returns whether it showed any text.
uint8_t script_run(uint8_t actor, uint8_t event, uint8_t player_facing) BANKED;
// The same for using an item or PSI on the object.
uint8_t script_use(uint8_t actor, uint8_t event, uint8_t what, uint8_t player_facing) BANKED;
void script_open_gift(uint8_t actor) BANKED;

// Values that messages can include.
extern uint16_t script_number;
extern uint8_t script_item_name[16]; // zero-terminated characters
extern uint8_t script_user, script_target; // character numbers

// For code in bank 2 only.
void script_select(uint8_t item); // sets its name, and its price as the number
// These work on bags and storage.
uint8_t script_find(const uint8_t *slots, uint8_t count, uint8_t item); // slot, or count
uint8_t script_add(uint8_t *slots, uint8_t count, uint8_t item); // returns 0 if full
// Sends the party to a place once the script ends (packed like a door's
// destination, see docs/objects-format.md).
void script_travel(uint16_t x, uint16_t y);
void script_remove(uint8_t *slots, uint8_t count, uint8_t slot);

#endif
