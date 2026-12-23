#pragma bank 4
// Effects on the whole picture. The NES changes colours by whole steps of
// brightness, four from white to black; so does this.
#include "effects.h"

#include <gb/cgb.h>

#define COLORS 64 // 32 for the background, 32 for sprites
#define MAP_COLORS 16
#define STEPS 4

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

// Moves the first colours towards one; step STEPS reaches it.
static void tint(palette_color_t to, uint8_t step, uint8_t count) {
    static palette_color_t mixed[COLORS];
    uint8_t i;
    for (i = 0; i != count; i++) mixed[i] = step == STEPS ? to : mix(kept[i], to, step);
    vsync();
    set_bkg_palette(0, count == COLORS ? 8 : count >> 2, mixed);
    if (count != COLORS) return;
    vsync();
    set_sprite_palette(0, 8, mixed + COLORS / 2);
}

static void wait(uint8_t frames) {
    while (frames--) vsync();
}

void effect_flash(void) BANKED {
    static const palette_color_t tints[3] = {RGB(31, 24, 30), RGB(31, 28, 18), RGB(31, 31, 31)};
    uint8_t i;
    keep();
    for (i = 0; i != 60; i++) tint(tints[i % 3], STEPS, COLORS);
    tint(0, 0, COLORS);
}

void effect_leave(uint8_t how) BANKED {
    palette_color_t to = 0;
    uint8_t i;
    if (how == LEAVE_FLASHING) effect_flash();
    if (how == LEAVE_WHITE) to = RGB(31, 31, 31);
    if (how == LEAVE_WHIRL || how == LEAVE_STARS) to = RGB(0, 14, 29);
    keep();
    for (i = 1; i <= STEPS; i++) {
        tint(to, i, COLORS);
        wait(3);
    }
    DISPLAY_OFF;
    tint(0, 0, COLORS);
}

void effect_darken(void) BANKED {
    palette_color_t color;
    uint8_t i;
    keep();
    for (i = 0; i != MAP_COLORS; i++) {
        color = kept[i];
        // A step down in each part, stopping at 0.
        kept[i] = ((color & 0x7C00) > 0x2000 ? (color & 0x7C00) - 0x2000 : 0)
            | ((color & 0x03E0) > 0x0100 ? (color & 0x03E0) - 0x0100 : 0)
            | ((color & 0x001F) > 0x0008 ? (color & 0x001F) - 0x0008 : 0);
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
