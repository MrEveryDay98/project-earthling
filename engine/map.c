#pragma bank 6
// The picture is larger than the screen, so it scrolls. See docs/title-format.md.
#include "map.h"

#include "actors.h"
#include "picture.h"
#include "state.h"

// A pixel of the picture is four metatiles; its top left is at pixel (8, 32) of
// the whole world.
#define LEFT 8
#define TOP 32
#define SPEED 2
#define BLINK 8 // frames
#define MARKER 0

uint8_t map_here(void) BANKED {
    uint8_t area = world_area();
    return area == 1 || area == 2;
}

// Scroll position that puts a point mid-screen, as far as the picture reaches.
static uint8_t centre(uint8_t at, uint8_t half, uint8_t end) {
    if (at < half) return 0;
    at = (at - half) & ~(SPEED - 1);
    return at > end ? end : at;
}

void map_run(void) BANKED {
    picture_t picture;
    uint8_t x, y, end_x, end_y, scroll_x, scroll_y, keys, time = 0, flip = 0;
    if (!picture_show(PICTURE_MAP, &picture)) return;
    world_store();
    x = state.x >> 2;
    y = state.y >> 2;
    // The marker is an arrow whose tip is a corner; it points away from the centre.
    if (x & 0x80) { x -= 7; flip |= S_FLIPX; }
    if (y & 0x80) { y -= 7; flip |= S_FLIPY; }
    x -= LEFT;
    y -= TOP;
    end_x = (picture.width << 3) - DEVICE_SCREEN_PX_WIDTH;
    end_y = (picture.height << 3) - DEVICE_SCREEN_PX_HEIGHT;
    scroll_x = centre(x, DEVICE_SCREEN_PX_WIDTH / 2, end_x);
    scroll_y = centre(y, DEVICE_SCREEN_PX_HEIGHT / 2, end_y);
    set_sprite_tile(MARKER, picture.first);
    set_sprite_prop(MARKER, PICTURE_SPRITE_PALETTE | S_BANK | flip);
    while (joypad()) vsync();
    do {
        if (time & BLINK || (uint8_t)(x + 7 - scroll_x) >= DEVICE_SCREEN_PX_WIDTH + 7
            || (uint8_t)(y + 7 - scroll_y) >= DEVICE_SCREEN_PX_HEIGHT + 7)
            move_sprite(MARKER, 0, 0);
        else
            move_sprite(MARKER, x - scroll_x + DEVICE_SPRITE_PX_OFFSET_X,
                        y - scroll_y + DEVICE_SPRITE_PX_OFFSET_Y);
        vsync();
        move_bkg(scroll_x, scroll_y);
        time++;
        keys = joypad();
        if ((keys & J_LEFT) && scroll_x) scroll_x -= SPEED;
        if ((keys & J_RIGHT) && scroll_x < end_x) scroll_x += SPEED;
        if ((keys & J_UP) && scroll_y) scroll_y -= SPEED;
        if ((keys & J_DOWN) && scroll_y < end_y) scroll_y += SPEED;
    } while (!(keys & (J_A | J_B | J_START)));
    picture_hide();
    while (joypad()) vsync();
    world_warp(state.x, state.y, state.facing);
}
