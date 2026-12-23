#include <gb/cgb.h>
#include <gb/gb.h>
#include <gbdk/font.h>

#include "music.h"
#include "pack.h"
#include "screens.h"
#include "menu.h"

void draw_text(uint8_t x, uint8_t y, const char *text) {
    for (; *text; text++, x++) {
        VBK_REG = VBK_ATTRIBUTES;
        set_bkg_tile_xy(x, y, TEXT_PALETTE);
        VBK_REG = VBK_TILES;
        set_bkg_tile_xy(x, y, *text - ' '); // font starts at tile 0 with a space
    }
}

static void fatal(const char *text) {
    draw_text(0, 0, text);
    SHOW_BKG;
    DISPLAY_ON;
    while (1) vsync();
}

static const palette_color_t text_palette[4] = {
    RGB(0, 0, 0), RGB(10, 10, 10), RGB(20, 20, 20), RGB(31, 31, 31)};

void main(void) {
    DISPLAY_OFF;
    font_init();
    font_color(3, 0);
    font_load(font_ibm);
    if (_cpu != CGB_TYPE) fatal("GBC REQUIRED");
    cpu_fast();
    if (!pack_valid()) fatal("NO ASSET PACK");
    set_bkg_palette(TEXT_PALETTE, 1, text_palette);
    dialogue_init();
    music_init();
    menu_start();
    world_init();
    while (1) {
        world_run();
        viewer_run();
    }
}
