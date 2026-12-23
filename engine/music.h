// Plays songs and sound effects from the timer interrupt. Data comes from
// earthling/songs.py and earthling/sounds.py.
#ifndef MUSIC_H
#define MUSIC_H
#include <gb/gb.h>

// Call after cpu_fast(), which changes the timer's rate.
void music_init(void);
// Turns the sound chip on, for music_init().
void speaker_init(void) BANKED;
// 0 keeps the current song, as does its own number; 0x3F and up stop the music.
// Keeps the mapped ROM bank.
void music_play(uint8_t number);

// The kinds of sound effect; add the source game's number of the effect.
#define SOUND_NOISE 0x00
#define SOUND_BOTH 0x20 // on both pulse channels
#define SOUND_TRIANGLE 0x40
#define SOUND_PULSE 0x60
// Starts at the next tick. Two of the same kind before that: the last one wins.
void sound_play(uint8_t sound);

// Those that the engine starts by itself; scripts and battles have more.
enum {
    SOUND_FLASH = SOUND_NOISE + 2,
    SOUND_BEATEN = SOUND_NOISE + 6,
    SOUND_QUAKE = SOUND_NOISE + 7,
    SOUND_DOOR = SOUND_NOISE + 8,
    SOUND_EQUIP = SOUND_TRIANGLE + 4,
    SOUND_PRESS = SOUND_PULSE + 5, // a button that a menu takes
    SOUND_RECEIVE = SOUND_PULSE + 6,
    SOUND_HEAL = SOUND_PULSE + 7,
    SOUND_LEARN = SOUND_PULSE + 9,
    SOUND_OPEN = SOUND_PULSE + 10, // a present
    SOUND_MOVE = SOUND_PULSE + 13, // the cursor
    SOUND_LETTER = SOUND_PULSE + 14
};

#endif
