#pragma bank 6
// The source game's screens and their data are described in docs/title-format.md.
#include "title.h"

#include <gb/cgb.h>
#include <stddef.h>
#include <string.h>

#include "actors.h"
#include "music.h"
#include "pack.h"
#include "picture.h"
#include "screens.h"
#include "state.h"

#define WIDTH DEVICE_SCREEN_WIDTH
#define HEIGHT DEVICE_SCREEN_HEIGHT
#define KEYS (J_A | J_B | J_START)

#define SPACE CHAR_SPACE
#define QUESTION_MARK 0xA2 // stands for a letter still missing
#define QUESTION "\x22" // the same for label()
#define BULLET 0xC0
#define COMMA 0xAC
#define FULL_STOP 0xAE

#define SONG_NONE 0x3F

// ASSET_NAMES, from earthling/title.py
#define QUESTIONS 5 // the last one is about food
#define LETTER_ROWS 4
#define LETTER_COLUMNS 15
#define LINE 16 // zero-padded characters
typedef struct {
    uint8_t question[QUESTIONS][2][LINE];
    uint8_t refusal[2][LINE];
    uint8_t food[LINE], correct[LINE];
    uint8_t letters[LETTER_ROWS][LETTER_COLUMNS];
    uint8_t portraits[QUESTIONS - 1][4][4]; // sprites: x, y, tile, attributes
    // Offsets of texts, ended by a zero
    uint16_t reason;
    uint16_t taboo; // names, each ended by TABOO_END
    uint16_t prologue;
} names_t;
#define FIELD(name) offsetof(names_t, name)

#define CODE_LINE 1
#define CODE_SCENE 2 // new page, and the music ends
#define CODE_PAGE 3
#define TABOO_END 1

#define TILE_UNDERLINE 1

#define NAME_MARK 4 // sprites; the first four are the portrait
#define KEY_MARK 5

#define GLOBE_SIZE 4 // tiles
#define GLOBE_TILES (GLOBE_SIZE * GLOBE_SIZE)
#define GLOBE_SPEED 10

static asset_t names;
static uint8_t held, repeat;
static uint8_t question;
static uint8_t letters[LETTER_ROWS][LETTER_COLUMNS];
static uint8_t entry[PLAYER_LENGTH + 1];

// Waits a frame. Returns the newly pressed keys; held directions repeat.
static uint8_t pressed(void) {
    uint8_t keys, fresh;
    vsync();
    keys = joypad();
    fresh = keys & ~held;
    held = keys;
    if (fresh) {
        repeat = 20;
    } else if (!--repeat) {
        repeat = 5;
        fresh = keys & (J_UP | J_DOWN | J_LEFT | J_RIGHT);
    }
    return fresh;
}

static uint8_t wait(uint16_t frames) { // or until a button is pressed
    while (frames--)
        if (pressed() & KEYS) return 1;
    return 0;
}

static void read(uint16_t at, void *to, uint8_t length) {
    pack_read(ASSET_NAMES, 0, at, to, length);
}

static void hide_sprites(void) {
    uint8_t i;
    for (i = 0; i != 40; i++) move_sprite(i, 0, 0);
}

// These draw on the window layer. Attributes are the same everywhere.

static void clear(void) {
    hide_sprites();
    VBK_REG = VBK_ATTRIBUTES;
    fill_win_rect(0, 0, WIDTH, HEIGHT, DIALOGUE_PALETTE);
    VBK_REG = VBK_TILES;
    fill_win_rect(0, 0, WIDTH, HEIGHT, SPACE);
}

static void open_window(void) {
    clear();
    move_win(DEVICE_WINDOW_PX_OFFSET_X, 0);
    SHOW_WIN;
}

static void box(uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
    uint8_t right = x + width - 1, bottom = y + height - 1;
    fill_win_rect(x + 1, y, width - 2, 1, 0xDC);
    fill_win_rect(x + 1, bottom, width - 2, 1, 0xFC);
    fill_win_rect(x, y + 1, 1, height - 2, 0xDE);
    fill_win_rect(right, y + 1, 1, height - 2, 0xDF);
    fill_win_rect(x + 1, y + 1, width - 2, height - 2, SPACE);
    set_win_tile_xy(x, y, 0xDB);
    set_win_tile_xy(right, y, 0xDD);
    set_win_tile_xy(x, bottom, 0xFB);
    set_win_tile_xy(right, bottom, 0xFD);
}

static void write(uint8_t x, uint8_t y, const uint8_t *text) {
    for (; *text; text++) set_win_tile_xy(x++, y, *text);
}

static void label(uint8_t x, uint8_t y, const char *text) {
    for (; *text; text++) set_win_tile_xy(x++, y, *text | 0x80);
}

static void write_line(uint16_t at, uint8_t x, uint8_t y) {
    uint8_t text[LINE + 1];
    read(at, text, LINE);
    text[LINE] = 0;
    write(x, y, text);
}

static void load_sprites(void) {
    uint8_t buffer[128], i = 0;
    pack_read(ASSET_PLAYER, 0, 0, buffer, 4 * 8);
    set_sprite_palette(0, 4, (const palette_color_t *)buffer);
    do {
        pack_read(ASSET_PLAYER, 0, PLAYER_TILES + ((uint16_t)i << 4), buffer, sizeof(buffer));
        set_sprite_data(i, sizeof(buffer) >> 4, buffer);
        i += sizeof(buffer) >> 4;
    } while (i != 128);
}

static void draw_portrait(uint8_t character, uint8_t x, uint8_t y, uint8_t first) {
    uint8_t sprite[4], i;
    for (i = 0; i != 4; i++) {
        read(FIELD(portraits) + (((uint16_t)character << 2 | i) << 2), sprite, 4);
        set_sprite_tile(first + i, sprite[2]);
        set_sprite_prop(first + i, sprite[3]);
        move_sprite(first + i, x + sprite[0] + DEVICE_SPRITE_PX_OFFSET_X,
                    y + sprite[1] + DEVICE_SPRITE_PX_OFFSET_Y);
    }
}

// Underlines a character in the window.
static void mark(uint8_t sprite, uint8_t x, uint8_t y) {
    set_sprite_tile(sprite, TILE_UNDERLINE);
    set_sprite_prop(sprite, 0);
    move_sprite(sprite, (x << 3) + DEVICE_SPRITE_PX_OFFSET_X,
                (y << 3) + WY_REG + DEVICE_SPRITE_PX_OFFSET_Y);
}

// Keyboards: rows of letters, a row with two commands, and one more if there is
// a previous question.
#define FIRST_LETTER 3
#define BACK 4
#define END 12
#define PREVIOUS 6
#define LAST_COLUMN (LETTER_COLUMNS - 1)
// The columns that the cursor has on the commands, as in the source game. From the
// letters it goes to the nearer one.
#define BACK_COLUMN 2
#define END_COLUMN 9
#define PREVIOUS_COLUMN 3

static void draw_keys(uint8_t y, uint8_t rows, uint8_t previous) {
    uint8_t i;
    for (i = 0; i != rows; i++, y += 2)
        set_win_tiles(FIRST_LETTER, y, LETTER_COLUMNS, 1, letters[i]);
    set_win_tile_xy(BACK, y, BULLET);
    label(BACK + 1, y, "Back");
    set_win_tile_xy(END, y, BULLET);
    label(END + 1, y, "End");
    if (!previous) return;
    set_win_tile_xy(PREVIOUS, ++y, BULLET);
    label(PREVIOUS + 1, y, "Previous");
}

// Whether the entry is a name that somebody else in the game has. Entries are
// padded with question marks, and so are the short names in the list.
static uint8_t is_taboo(void) {
    uint16_t at;
    uint8_t character, same = 0;
    read(FIELD(taboo), &at, sizeof(at));
    while ((character = pack_byte(&names, at++))) {
        if (character == TABOO_END) return 1;
        if (character == entry[same]) {
            same++;
            continue;
        }
        while (pack_byte(&names, at++) != TABOO_END) {}
        same = 0;
    }
    return 0;
}

enum { ANSWERED, REFUSED, GO_BACK };

// Lets the player type an answer in row y, with the keyboard two rows below.
static uint8_t type(uint8_t *to, uint8_t length, uint8_t y, uint8_t rows, uint8_t previous) {
    uint8_t left = (WIDTH - length) >> 1, at, column = 0, row = 0, x, keys, before;
    memset(entry, QUESTION_MARK, sizeof(entry));
    for (at = 0; to[at]; at++) entry[at] = to[at];
    if (at == length) at--;
    held = 0xFF;
    while (1) {
        set_win_tiles(left, y, length, 1, entry);
        mark(NAME_MARK, left + at, y);
        x = row < rows ? FIRST_LETTER + column
            : row != rows ? PREVIOUS : column == BACK_COLUMN ? BACK : END;
        mark(KEY_MARK, x, y + 2 + (row > rows ? rows + rows + 1 : row + row));
        keys = pressed();
        before = row << 4 | column;
        if (((keys & J_UP) && row) || ((keys & J_DOWN) && row != rows + previous)) {
            row += keys & J_UP ? -1 : 1;
            if (row == rows)
                column = column < (BACK_COLUMN + END_COLUMN + 1) / 2 ? BACK_COLUMN : END_COLUMN;
            if (row > rows) column = PREVIOUS_COLUMN;
        }
        if (row < rows) {
            if ((keys & J_LEFT) && column) column--;
            if ((keys & J_RIGHT) && column != LAST_COLUMN) column++;
        } else if (row == rows) {
            if (keys & J_LEFT) column = BACK_COLUMN;
            if (keys & J_RIGHT) column = END_COLUMN;
        }
        if (before != (row << 4 | column)) sound_play(SOUND_MOVE);
        if (keys & KEYS) sound_play(SOUND_PRESS);
        if (keys & J_A) {
            if (row < rows) {
                entry[at] = letters[row][column];
                if (at + 1 != length) at++;
            } else if (row != rows) {
                return GO_BACK;
            } else {
                keys = column == BACK_COLUMN ? J_B : J_START;
            }
        }
        if (keys & J_B) {
            if (entry[at] == QUESTION_MARK && at) at--;
            entry[at] = QUESTION_MARK;
        }
        if (keys & J_START) {
            for (at = length; at; at--) {
                x = entry[at - 1];
                if (x != QUESTION_MARK && x != SPACE) break;
                entry[at - 1] = QUESTION_MARK;
            }
            if (at) {
                memset(to, 0, length + 1);
                memcpy(to, entry, at);
                return previous && is_taboo() ? REFUSED : ANSWERED;
            }
            column = row = 0;
        }
    }
}

// Prints from an offset to the end of a page. Returns the offset of the code that
// ends it. With a delay, letters appear one by one unless A or B is held, and START
// ends it early.
static uint16_t print(uint16_t at, uint8_t x, uint8_t y, uint8_t delayed) {
    uint8_t left = x, character, i;
    while (1) {
        character = pack_byte(&names, at);
        if (!character || character == CODE_PAGE || character == CODE_SCENE) return at;
        at++;
        if (character == CODE_LINE) {
            x = left;
            y++;
            continue;
        }
        set_win_tile_xy(x++, y, character);
        if (!delayed) continue;
        i = character == COMMA || character == FULL_STOP ? 40 : 5;
        for (; i && !(joypad() & KEYS); i--) vsync();
        if (joypad() & J_START) return at;
    }
}

static uint8_t *answer(void) {
    return question == QUESTIONS - 1 ? state.food : state.characters[question].name;
}

static void draw_question(void) {
    uint8_t i;
    clear();
    box(0, 3, WIDTH, HEIGHT - 3);
    box(2, 0, WIDTH - 3, 4);
    for (i = 0; i != 2; i++)
        write_line(FIELD(question) + ((uint16_t)question << 5) + (i << 4), 4, 1 + i);
    if (question != QUESTIONS - 1) draw_portrait(question, 11, 8, 0);
    draw_keys(7, LETTER_ROWS, 1);
}

static void wait_for_button(void) {
    held = 0xFF;
    while (!(pressed() & KEYS)) {}
}

static void refuse(void) {
    uint16_t reason;
    uint8_t i;
    for (i = 0; i != 14; i++) { // 15 with the button itself
        wait(2);
        sound_play(SOUND_PRESS);
    }
    fill_win_rect(3, 1, WIDTH - 5, 2, SPACE);
    for (i = 0; i != 2; i++) write_line(FIELD(refusal) + (i << 4), 4, 1 + i);
    fill_win_rect(1, 7, WIDTH - 2, HEIGHT - 8, SPACE);
    move_sprite(NAME_MARK, 0, 0);
    move_sprite(KEY_MARK, 0, 0);
    read(FIELD(reason), &reason, sizeof(reason));
    // A name that starts with a space needs no reason.
    if (entry[0] != SPACE) print(reason, 3, 8, 0);
    wait_for_button();
}

static uint8_t confirm(void) {
    uint8_t i, no = 0, keys;
    clear();
    for (i = 0; i != QUESTIONS - 1; i++) {
        draw_portrait(i, 40, 4 + (i << 4), i << 2);
        write(9, 1 + (i << 1), state.characters[i].name);
    }
    write_line(FIELD(food), 3, 10);
    write(5, 11, state.food);
    box(2, 13, 16, 4);
    write_line(FIELD(correct), 4, 14);
    label(6, 15, "Yes");
    label(12, 15, "No");
    held = 0xFF;
    do {
        set_win_tile_xy(5, 15, no ? SPACE : CHAR_CURSOR);
        set_win_tile_xy(11, 15, no ? CHAR_CURSOR : SPACE);
        keys = pressed();
        if (keys & J_LEFT) no = 0;
        if (keys & J_RIGHT) no = 1;
    } while (!(keys & KEYS));
    return !no && !(keys & J_B);
}

// Returns 0 if the player goes back from the first question.
static uint8_t choose_names(void) {
    uint8_t what;
    load_sprites();
    open_window();
    SPRITES_8x8;
    SHOW_SPRITES;
    question = 0;
    while (1) {
        draw_question();
        what = type(answer(), question == QUESTIONS - 1 ? FOOD_LENGTH : NAME_LENGTH, 5,
                    LETTER_ROWS, 1);
        if (what == REFUSED) {
            refuse();
        } else if (what == GO_BACK) {
            if (!question) return 0;
            question--;
        } else if (++question == QUESTIONS) {
            if (confirm()) return 1;
            question = 0;
        }
    }
}

static void tell_prologue(void) {
    uint16_t at;
    uint8_t code;
    read(FIELD(prologue), &at, sizeof(at));
    do {
        clear();
        while (joypad()) vsync();
        at = print(at, 1, 1, 1);
        if (joypad() & J_START) break;
        wait_for_button();
        if (held & J_START) break;
        code = pack_byte(&names, at++);
        if (code == CODE_SCENE) music_play(SONG_NONE);
    } while (code);
    clear();
    music_play(SONG_NONE);
}

static void spin_globe(const picture_t *picture, uint8_t frame) {
    uint8_t i;
    for (i = 0; i != GLOBE_TILES; i++) {
        set_sprite_tile(i, picture->first + (frame << 4) + i);
        set_sprite_prop(i, PICTURE_SPRITE_PALETTE | S_BANK);
        move_sprite(i, ((picture->sprite_x + (i & 3)) << 3) + DEVICE_SPRITE_PX_OFFSET_X,
                    ((picture->sprite_y + (i >> 2)) << 3) + DEVICE_SPRITE_PX_OFFSET_Y);
    }
}

// Returns 0 if there is no title.
static uint8_t show_title(void) {
    static picture_t picture;
    uint8_t i, frame = 0, frames;
    asset_t asset;
    if (!pack_find(ASSET_PICTURE, PICTURE_TITLE, &asset)) return 0;
    held = 0xFF;
    for (i = PICTURE_PRODUCER; i != PICTURE_TITLE; i++) {
        if (!picture_show(i, &picture)) continue;
        music_play(picture.song);
        wait(320);
        picture_hide();
        wait(40);
    }
    picture_show(PICTURE_TITLE, &picture);
    frames = (picture.tiles - picture.first) >> 4;
    SPRITES_8x8;
    SHOW_SPRITES;
    held = 0xFF;
    do {
        spin_globe(&picture, frame);
        if (++frame == frames) frame = 0;
    } while (!wait(GLOBE_SPEED));
    picture_hide();
    return 1;
}

// The saved games, one box each. A used one offers CONTINUE, COPY and ERASE, an
// empty one only a new game, which counts as CONTINUE. QUICK is for a slot that has a
// quick save as well; if it has nothing else, CONTINUE takes that.
enum { CONTINUE, QUICK, COPY, ERASE };
#define SAVED 1
#define SAVED_QUICK 2
#define SLOT_HEIGHT 4
#define SLOT_ROW(slot) ((uint8_t)((slot) * SLOT_HEIGHT))
#define QUESTION_ROW (SLOTS * SLOT_HEIGHT + 1)
#define NONE 0xFF

static uint8_t used[SLOTS];

// Overwrites the state with that of the last used slot.
static void draw_slots(void) {
    uint8_t slot, y, level;
    clear();
    for (slot = 0; slot != SLOTS; slot++) {
        y = SLOT_ROW(slot);
        box(0, y, WIDTH, SLOT_HEIGHT);
        used[slot] = state_load_quick(slot) ? SAVED_QUICK : 0;
        if (state_load(slot)) used[slot] |= SAVED;
        if (used[slot]) {
            level = state.characters[0].level;
            write(2, y, state.characters[0].name);
            label(12, y, "Lvl");
            if (level > 9) set_win_tile_xy(16, y, CHAR_ZERO + level / 10);
            set_win_tile_xy(17, y, CHAR_ZERO + level % 10);
            label(2, y + 1, "Continue");
            if (used[slot] == (SAVED | SAVED_QUICK)) label(12, y + 1, "Quick");
            label(2, y + 2, "Copy");
            label(9, y + 2, "Erase");
        } else {
            label(2, y, "Game");
            set_win_tile_xy(7, y, CHAR_ZERO + 1 + slot);
            label(2, y + 1, "Start up");
        }
    }
}

static void point(uint8_t slot, uint8_t option, uint8_t character) {
    set_win_tile_xy(option == ERASE ? 8 : option == QUICK ? 11 : 1,
                    SLOT_ROW(slot) + (option >= COPY ? 2 : 1), character);
}

// Returns the slot that the player picks for a copy of this one, or NONE.
static uint8_t pick_other(uint8_t from) {
    uint8_t slot = from == 0, i, keys;
    box(3, QUESTION_ROW, 14, 3);
    label(5, QUESTION_ROW + 1, "To which" QUESTION);
    while (1) {
        point(slot, CONTINUE, CHAR_CURSOR);
        keys = pressed();
        if (keys & KEYS) sound_play(SOUND_PRESS);
        if (keys & (J_A | J_START)) return slot;
        if (keys & J_B) return NONE;
        if (!(keys & (J_UP | J_DOWN))) continue;
        i = slot;
        do {
            i += keys & J_UP ? -1 : 1;
        } while (i == from);
        if (i >= SLOTS) continue;
        point(slot, CONTINUE, SPACE);
        slot = i;
        sound_play(SOUND_MOVE);
    }
}

static uint8_t agree(const char *question) {
    uint8_t yes = 0, keys;
    box(1, QUESTION_ROW, 18, 4);
    label(3, QUESTION_ROW + 1, question);
    label(5, QUESTION_ROW + 2, "Yes");
    label(12, QUESTION_ROW + 2, "No");
    while (1) {
        set_win_tile_xy(4, QUESTION_ROW + 2, yes ? CHAR_CURSOR : SPACE);
        set_win_tile_xy(11, QUESTION_ROW + 2, yes ? SPACE : CHAR_CURSOR);
        keys = pressed();
        if (keys & (yes ? J_RIGHT : J_LEFT)) {
            yes ^= 1;
            sound_play(SOUND_MOVE);
        }
        if (keys & KEYS) sound_play(SOUND_PRESS);
        if (keys & (J_A | J_START)) return yes;
        if (keys & J_B) return 0;
    }
}

// Sets state_slot. Returns whether it holds a game, which is then loaded.
static uint8_t choose_slot(void) {
    uint8_t slot = 0, option = CONTINUE, to, keys, before;
    HIDE_SPRITES;
    open_window();
    draw_slots();
    held = 0xFF;
    while (1) {
        point(slot, option, CHAR_CURSOR);
        keys = pressed();
        if (!keys) continue;
        if (keys & (J_A | J_START)) {
            sound_play(SOUND_PRESS);
            if (option < COPY) break;
            if (option == ERASE) {
                if (agree("Erase it" QUESTION)) state_erase(slot);
            } else {
                to = pick_other(slot);
                if (to != NONE && (!used[to] || agree("Replace it" QUESTION))) {
                    state_erase(to);
                    state_slot = to;
                    if (state_load(slot)) state_save();
                    if (state_load_quick(slot)) state_save_quick();
                }
            }
            option = CONTINUE;
            draw_slots();
            continue;
        }
        point(slot, option, SPACE);
        before = slot << 2 | option;
        if ((keys & J_LEFT) && option) option--;
        if ((keys & J_RIGHT) && used[slot] && option != ERASE) option++;
        if (option == QUICK && used[slot] != (SAVED | SAVED_QUICK))
            option = keys & J_LEFT ? CONTINUE : COPY;
        if (keys & J_DOWN) {
            if (used[slot] && option < COPY) {
                option = COPY;
            } else if (slot + 1 != SLOTS) {
                slot++;
                option = CONTINUE;
            }
        }
        if (keys & J_UP) {
            if (option >= COPY) {
                option = CONTINUE;
            } else if (slot) {
                slot--;
                option = used[slot] ? COPY : CONTINUE;
            }
        }
        if (before != (slot << 2 | option)) sound_play(SOUND_MOVE);
    }
    state_slot = slot;
    if (!used[slot]) return 0;
    return option == QUICK || used[slot] == SAVED_QUICK ? state_load_quick(slot) : state_load(slot);
}

static uint8_t is_anything_saved(void) {
    uint8_t slot;
    for (slot = 0; slot != SLOTS; slot++)
        if (state_load(slot) || state_load_quick(slot)) return 1;
    return 0;
}

void title_run(void) BANKED {
    uint8_t titled;
    pack_find(ASSET_NAMES, 0, &names);
    read(FIELD(letters), letters, sizeof(letters));
    titled = show_title();
    while (1) {
        if ((titled || is_anything_saved()) && choose_slot()) break;
        state_new();
        if (!titled) break;
        if (choose_names()) {
            tell_prologue();
            break;
        }
    }
    while (joypad()) vsync();
    screen_hide(0);
    HIDE_WIN;
    hide_sprites();
}

#define ROWS 8

void title_ask_player(void) BANKED {
    pack_find(ASSET_NAMES, 0, &names);
    read(FIELD(letters), letters, sizeof(letters));
    memset(menu_text, SPACE, sizeof(menu_text));
    dialogue_open_menu(ROWS);
    draw_keys(4, 2, 0); // capitals only, as in the source game
    memset(state.player, 0, sizeof(state.player));
    type(state.player, PLAYER_LENGTH, 2, 2, 0);
    move_sprite(NAME_MARK, 0, 0);
    move_sprite(KEY_MARK, 0, 0);
    while (joypad()) vsync();
}
