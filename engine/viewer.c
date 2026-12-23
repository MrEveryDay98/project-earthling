#pragma bank 2
// Debug screen: browses every converted CHR page.
// LEFT/RIGHT: page. A: cycle the current area's four palettes and greyscale.
#include <gb/cgb.h>
#include <gb/gb.h>

#include "pack.h"
#include "screens.h"

#define CHR_PAGES 64

static const palette_color_t text_palette[4] = {
    RGB(0, 0, 0), RGB(10, 10, 10), RGB(20, 20, 20), RGB(31, 31, 31)};

static void draw_page(uint8_t page) {
    char label[] = "CHR PAGE 000";
    label[9] = '0' + page / 100;
    label[10] = '0' + page / 10 % 10;
    label[11] = '0' + page % 10;
    draw_text(2, 0, label);
    pack_load_chr(page);
}

static void draw_palette(uint8_t palette) {
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(2, 2, 16, 16, BKGF_BANK1 | palette);
    VBK_REG = VBK_TILES;
}

void viewer_run(void) BANKED {
    uint8_t page = 0, palette = TEXT_PALETTE, x, y, keys, previous = J_SELECT;

    load_font();
    screen_hide(0);
    move_bkg(0, 0);
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(0, 0, 32, 32, TEXT_PALETTE);
    VBK_REG = VBK_TILES;
    fill_bkg_rect(0, 0, 32, 32, 0);
    for (y = 0; y != 16; y++)
        for (x = 0; x != 16; x++) set_bkg_tile_xy(x + 2, y + 2, (y << 4) | x);
    draw_palette(palette);
    SHOW_BKG;
    draw_page(page);
    set_bkg_palette(TEXT_PALETTE, 1, text_palette);

    while (1) {
        vsync();
        keys = joypad();
        x = keys & ~previous;
        previous = keys;
        if (x & J_SELECT) return;
        if ((x & J_RIGHT) && page + 1 != CHR_PAGES) draw_page(++page);
        if ((x & J_LEFT) && page) draw_page(--page);
        if (x & J_A) {
            if (palette == TEXT_PALETTE) palette = 0;
            else if (++palette == 4) palette = TEXT_PALETTE;
            draw_palette(palette);
        }
    }
}
