#pragma bank 4
// Effects on the whole picture. The NES changes colours by whole steps of
// brightness, four from white to black; so does this.
#include "effects.h"

#include <gb/cgb.h>
#include <rand.h>

#include "music.h"
#include "pack.h"
#include "screens.h"
#include "state.h"

#define COLORS 64 // 32 for the background, 32 for sprites
#define MAP_COLORS 16
#define STEPS 4
#define QUAKES 248 // the event flag that makes the ground shake now and then

static palette_color_t kept[COLORS];

static void keep(void) {
    uint8_t *to = (uint8_t *)kept;
    uint8_t i;
    vsync();
    for (i = 0; i != 64; i++) {
        BCPS_REG = i;
        *to++ = BCPD_REG;
    }
    vsync();
    for (i = 0; i != 64; i++) {
        OCPS_REG = i;
        *to++ = OCPD_REG;
    }
}

static palette_color_t mix(palette_color_t from, palette_color_t to, uint8_t step) {
    palette_color_t out = 0;
    uint8_t i, a, b;
    for (i = 3; i; i--) {
        a = (uint8_t)(from >> 10) & 31;
        b = (uint8_t)(to >> 10) & 31;
        out <<= 5;
        out |= (uint8_t)(a * (STEPS - step) + b * step) / STEPS;
        from <<= 5;
        to <<= 5;
    }
    return out;
}

// Moves the first colours towards one; step STEPS reaches it. Mixing takes about as
// long as a step in the source, 4 frames.
static void tint(palette_color_t to, uint8_t step, uint8_t count) {
    static palette_color_t mixed[COLORS];
    uint8_t i;
    for (i = 0; i != count; i++) mixed[i] = step == STEPS ? to : mix(kept[i], to, step);
    vsync();
    set_bkg_palette(0, count == COLORS ? 8 : count >> 2, mixed);
    if (count == COLORS) set_sprite_palette(0, 8, mixed + COLORS / 2);
}

static void wait(uint8_t frames) {
    while (frames--) vsync();
}

void effect_flash(void) BANKED {
    static const palette_color_t tints[3] = {RGB(31, 23, 31), RGB(28, 28, 15), RGB(31, 31, 31)};
    uint8_t i, soft;
    pack_read(ASSET_RULES, 0, RULES_SOFT, &soft, 1);
    keep();
    if (soft) { // one tint comes and goes in the same time
        for (i = 1; i != 2 * STEPS; i++) {
            tint(tints[0], i < STEPS ? i : 2 * STEPS - i, COLORS);
            wait(5); // mixing takes a while too
        }
    } else {
        for (i = 0; i != 60; i++) tint(tints[i % 3], STEPS, COLORS);
    }
    tint(0, 0, COLORS);
}

void effect_fade(palette_color_t to) BANKED {
    uint8_t i;
    keep();
    for (i = 1; i <= STEPS; i++) tint(to, i, COLORS);
}

void effect_appear(palette_color_t from, const palette_color_t *colours) BANKED {
    uint8_t i;
    for (i = 0; i != COLORS; i++) kept[i] = colours[i];
    for (i = STEPS; i--;) tint(from, i, COLORS);
}

void effect_leave(uint8_t how) BANKED {
    palette_color_t to = 0;
    if (how == LEAVE_FLASHING) effect_flash();
    if (how == LEAVE_WHITE) to = RGB(31, 31, 31);
    if (how == LEAVE_WHIRL || how == LEAVE_STARS) to = RGB(0, 12, 31);
    effect_fade(to);
    screen_hide(how == LEAVE_WHITE ? to : 0);
    set_sprite_palette(0, 8, kept + COLORS / 2);
}

// A NES colour is a hue and 16 times its brightness, which goes down by one.
void effect_darken(void) BANKED {
    static palette_color_t nes[64];
    uint8_t i, n;
    keep();
    pack_read(ASSET_RULES, 0, RULES_COLORS, nes, sizeof(nes));
    for (i = 0; i != MAP_COLORS; i++) {
        if (i == 14) continue; // used by the original's windows
        for (n = 63; n && nes[n] != kept[i]; n--);
        kept[i] = nes[n < 16 ? 15 : n - 16];
    }
    tint(0, 0, MAP_COLORS);
}

void effect_shake(void) BANKED {
    uint8_t i;
    for (i = 0; i != 16; i++) {
        SCX_REG ^= 4;
        wait(2);
    }
}

uint8_t effect_quake(void) BANKED {
    static palette_color_t before[MAP_COLORS];
    uint8_t i, keys = 0;
    if (!event_flag(QUAKES) || (rand() & 0xC0)) return 0;
    keep();
    for (i = 0; i != MAP_COLORS; i++) before[i] = kept[i];
    effect_darken();
    for (i = 0; i != 10; i++) {
        sound_play(SOUND_NOISE + 7);
        SCX_REG ^= 4;
        keys |= joypad();
        wait(1);
    }
    for (i = 0; i != MAP_COLORS; i++) kept[i] = before[i];
    tint(0, 0, MAP_COLORS);
    return keys;
}
