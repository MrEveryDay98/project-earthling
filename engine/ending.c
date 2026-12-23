#pragma bank 12
// The ending. Runs a script that earthling/ending.py makes, see docs/ending-format.md.
#include "ending.h"

#include <gb/cgb.h>

#include "effects.h"
#include "music.h"
#include "pack.h"
#include "screens.h"
#include "state.h"

#define FIRST_ASSET 3 // of ASSET_BATTLE
#define COLUMNS 20
#define ROWS 16
#define TEXT_ROWS 2 // below the picture
#define FIGURES 12
#define SPRITES 6 // of a figure
#define TILE_BLOCK 16 // tiles read at a time

enum { DO_END, DO_WAIT, DO_HIDE, DO_PAGE, DO_SHOW, DO_LOAD, DO_PLACE, DO_MOVE, DO_REMOVE,
       DO_REPEAT, DO_AGAIN, DO_TEXT, DO_NAME, DO_SONG };

#define TEXT_LINE 1
#define TEXT_NAMES 8 // below: character 0-5's name, from 2

typedef struct {
    int8_t x, y;
    uint8_t tile, prop;
} sprite_t;

typedef struct {
    uint8_t count;
    sprite_t sprites[SPRITES];
} pose_t;

typedef struct {
    uint8_t shown;
    int16_t x;
    uint8_t y;
    int8_t step_x, step_y; // per frame
    pose_t pose;
} figure_t;

static struct {
    uint8_t asset;
    uint16_t script, poses, colours, texts;
} header;

static figure_t figures[FIGURES];
static uint16_t pc, again;
static uint8_t repeats;
static uint16_t now; // the frame everything has got to; loading takes some, which are made up for
static uint8_t visible, soft;
static uint8_t parts, part_left; // of the text; frames / 2
static uint16_t text;
static palette_color_t colours[64];
static union {
    uint8_t tiles[TILE_BLOCK * 16];
    uint8_t cells[COLUMNS];
} buffer;

static uint8_t next(void) {
    uint8_t value;
    pack_read(ASSET_BATTLE, header.asset, pc++, &value, 1);
    return value;
}

static uint16_t next16(void) {
    uint8_t low = next();
    return low | (uint16_t)next() << 8;
}

static void draw(void) {
    const figure_t *figure = figures;
    const sprite_t *sprite;
    OAM_item_t *item = shadow_OAM;
    uint8_t i, j;
    int16_t x;
    for (i = FIGURES; i; i--, figure++) {
        if (!figure->shown) continue;
        sprite = figure->pose.sprites;
        for (j = figure->pose.count; j; j--, sprite++) {
            x = figure->x + sprite->x + DEVICE_SPRITE_PX_OFFSET_X;
            if (x <= 0 || x >= DEVICE_SCREEN_PX_WIDTH + DEVICE_SPRITE_PX_OFFSET_X) continue;
            if (item == shadow_OAM + 40) return;
            item->x = x;
            item->y = figure->y + sprite->y + DEVICE_SPRITE_PX_OFFSET_Y;
            item->tile = sprite->tile;
            item->prop = sprite->prop;
            item++;
        }
    }
    while (item != shadow_OAM + 40) (item++)->y = 0;
}

static void fill_text(uint8_t palette) {
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(0, ROWS, COLUMNS, TEXT_ROWS, palette);
    VBK_REG = VBK_TILES;
    fill_bkg_rect(0, ROWS, COLUMNS, TEXT_ROWS, CHAR_SPACE);
}

static void next_part(void) {
    uint8_t c, i, column = 0, row = 0, name[NAME_LENGTH + 1];
    pack_read(ASSET_BATTLE, header.asset, text++, &part_left, 1);
    fill_text(DIALOGUE_PALETTE);
    while (1) {
        pack_read(ASSET_BATTLE, header.asset, text++, &c, 1);
        if (!c) break;
        if (c == TEXT_LINE) {
            row++;
            column = 0;
        } else if (c < TEXT_NAMES) {
            for (i = 0; i != sizeof(name); i++) name[i] = 0;
            dialogue_name(c - 1, name);
            for (i = 0; name[i]; i++) set_bkg_tile_xy(column++, ROWS + row, name[i]);
        } else {
            set_bkg_tile_xy(column++, ROWS + row, c);
        }
    }
    parts--;
}

static void wait(uint8_t frames) {
    figure_t *figure;
    uint8_t i;
    for (; frames; frames--) {
        for (figure = figures, i = FIGURES; i; i--, figure++) {
            figure->x += figure->step_x;
            figure->y += figure->step_y;
        }
        draw();
        now++;
        while ((int16_t)(sys_time - now) < 0) vsync();
        if (parts && visible && (now & 1) && !--part_left) next_part();
    }
}

static void hide(void) {
    uint8_t i;
    if (visible) effect_fade(0);
    for (i = 0; i != FIGURES; i++) {
        figures[i].shown = 0;
        figures[i].step_x = figures[i].step_y = 0;
    }
    draw();
    fill_text(0);
    visible = parts = 0;
}

static void load_page(void) {
    uint8_t asset = FIRST_ASSET + next(), i, banks[4];
    uint16_t at = next16();
    pack_read(ASSET_BATTLE, asset, at, banks, sizeof(banks));
    at += sizeof(banks);
    for (i = 0; i != 4; i++) pack_load_chr_bank(banks[i], i < 2 ? 0x90 + (i << 2) : 0x80 + (i << 2));
    for (i = 0; i != 2 * ROWS; i++, at += COLUMNS) {
        pack_read(ASSET_BATTLE, asset, at, buffer.cells, COLUMNS);
        VBK_REG = i < ROWS ? VBK_TILES : VBK_ATTRIBUTES;
        set_bkg_tiles(0, i & (ROWS - 1), COLUMNS, 1, buffer.cells);
        VBK_REG = VBK_TILES;
    }
}

static void load_tiles(void) {
    uint8_t bank = next(), to = next(), left = next(), asset = FIRST_ASSET + next(), count;
    uint16_t at = next16();
    for (; left; left -= count, to += count, at += (uint16_t)count << 4) {
        count = left < TILE_BLOCK - 1 ? left : TILE_BLOCK - 1; // pack_read() takes up to 255
        pack_read(ASSET_BATTLE, asset, at, buffer.tiles, count << 4);
        VBK_REG = bank;
        set_sprite_data(to, count, buffer.tiles);
        VBK_REG = VBK_BANK_0;
    }
}

static void show(void) {
    pack_read(ASSET_BATTLE, header.asset, header.colours + ((uint16_t)next() << 7), colours,
              sizeof(colours));
    if (soft) {
        if (visible) effect_fade(0);
        effect_appear(0, colours);
    } else {
        vsync();
        set_bkg_palette(0, 8, colours);
        set_sprite_palette(0, 8, colours + 32);
    }
    visible = 1;
}

static void set_pose(figure_t *figure) {
    pack_read(ASSET_BATTLE, header.asset, header.poses + next() * (uint16_t)sizeof(pose_t),
              &figure->pose, sizeof(pose_t));
}

static void set_name(void) {
    uint8_t x = next(), y = next();
    const uint8_t *letter = state.player; // capitals only, as the letters of the credits
    while (*letter && x != COLUMNS) set_bkg_tile_xy(x++, y, *letter++);
}

void ending_run(void) BANKED {
    figure_t *figure;
    uint8_t code;
    pack_read(ASSET_RULES, 0, RULES_SOFT, &soft, 1);
    pack_read(ASSET_BATTLE, FIRST_ASSET, 0, &header, sizeof(header));
    header.asset += FIRST_ASSET;
    pc = header.script;
    visible = 0;
    hide();
    HIDE_WIN;
    move_bkg(0, 0);
    SPRITES_8x16;
    SHOW_BKG;
    SHOW_SPRITES;
    now = sys_time;
    while ((code = next()) != DO_END) {
        switch (code) {
            case DO_WAIT: wait(next()); break;
            case DO_HIDE: hide(); break;
            case DO_PAGE: load_page(); break;
            case DO_SHOW: show(); break;
            case DO_LOAD: load_tiles(); break;
            case DO_PLACE:
                figure = figures + next();
                figure->x = next16();
                figure->y = next();
                figure->step_x = figure->step_y = 0;
                set_pose(figure);
                figure->shown = 1;
                break;
            case DO_MOVE:
                figure = figures + next();
                set_pose(figure);
                figure->step_x = next();
                figure->step_y = next();
                break;
            case DO_REMOVE: figures[next()].shown = 0; break;
            case DO_REPEAT:
                repeats = next();
                again = pc;
                break;
            case DO_AGAIN:
                if (--repeats) pc = again;
                break;
            case DO_TEXT:
                parts = next();
                text = header.texts + next16();
                if (parts) next_part();
                else fill_text(0);
                break;
            case DO_NAME: set_name(); break;
            case DO_SONG: music_play(next()); break;
        }
    }
    while (1) wait(1); // as the source does
}
