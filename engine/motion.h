// What moves the party: its own steps, scripts and vehicles.
#ifndef MOTION_H
#define MOTION_H
#include <gb/gb.h>

// How the party travels
enum { ON_FOOT, ABSENT, AEROPLANE, TANK, BOAT, TRAIN, ROPEWAY };
extern uint8_t vehicle;

#define MOTION_KEEPS_ACTORS 2 // even where another object list begins
#define MOTION_HIDES_ACTORS 4 // nobody is seen from the train
extern uint8_t motion_busy; // nonzero while the player may do no more than walk

// Ways count clockwise from up, eight to the turn. NOWHERE is none.
#define NOWHERE 0x80
// The way of the last step if it was a straight one, as a facing (UP to LEFT);
// NOWHERE after diagonal ones. Doors and scripts that ask for a facing look here.
extern uint8_t motion_facing;
// Walks a way, and runs the script of whatever is walked into. Returns 0 if no
// time has passed.
uint8_t motion_step(uint8_t way) BANKED;
// The same for the held keys of the D-pad, two of which make a diagonal.
uint8_t motion_walk(uint8_t keys) BANKED;
// What the held ones of B and SELECT are for. Everything on the map is twice as
// fast from the next step on while that is BUTTON_RUN.
uint8_t motion_button(uint8_t keys) BANKED;
// Whether the map blocks a step from here.
uint8_t motion_blocked(uint8_t way, uint16_t x, uint16_t y) BANKED;
// Gathers the party where the player is, after a warp. They stand behind each
// other if motion_in_line.
void motion_arrive(void) BANKED;
extern uint8_t motion_in_line;
void motion_return(void) BANKED; // reloads the party's pictures
// Shows the party as the state has it. New members appear behind the last one.
void motion_party(void) BANKED;

// Sends an actor along a path at this offset in the script chunk. Its script
// goes on from resume at the end.
void motion_path(uint8_t actor, uint16_t path, uint8_t resume) BANKED;
// Makes an actor run off the screen for good.
void motion_flee(uint8_t actor) BANKED;
// Takes the party on board, or off again with ON_FOOT. The argument is a facing
// of eight, or for the train the number of its route.
void motion_ride(uint8_t vehicle, uint8_t argument) BANKED;
void motion_land(void) BANKED; // begins an aeroplane's landing
// PSI Teleport, to a place packed like a door's destination. The party has to
// run up to it, and the player may steer; if anything is in the way, it fails.
void motion_teleport(uint16_t x, uint16_t y) BANKED;
// Moves everybody until the player is free again (returns 0) or a script is due
// (returns its actor): from motion_resume, or from its start if that is 0.
uint8_t motion_run(void) BANKED;
extern uint8_t motion_resume;

#endif
