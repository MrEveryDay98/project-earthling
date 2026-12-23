#pragma bank 2
#include "menu.h"

#include <string.h>

#include "pack.h"
#include "screens.h"
#include "state.h"

#define ROWS DIALOGUE_ROWS
#define COLUMNS DIALOGUE_COLUMNS
#define KEYS (J_A | J_B)
#define DIGITS 4
#define DIGIT_COLUMN 2

static uint8_t previous;
static uint8_t open_rows; // of a box that stays open between menus, or 0

// Waits a frame, then returns the newly pressed keys.
uint8_t menu_pressed(void) {
    uint8_t keys, fresh;
    vsync();
    keys = joypad();
    fresh = keys & ~previous;
    previous = keys;
    return fresh;
}

void menu_keep_open(uint8_t rows) {
    open_rows = 0;
    if (rows) menu_open(rows);
    open_rows = rows;
}

void menu_open(uint8_t rows) {
    memset(menu_text, CHAR_SPACE, sizeof(menu_text));
    if (!open_rows || rows != open_rows) dialogue_open_menu(rows);
    if (open_rows) open_rows = rows;
    previous = 0xFF;
}

static void close_menu(void) {
    while (joypad() & KEYS) vsync();
    if (!open_rows) dialogue_close_menu();
}

void menu_write(uint8_t *to, const char *text) {
    while (*text) *to++ = *text++ | 0x80;
}

void menu_write_number(uint8_t *end, uint32_t value) {
    do {
        *end-- = CHAR_ZERO + (uint8_t)(value % 10);
        value /= 10;
    } while (value);
}

static void write_item(uint8_t *line, uint8_t item, uint8_t price) {
    item_t data;
    uint8_t i;
    pack_read(ASSET_ITEMS, 0, (uint16_t)item * sizeof(item_t), &data, sizeof(item_t));
    for (i = 0; data.name[i]; i++) line[1 + i] = data.name[i];
    if (price) menu_write_number(line + COLUMNS - 1, data.price);
}

uint8_t menu_items(const uint8_t *items, uint8_t count, uint8_t prices) BANKED {
    static uint8_t shown[STORAGE]; // indexes of the items that exist
    uint8_t total = 0, first = 0, at = 0, i, keys, redraw = 1;
    for (i = 0; i != count; i++)
        if (items[i] != NO_ITEM) shown[total++] = i;
    if (!total) return MENU_CANCEL;
    if (prices) dialogue_show_cash();
    menu_open(ROWS);
    while (1) {
        if (redraw) {
            memset(menu_text, CHAR_SPACE, sizeof(menu_text));
            for (i = 0; i != ROWS && first + i != total; i++)
                write_item(menu_text[i], items[shown[first + i]], prices);
            menu_text[at - first][0] = CHAR_CURSOR;
            dialogue_draw_menu();
            redraw = 0;
        }
        keys = menu_pressed();
        if (keys & KEYS) break;
        if ((keys & J_DOWN) && at + 1 != total) at++, redraw = 1;
        if ((keys & J_UP) && at) at--, redraw = 1;
        if (at < first) first = at;
        if (at == first + ROWS) first++;
    }
    close_menu();
    return keys & J_B ? MENU_CANCEL : shown[at];
}

uint8_t menu_party(void) BANKED {
    uint8_t at = 0, i, keys;
    menu_open(ROWS);
    while (1) {
        for (i = 0; i != PARTY && state.party[i]; i++) {
            dialogue_name(state.party[i], menu_text[i] + 1);
            menu_text[i][0] = i == at ? CHAR_CURSOR : CHAR_SPACE;
        }
        dialogue_draw_menu();
        keys = menu_pressed();
        if (keys & KEYS) break;
        if ((keys & J_DOWN) && at + 1 != i) at++;
        if ((keys & J_UP) && at) at--;
    }
    close_menu();
    return keys & J_B ? MENU_CANCEL : at;
}

uint8_t menu_number(uint16_t *value) BANKED {
    uint8_t digits[DIGITS] = {0, 0, 0, 0};
    uint8_t at = 0, i, keys;
    dialogue_show_cash();
    menu_open(ROWS);
    menu_text[1][DIGIT_COLUMN - 1] = CHAR_DOLLAR;
    while (1) {
        for (i = 0; i != DIGITS; i++) {
            menu_text[1][DIGIT_COLUMN + i] = CHAR_ZERO + digits[i];
            menu_text[2][DIGIT_COLUMN + i] = i == at ? CHAR_MARK : CHAR_SPACE;
        }
        dialogue_draw_menu();
        keys = menu_pressed();
        if (keys & KEYS) break;
        if ((keys & J_RIGHT) && at + 1 != DIGITS) at++;
        if ((keys & J_LEFT) && at) at--;
        if (keys & J_UP) digits[at] = digits[at] == 9 ? 0 : digits[at] + 1;
        if (keys & J_DOWN) digits[at] = digits[at] ? digits[at] - 1 : 9;
    }
    close_menu();
    if (keys & J_B) return 0;
    *value = 0;
    for (i = 0; i != DIGITS; i++) *value = *value * 10 + digits[i];
    return 1;
}

void menu_start(void) BANKED {
    uint8_t keys, fresh = 0;
    state_new();
    if (!state_load()) return;
    draw_text(5, 7, "CONTINUE");
    draw_text(5, 9, "NEW GAME");
    SHOW_BKG;
    DISPLAY_ON;
    previous = 0xFF;
    do {
        draw_text(3, 7, fresh ? " " : ">");
        draw_text(3, 9, fresh ? ">" : " ");
        keys = menu_pressed();
        if (keys & J_UP) fresh = 0;
        if (keys & J_DOWN) fresh = 1;
    } while (!(keys & (J_A | J_START)));
    while (joypad()) vsync();
    if (fresh) state_new();
    DISPLAY_OFF;
}
