// The dialogue window: 18x4 characters inside a border, on the window layer.
// Messages are already wrapped by earthling/dialogue.py.
#include <gb/cgb.h>
#include <gb/gb.h>

#include "actors.h"
#include "pack.h"
#include "screens.h"
#include "script.h"

#define COLUMNS 18
#define ROWS 4
#define FONT_CHR 31 // its upper half: characters 0x80-0xFF, tile = character

#define CODE_END 0x00
#define CODE_LINE 0x01
#define CODE_PAUSE 0x03
#define CODE_STRING 0x21
#define CODE_NUMBER 0x23

#define CHAR_SPACE 0xA0
#define CHAR_ZERO 0xB0
#define CHAR(letter) ((letter) | 0x80)
#define CHAR_CURSOR 0xFF
#define SECOND_OPTION 9 // column of its cursor, in every pair of options
#define BORDER_TOP_LEFT 0xDB
#define BORDER_TOP 0xDC
#define BORDER_TOP_RIGHT 0xDD
#define BORDER_LEFT 0xDE
#define BORDER_RIGHT 0xDF
#define BORDER_BOTTOM_LEFT 0xFB
#define BORDER_BOTTOM 0xFC
#define BORDER_BOTTOM_RIGHT 0xFD

#define KEYS (J_A | J_B)

// Where the source game keeps the values that messages include.
#define INSERT_ITEM 0x6D04
#define INSERT_NUMBER 0x002A

static const palette_color_t palette[4] = {
    RGB(0, 0, 0), RGB(16, 16, 16), RGB(31, 31, 31), RGB(31, 31, 31)};

static uint8_t lines[ROWS][COLUMNS]; // what is on screen, for scrolling
static uint8_t column, row;
static uint8_t unread; // lines started since the last button press
static uint8_t is_open;
static uint8_t is_read; // no need to wait for a button before moving on

static void wait_for_button(void) {
    while (joypad() & KEYS) vsync();
    while (!(joypad() & KEYS)) vsync();
    unread = 0;
}

static void clear_line(uint8_t y) {
    uint8_t x;
    for (x = 0; x != COLUMNS; x++) lines[y][x] = CHAR_SPACE;
}

static void draw_lines(void) {
    set_win_tiles(1, 1, COLUMNS, ROWS, lines[0]);
}

static void new_line(void) {
    uint8_t x, y;
    column = 0;
    if (row + 1 != ROWS) {
        row++;
    } else {
        if (unread == ROWS) wait_for_button(); // never scroll away unread text
        for (y = 0; y != ROWS - 1; y++)
            for (x = 0; x != COLUMNS; x++) lines[y][x] = lines[y + 1][x];
        clear_line(ROWS - 1);
        draw_lines();
    }
    unread++;
}

static void put(uint8_t character) {
    if (column == COLUMNS) return;
    lines[row][column] = character;
    set_win_tile_xy(++column, row + 1, character);
    if (joypad() & J_B) return; // hold B to skip ahead
    vsync();
    vsync();
}

// Party names do not exist yet, so inserts show a stand-in.
static void put_name(void) {
    put(CHAR('N'));
    put(CHAR('a'));
    put(CHAR('m'));
    put(CHAR('e'));
}

static void put_number(uint16_t value) {
    uint8_t digits[5], n = 0;
    do {
        digits[n++] = CHAR_ZERO + (uint8_t)(value % 10);
        value /= 10;
    } while (value);
    while (n) put(digits[--n]);
}

static void draw_frame(void) {
    uint8_t i;
    VBK_REG = VBK_ATTRIBUTES;
    fill_win_rect(0, 0, COLUMNS + 2, ROWS + 2, DIALOGUE_PALETTE);
    VBK_REG = VBK_TILES;
    fill_win_rect(1, 0, COLUMNS, 1, BORDER_TOP);
    fill_win_rect(1, ROWS + 1, COLUMNS, 1, BORDER_BOTTOM);
    fill_win_rect(0, 1, 1, ROWS, BORDER_LEFT);
    fill_win_rect(COLUMNS + 1, 1, 1, ROWS, BORDER_RIGHT);
    set_win_tile_xy(0, 0, BORDER_TOP_LEFT);
    set_win_tile_xy(COLUMNS + 1, 0, BORDER_TOP_RIGHT);
    set_win_tile_xy(0, ROWS + 1, BORDER_BOTTOM_LEFT);
    set_win_tile_xy(COLUMNS + 1, ROWS + 1, BORDER_BOTTOM_RIGHT);
    for (i = 0; i != ROWS; i++) clear_line(i);
    draw_lines();
}

void dialogue_init(void) {
    asset_t font;
    set_bkg_palette(DIALOGUE_PALETTE, 1, palette);
    if (pack_find(ASSET_CHR, FONT_CHR, &font)) {
        pack_map(&font);
        set_bkg_data(128, 128, font.data + 0x800);
    }
}

static void open(void) {
    if (is_open) return;
    draw_frame();
    move_win(DEVICE_WINDOW_PX_OFFSET_X, DEVICE_SCREEN_PX_HEIGHT - (ROWS + 2) * 8);
    actors_hide_below(DEVICE_SCREEN_PX_HEIGHT - (ROWS + 2) * 8);
    vsync(); // sprite changes and window appear together
    SHOW_WIN;
    column = row = 0;
    unread = is_open = 1;
    is_read = 1;
}

static void print(uint16_t message) {
    asset_t index, script;
    const uint8_t *text;
    const uint8_t *name;
    uint8_t chunk;
    uint16_t insert;

    if (!pack_find(ASSET_TEXT_INDEX, 0, &index)) return;
    pack_map(&index);
    text = index.data + message * 3;
    chunk = text[0];
    message = text[1] | ((uint16_t)text[2] << 8);
    if (!pack_find(ASSET_TEXT, chunk, &script)) return;
    pack_map(&script);
    text = script.data + message;

    while (*text != CODE_END) {
        switch (*text) {
            case CODE_LINE: new_line(); break;
            case CODE_PAUSE: wait_for_button(); unread = 1; break;
            case CODE_STRING:
                insert = text[1] | ((uint16_t)text[2] << 8);
                text += 2;
                if (insert == INSERT_ITEM && (name = script_item_name()) != 0) {
                    while (*name) put(*name++);
                    pack_map(&script);
                } else {
                    put_name();
                }
                break;
            case CODE_NUMBER:
                insert = text[1] | ((uint16_t)text[2] << 8);
                text += 4;
                put_number(insert == INSERT_NUMBER ? script_number : 0);
                break;
            default: put(*text);
        }
        text++;
    }
}

// Starts a line of its own for whatever comes next.
static void begin(uint8_t wait) {
    if (!is_open) {
        open();
        return;
    }
    if (wait && !is_read) wait_for_button();
    if (column) new_line();
}

void dialogue_show(uint16_t message) {
    begin(1);
    is_read = 0;
    print(message);
}

uint8_t dialogue_choose(uint16_t options) {
    uint8_t keys, previous, second = 0;
    begin(0);
    print(options);
    previous = 0xFF;
    while (1) {
        set_win_tile_xy(1, row + 1, second ? CHAR_SPACE : CHAR_CURSOR);
        set_win_tile_xy(1 + SECOND_OPTION, row + 1, second ? CHAR_CURSOR : CHAR_SPACE);
        vsync();
        keys = joypad();
        previous = keys & ~previous; // newly pressed
        if (previous & J_LEFT) second = 0;
        if (previous & J_RIGHT) second = 1;
        if (previous & KEYS) break;
        previous = keys;
    }
    lines[row][second ? SECOND_OPTION : 0] = CHAR_CURSOR;
    while (joypad() & KEYS) vsync();
    unread = 0;
    is_read = 1;
    return previous & J_B ? 2 : second;
}

uint8_t dialogue_is_open(void) {
    return is_open;
}

void dialogue_close(void) {
    if (!is_open) return;
    if (!is_read) wait_for_button();
    while (joypad() & KEYS) vsync();
    HIDE_WIN;
    is_open = 0;
}
