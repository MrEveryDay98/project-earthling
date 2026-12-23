// The dialogue window: 18x4 characters inside a border, on the window layer.
// Messages are already wrapped by earthling/dialogue.py.
#include <gb/cgb.h>
#include <gb/gb.h>

#include "actors.h"
#include "music.h"
#include "pack.h"
#include "screens.h"
#include "script.h"
#include "state.h"

#define COLUMNS DIALOGUE_COLUMNS
#define ROWS DIALOGUE_ROWS
#define HEIGHT (ROWS + 2)
#define FONT_CHR 31 // its upper half: characters 0x80-0xFF, tile = character

#define CODE_END 0x00
#define CODE_LINE 0x01
#define CODE_PAUSE 0x03
#define CODE_STRING 0x21
#define CODE_NUMBER 0x23

#define CHAR(letter) ((letter) | 0x80)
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
#define INSERT_USED_ITEM 0x6D24
#define INSERT_USER 0x6D20
#define INSERT_TARGET 0x6D00
#define INSERT_LEADER 0x670A
#define INSERT_FIRST_NAME 0x7478 // 64 bytes apart
#define INSERT_FOOD 0x7689
#define INSERT_PLAYER 0x7420
#define INSERT_NUMBER 0x002A
#define INSERT_ACCOUNT 0x7412
#define INSERT_EARNED 0x7415

static const palette_color_t palette[4] = {
    RGB(0, 0, 0), RGB(16, 16, 16), RGB(31, 31, 31), RGB(31, 31, 31)};

uint8_t dialogue_lines[ROWS][COLUMNS]; // what is on screen, for scrolling
#define lines dialogue_lines
uint8_t menu_text[MENU_ROWS][COLUMNS];
static uint8_t column, row;
uint8_t dialogue_unread; // lines started since the last button press
static uint8_t is_open;
uint8_t dialogue_top; // first row on the window layer; below the menu if one is open
static uint8_t menu_rows;
static uint8_t cash_shown;
static uint8_t is_read; // no need to wait for a button before moving on

// Waits until A and B are up. B may stay held if it is for running.
void dialogue_release(void) {
    while (joypad() & (state.buttons[BUTTON_B] == BUTTON_RUN ? J_A : KEYS)) vsync();
}

void dialogue_wait(void) {
    uint8_t keys = 0xFF, before;
    do {
        vsync();
        before = keys;
        keys = joypad();
    } while (!(keys & ~before & KEYS));
    dialogue_unread = 0;
}

static void turn_page(void) {
    dialogue_wait();
    sound_play(SOUND_PRESS);
}

static void clear_line(uint8_t y) {
    uint8_t x;
    for (x = 0; x != COLUMNS; x++) lines[y][x] = CHAR_SPACE;
}

void dialogue_draw_lines(void) {
    set_win_tiles(1, dialogue_top + 1, COLUMNS, ROWS, lines[0]);
}

void dialogue_new_line(void) {
    uint8_t x, y;
    column = 0;
    if (row + 1 != ROWS) {
        row++;
    } else {
        if (dialogue_unread == ROWS) turn_page(); // never scroll away unread text
        for (y = 0; y != ROWS - 1; y++)
            for (x = 0; x != COLUMNS; x++) lines[y][x] = lines[y + 1][x];
        clear_line(ROWS - 1);
        dialogue_draw_lines();
    }
    dialogue_unread++;
}

void dialogue_put(uint8_t character) {
    static uint8_t loud; // every second letter is
    if (column == COLUMNS) return;
    lines[row][column] = character;
    set_win_tile_xy(++column, dialogue_top + row + 1, character);
    if (joypad() & J_B) return; // hold B to skip ahead
    if (character != CHAR_SPACE && (loud ^= 1)) sound_play(SOUND_LETTER);
    vsync();
    vsync();
}

// For names never chosen, as in tests.
static const uint8_t stand_in[] = {CHAR('N'), CHAR('a'), CHAR('m'), CHAR('e'), 0};

void dialogue_name(uint8_t character, uint8_t *to) {
    const uint8_t *name = state.characters[(uint8_t)(character - 1)].name;
    if (!*name) name = stand_in;
    while (*name) *to++ = *name++;
}

static void put_name(uint16_t insert) {
    uint8_t name[NAME_LENGTH + 1] = {0}, i;
    const uint8_t *answer = insert == INSERT_FOOD ? state.food
        : insert == INSERT_PLAYER ? state.player : name;
    uint8_t character = insert == INSERT_USER ? script_user
        : insert == INSERT_TARGET ? script_target
        : insert == INSERT_LEADER ? state.party[0]
        : (uint8_t)((insert - INSERT_FIRST_NAME) >> 6) + 1;
    if (*answer) {
        while (*answer) dialogue_put(*answer++);
        return;
    }
    if (character > CHARACTERS) character = 1;
    dialogue_name(character, name);
    for (i = 0; name[i]; i++) dialogue_put(name[i]);
}

static void put_number(uint32_t value) {
    uint8_t digits[10], n = 0;
    do {
        digits[n++] = CHAR_ZERO + (uint8_t)(value % 10);
        value /= 10;
    } while (value);
    while (n) dialogue_put(digits[--n]);
}

static void draw_cash(void) { // on the top box only
    uint8_t x = COLUMNS;
    uint16_t value = state.cash;
    fill_win_rect(COLUMNS - 6, 0, 7, 1, BORDER_TOP);
    do {
        set_win_tile_xy(x--, 0, CHAR_ZERO + (uint8_t)(value % 10));
        value /= 10;
    } while (value);
    set_win_tile_xy(x, 0, CHAR_DOLLAR);
}

static void draw_frame(uint8_t y, uint8_t rows) {
    uint8_t bottom = y + rows + 1;
    VBK_REG = VBK_ATTRIBUTES;
    fill_win_rect(0, y, COLUMNS + 2, rows + 2, DIALOGUE_PALETTE);
    VBK_REG = VBK_TILES;
    fill_win_rect(1, y, COLUMNS, 1, BORDER_TOP);
    fill_win_rect(1, bottom, COLUMNS, 1, BORDER_BOTTOM);
    fill_win_rect(0, y + 1, 1, rows, BORDER_LEFT);
    fill_win_rect(COLUMNS + 1, y + 1, 1, rows, BORDER_RIGHT);
    set_win_tile_xy(0, y, BORDER_TOP_LEFT);
    set_win_tile_xy(COLUMNS + 1, y, BORDER_TOP_RIGHT);
    set_win_tile_xy(0, bottom, BORDER_BOTTOM_LEFT);
    set_win_tile_xy(COLUMNS + 1, bottom, BORDER_BOTTOM_RIGHT);
    if (cash_shown && !y) draw_cash();
}

// Shows this many of the window layer's rows, at the bottom of the screen.
static void raise_window(uint8_t rows) {
    uint8_t line = (SCREEN_HEIGHT - rows) << 3;
    actors_redraw();
    actors_hide_below(line);
    vsync(); // sprite changes and window appear together
    move_win(DEVICE_WINDOW_PX_OFFSET_X, line);
}

void dialogue_colours(void) {
    set_bkg_palette(DIALOGUE_PALETTE, 1, palette);
}

void dialogue_init(void) {
    asset_t font;
    dialogue_colours();
    if (pack_find(ASSET_CHR, FONT_CHR, &font)) {
        pack_map(&font);
        set_bkg_data(128, 128, font.data + 0x800);
    }
}

static void open(void) {
    uint8_t i;
    dialogue_top = cash_shown = 0;
    for (i = 0; i != ROWS; i++) clear_line(i);
    draw_frame(0, ROWS);
    dialogue_draw_lines();
    raise_window(HEIGHT);
    SHOW_WIN;
    column = row = 0;
    dialogue_unread = is_open = 1;
    is_read = 1;
}

void dialogue_show_cash(void) {
    if (!is_open) open();
    cash_shown = 1;
    draw_cash();
}

void dialogue_open_menu(uint8_t rows) {
    if (!is_open) open();
    menu_rows = rows;
    dialogue_top = rows + 2; // redraw the window further down first, out of sight
    draw_frame(dialogue_top, ROWS);
    dialogue_draw_lines();
    raise_window(dialogue_top + HEIGHT);
    draw_frame(0, rows);
    dialogue_draw_menu();
    dialogue_unread = 0;
    is_read = 1;
}

void dialogue_clear(void) {
    uint8_t i;
    for (i = 0; i != ROWS; i++) clear_line(i);
    draw_frame(dialogue_top, ROWS);
    dialogue_draw_lines();
    column = row = 0;
    dialogue_unread = 1;
}

void dialogue_open_battle(uint8_t rows) {
    menu_rows = rows;
    dialogue_top = rows + 1; // the boxes share a border
    cash_shown = 0;
    is_open = is_read = 1;
    draw_frame(0, rows);
    dialogue_clear();
    move_win(DEVICE_WINDOW_PX_OFFSET_X, (SCREEN_HEIGHT - 1 - rows - HEIGHT) << 3);
    SHOW_WIN;
}

void dialogue_draw_menu(void) {
    set_win_tiles(1, 1, COLUMNS, menu_rows, menu_text[0]);
}

void dialogue_open_page(void) {
    HIDE_WIN;
    draw_frame(0, SCREEN_HEIGHT - 2);
    raise_window(SCREEN_HEIGHT);
    SHOW_WIN;
}

void dialogue_close_menu(void) {
    dialogue_top = 0;
    draw_frame(0, ROWS);
    dialogue_draw_lines();
    raise_window(HEIGHT);
    dialogue_unread = 0;
    is_read = 1;
}

static void print(uint16_t message) {
    asset_t index, script;
    const uint8_t *text;
    uint8_t chunk, i;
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
            case CODE_LINE: dialogue_new_line(); break;
            case CODE_PAUSE: turn_page(); dialogue_unread = 1; break;
            case CODE_STRING:
                insert = text[1] | ((uint16_t)text[2] << 8);
                text += 2;
                if (insert == INSERT_ITEM || insert == INSERT_USED_ITEM)
                    for (i = 0; script_item_name[i]; i++) dialogue_put(script_item_name[i]);
                else
                    put_name(insert);
                break;
            case CODE_NUMBER:
                insert = text[1] | ((uint16_t)text[2] << 8);
                text += 4;
                put_number(insert == INSERT_NUMBER ? script_number
                           : insert == INSERT_ACCOUNT ? state.account
                           : insert == INSERT_EARNED ? state.earned : 0);
                break;
            default: dialogue_put(*text);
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
    if (wait && !is_read) turn_page();
    if (column) dialogue_new_line();
}

void dialogue_show(uint16_t message) {
    KEEP_BANK;
    begin(1);
    is_read = 0;
    print(message);
    RESTORE_BANK;
}

void dialogue_continue(uint16_t message) {
    KEEP_BANK;
    begin(0);
    print(message);
    RESTORE_BANK;
}

uint8_t dialogue_choose(uint16_t options) {
    uint8_t keys, previous, second = 0;
    KEEP_BANK;
    begin(0);
    print(options);
    RESTORE_BANK;
    previous = 0xFF;
    while (1) {
        set_win_tile_xy(1, dialogue_top + row + 1, second ? CHAR_SPACE : CHAR_CURSOR);
        set_win_tile_xy(1 + SECOND_OPTION, dialogue_top + row + 1, second ? CHAR_CURSOR : CHAR_SPACE);
        vsync();
        keys = joypad();
        previous = keys & ~previous; // newly pressed
        if (previous & (second ? J_LEFT : J_RIGHT)) {
            second ^= 1;
            sound_play(SOUND_MOVE);
        }
        if (previous & KEYS) break;
        previous = keys;
    }
    sound_play(SOUND_PRESS);
    lines[row][second ? SECOND_OPTION : 0] = CHAR_CURSOR;
    dialogue_release();
    dialogue_unread = 0;
    is_read = 1;
    return previous & J_B ? 2 : second;
}

uint8_t dialogue_is_open(void) {
    return is_open;
}

void dialogue_close(void) {
    if (!is_open) return;
    if (!is_read) dialogue_wait();
    dialogue_release();
    HIDE_WIN;
    is_open = 0;
}
