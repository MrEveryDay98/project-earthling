#pragma bank 6
// Runs once, so it need not take space in bank 0 beside the rest of music.c.
#include "music.h"

void speaker_init(void) BANKED {
    uint8_t i;
    NR52_REG = 0x80;
    NR51_REG = 0xFF;
    NR50_REG = 0x77;
    NR10_REG = 0;
    for (i = 0; i != 8; i++) { // the NES's triangle
        AUD3WAVE[i] = 0xFE - i * 0x22;
        AUD3WAVE[i + 8] = 0x01 + i * 0x22;
    }
    NR30_REG = 0x80;
}
