#pragma bank 10
// What the player tells the party to do in a battle.
#include <string.h>

#include "battle.h"
#include "music.h"
#include "screens.h"

#define WIDTH DIALOGUE_COLUMNS
#define ROWS DIALOGUE_ROWS
#define KEYS (J_A | J_B)
#define MOVES (J_UP | J_DOWN | J_LEFT | J_RIGHT)
#define SECOND_COLUMN 9
#define BORDER_LEFT 0xDE
#define PSI_COUNT 64
#define CANCEL 0xFF

#define FLAG_USERS 0x3F // of items
#define SONG_FLAG 0xE0 // event flag: the party knows the song
#define MESSAGE_CANNOT_USE 0x65

enum { FIGHT, AUTO, PSI, GUARD, GOODS, RUN, CHECK, SING, COMMANDS };
static const char *const names[] = {
    "Fight", "Auto", "PSI", "Guard", "Goods", "Run", "Check", "Sing"};

static uint8_t previous;
static uint8_t list[PSI_COUNT]; // item numbers

static uint8_t pressed(void) {
    uint8_t keys, fresh;
    vsync();
    keys = joypad();
    fresh = keys & ~previous;
    previous = keys;
    return fresh;
}

static void write(uint8_t *to, const char *text) {
    while (*text) *to++ = *text++ | 0x80;
}

static void begin(void) {
    memset(dialogue_lines, CHAR_SPACE, ROWS * WIDTH);
    previous = 0xFF;
}

static void show_title(void) {
    uint8_t name[NAME_LENGTH + 1], i;
    battle_name(battle.actor, name);
    for (i = 0; name[i]; i++) set_win_tile_xy(2 + i, dialogue_top, name[i]);
}

static uint8_t is_candidate(uint8_t slot, uint8_t kind) {
    return fighters[slot].present
        && (kind == TARGET_OTHER ? slot >= FIRST_ENEMY
                                 : slot < FIRST_ENEMY && !ACTS_ALONE(fighters + slot));
}

// The row of a member in the upper box
static uint8_t row_of(uint8_t slot) {
    uint8_t i, row = 1;
    for (i = 0; i != slot; i++)
        if (is_candidate(i, TARGET_OWN)) row++;
    return row;
}

static uint8_t pick_target(uint8_t kind) {
    uint8_t slot = kind == TARGET_OTHER ? FIRST_ENEMY : 0, keys, step, i, name[WIDTH];
    while (!is_candidate(slot, kind)) slot++;
    begin();
    write(dialogue_lines[0], "Who\x22"); // the font's question mark
    while (1) {
        battle_name(slot, name);
        memset(dialogue_lines[1], CHAR_SPACE, WIDTH);
        dialogue_lines[1][0] = CHAR_CURSOR;
        for (i = 0; name[i]; i++) dialogue_lines[1][i + 1] = name[i];
        dialogue_draw_lines();
        battle_point(slot);
        if (slot < FIRST_ENEMY) set_win_tile_xy(0, row_of(slot), CHAR_CURSOR);
        do keys = pressed(); while (!(keys & (MOVES | KEYS)));
        if (slot < FIRST_ENEMY) set_win_tile_xy(0, row_of(slot), BORDER_LEFT);
        if (keys & KEYS) break;
        step = keys & (J_RIGHT | J_DOWN) ? 1 : FIGHTERS - 1;
        i = slot;
        do slot = (slot + step) & (FIGHTERS - 1); while (!is_candidate(slot, kind));
        if (slot != i) sound_play(SOUND_MOVE);
    }
    sound_play(SOUND_PRESS);
    battle_point(NOBODY);
    battle.target = slot;
    return !(keys & J_B);
}

// Decides on an action, after asking for its target if it needs one.
static uint8_t take(uint8_t action) {
    uint8_t kind = battle_target_kind(action);
    fighter_t *who = fighters + battle.actor;
    if (kind != TARGET_NONE && !pick_target(kind)) return 0;
    who->action = action;
    who->target = battle.target;
    return 1;
}

static void load(uint8_t item, item_t *to) {
    pack_read(ASSET_ITEMS, 0, (uint16_t)item * sizeof(item_t), to, sizeof(item_t));
}

// Lets the player pick from the list. Returns an index or CANCEL.
static uint8_t pick(uint8_t count) {
    uint8_t first = 0, at = 0, i, j, keys;
    item_t data;
    while (1) {
        begin();
        for (i = 0; i != ROWS && first + i < count; i++) {
            load(list[first + i], &data);
            for (j = 0; data.name[j]; j++) dialogue_lines[i][1 + j] = data.name[j];
            if (list[first + i] >= ITEM_PSI)
                battle_write_number(dialogue_lines[i] + WIDTH - 1, data.price >> 8);
        }
        dialogue_lines[at - first][0] = CHAR_CURSOR;
        dialogue_draw_lines();
        do keys = pressed(); while (!(keys & (KEYS | J_UP | J_DOWN)));
        if (keys & KEYS) sound_play(SOUND_PRESS);
        if (keys & J_B) return CANCEL;
        if (keys & J_A) return at;
        i = at;
        if ((keys & J_DOWN) && at + 1 != count) at++;
        if ((keys & J_UP) && at) at--;
        if (at != i) sound_play(SOUND_MOVE);
        if (at < first) first = at;
        if (at == first + ROWS) first++;
    }
}

static uint8_t choose_psi(void) {
    uint8_t i, count = 0;
    const uint8_t *known = MEMBER(battle.actor)->psi;
    item_t data;
    for (i = 0; i != PSI_COUNT; i++) {
        if (!(known[i >> 3] & FLAG_BIT(i))) continue;
        load(ITEM_PSI + i, &data);
        if (data.battle_action) list[count++] = ITEM_PSI + i;
    }
    if (!count) return 0;
    while (1) {
        i = pick(count);
        if (i == CANCEL) return 0;
        load(list[i], &data);
        if (take(data.battle_action)) return 1;
    }
}

static uint8_t choose_goods(void) {
    uint8_t i, count;
    fighter_t *who = fighters + battle.actor;
    item_t data;
    const uint8_t *bag = MEMBER(battle.actor)->bag;
    for (count = 0; count != BAG && bag[count]; count++) {}
    if (!count) return 0;
    memcpy(list, bag, BAG);
    while (1) {
        i = pick(count);
        if (i == CANCEL) return 0;
        load(list[i], &data);
        USED_SLOT(who) = i;
        battle.item = list[i];
        if (!data.battle_action
            || !(data.flags & FLAG_USERS & (1 << (uint8_t)(CHARACTER_OF(who) - 1)))) {
            battle_clear();
            battle_say(MESSAGE_CANNOT_USE);
            show_title();
        } else if (take(data.battle_action)) {
            return 1;
        }
    }
}

static uint8_t is_offered(uint8_t command) {
    if (battle.kind == KIND_DUEL) return command == FIGHT;
    return command != SING || event_flag(SONG_FLAG);
}

uint8_t battle_choose(void) BANKED {
    uint8_t at = FIGHT, i, keys, done = 0;
    battle_clear();
    battle_status();
    show_title();
    while (!done) {
        begin();
        for (i = 0; i != COMMANDS; i++)
            if (is_offered(i))
                write(dialogue_lines[i >> 1] + (i & 1 ? SECOND_COLUMN : 0) + 1, names[i]);
        dialogue_draw_lines();
        do {
            i = at & 1 ? 1 + SECOND_COLUMN : 1;
            set_win_tile_xy(i, dialogue_top + 1 + (at >> 1), CHAR_CURSOR);
            keys = pressed();
            if (!(keys & MOVES)) continue;
            set_win_tile_xy(i, dialogue_top + 1 + (at >> 1), CHAR_SPACE);
            i = at;
            if (keys & (J_LEFT | J_RIGHT)) i ^= 1;
            if (keys & J_UP) i -= 2;
            if (keys & J_DOWN) i += 2;
            i &= COMMANDS - 1;
            if (is_offered(i) && at != i) {
                at = i;
                sound_play(SOUND_MOVE);
            }
        } while (!(keys & KEYS));
        sound_play(SOUND_PRESS);
        if (keys & J_B) break;
        done = 1;
        switch (at) {
            case FIGHT: done = take(ACTION_FIGHT); break;
            case AUTO: battle.automatic = 1; break;
            case PSI: done = choose_psi(); break;
            case GUARD: done = take(ACTION_GUARD); break;
            case GOODS: done = choose_goods(); break;
            case RUN: done = take(ACTION_RUN); break;
            case CHECK: done = take(ACTION_CHECK); break;
            case SING: done = take(ACTION_SING); break;
        }
    }
    while (joypad() & KEYS) vsync();
    battle_clear();
    return done;
}
