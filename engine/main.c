#include <gb/cgb.h>
#include <gb/gb.h>
#include <gbdk/font.h>

#include "music.h"
#include "pack.h"
#include "screens.h"
#include "title.h"

void load_font(void) {
    font_init();
    font_color(3, 0);
    font_load(font_ibm);
}

void draw_text(uint8_t x, uint8_t y, const char *text) {
    for (; *text; text++, x++) {
        VBK_REG = VBK_ATTRIBUTES;
        set_bkg_tile_xy(x, y, TEXT_PALETTE);
        VBK_REG = VBK_TILES;
        set_bkg_tile_xy(x, y, *text - ' '); // font starts at tile 0 with a space
    }
}

static void fatal(const char *text) {
    static const palette_color_t colours[4] = {0, 0, 0, RGB(31, 31, 31)};
    load_font();
    set_bkg_palette(TEXT_PALETTE, 1, colours);
    draw_text(0, 0, text);
    SHOW_BKG;
    while (1) vsync();
}

void main(void) {
    // A flash cartridge's menu may leave another bank mapped than a console that was
    // just switched on.
    VBK_REG = VBK_BANK_0;
    screen_hide(0);
    if (_cpu != CGB_TYPE) fatal("GBC REQUIRED");
    cpu_fast();
    if (!pack_valid()) fatal("NO ASSET PACK");
    dialogue_init();
    music_init();
    title_run();
    world_init();
    world_run();
}
