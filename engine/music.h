// Plays songs from the timer interrupt. Data comes from earthling/songs.py.
#ifndef MUSIC_H
#define MUSIC_H
#include <gb/gb.h>

// Call after cpu_fast(), which changes the timer's rate.
void music_init(void);
// 0 keeps the current song, as does its own number; 0x3F and up stop the music.
// Keeps the mapped ROM bank.
void music_play(uint8_t number);

#endif
