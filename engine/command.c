#pragma bank 2
// The command menu: the party's goods, PSI and state. What each item and PSI
// does is described in docs/menu-format.md.
#include "command.h"

#include <string.h>

#include "actors.h"
#include "effects.h"
#include "map.h"
#include "menu.h"
#include "motion.h"
#include "music.h"
#include "pack.h"
#include "party.h"
#include "screens.h"
#include "script.h"
#include "state.h"

#define COLUMNS DIALOGUE_COLUMNS
#define PAGE_ROWS 16
#define KEYS (J_A | J_B)

#define FLAG_EAT 0x40
#define FLAG_KEEP 0x80
#define FLAG_USERS 0x3F // a bit for each character

#define ITEM_CRUMBS 3
#define ITEM_PSI 0xC0 // names and data of PSI follow the items
#define PSI_COUNT 64
#define ITEM_PLACES 0x80 // the eight to teleport to
#define PLACE_FLAGS 29 // the flag byte with those the player has been to

#define FLAG_FORCE 254 // event flags that stop some ways to travel
#define FLAG_NO_RETURN 224

#define MAX_STAT 255

// Values of item_t.action
enum {
    ACT_ON_OBJECT = 0x01,
    ACT_BREAD = 0x05,
    ACT_TOFU,
    ACT_ON_OBJECT_2,
    ACT_REPEL,
    ACT_DRINK_10 = 0x0A,
    ACT_EAT_20,
    ACT_EAT_30,
    ACT_EAT_60,
    ACT_DRINK_100,
    ACT_CREAM,
    ACT_HERB_BAG,
    ACT_ANTIDOTE,
    ACT_MOUTHWASH,
    ACT_PSI_STONE,
    ACT_RIBBON,
    ACT_CANDY,
    ACT_SPEED,
    ACT_WISDOM,
    ACT_STRENGTH,
    ACT_FORCE,
    ACT_FIGHT,
    ACT_DIARY,
    ACT_HOOK = 0x1E,
    ACT_CRUMBS,
    ACT_LAST_WEAPON,
    ACT_RULER,
    ACT_MAP,
    ACT_OCARINA,
    ACT_TELEPATHY = 0x25,
    ACT_TELEPORT,
    ACT_HEAL_30,
    ACT_HEAL_80,
    ACT_HEAL_ALL,
    ACT_SOFTEN,
    ACT_PURIFY = 0x2C,
    ACT_REVIVE
};

enum {
    MESSAGE_NO_PROBLEM = 903,
    MESSAGE_USED = 910,
    MESSAGE_CANNOT_USE,
    MESSAGE_CANNOT_DO,
    MESSAGE_EQUIPPED,
    MESSAGE_CANNOT_EQUIP,
    MESSAGE_DROPPED,
    MESSAGE_CANNOT_DROP,
    MESSAGE_HANDED,
    MESSAGE_CANNOT_HAND,
    MESSAGE_FULL,
    MESSAGE_NOTHING,
    MESSAGE_ALONE = 987,
    MESSAGE_LOOK = 1000, // + item
    MESSAGE_DID_NOTHING = 1701,
    MESSAGE_GAVE,
    MESSAGE_PUT_IN,
    MESSAGE_PULLED,
    MESSAGE_LEADER_DROPPED,
    MESSAGE_LEADER_MOVED,
    MESSAGE_ATE = 1711,
    MESSAGE_DRANK,
    MESSAGE_RECOVERED,
    MESSAGE_INCREASED,
    MESSAGE_HP,
    MESSAGE_PP,
    MESSAGE_STAT, // the five from fight on
    MESSAGE_HERB = 1722,
    MESSAGE_TRAIL,
    MESSAGE_TRAIL_EXISTS,
    MESSAGE_RETURNED,
    MESSAGE_RIBBON,
    MESSAGE_LAST_WEAPON,
    MESSAGE_RULER,
    MESSAGE_BAG_GONE,
    MESSAGE_CURED = 1731,
    MESSAGE_COLD_GONE,
    MESSAGE_STONE,
    MESSAGE_STONE_SPENT,
    MESSAGE_TRIED,
    MESSAGE_NO_PP,
    MESSAGE_REVIVED,
    MESSAGE_DIARY,
    MESSAGE_SOFTENED,
    MESSAGE_OCARINA,
    MESSAGE_HEARD_IT,
    MESSAGE_NO_MAP = 1742,
    MESSAGE_MAP,
    MESSAGE_FORCE
};

static uint8_t user, target; // indexes in the party
static uint8_t slot;         // in the user's bag
static uint8_t number;       // the item, or PSI from ITEM_PSI on
static item_t data;          // about it
static uint8_t eating;
static uint8_t destination; // the place to teleport to
static uint8_t resume; // the row where the next menu's cursor starts

static const uint8_t cursor_up[] = {CHAR_SPACE, CHAR_CURSOR};

static void load(uint8_t item) {
    number = item;
    pack_read(ASSET_ITEMS, 0, (uint16_t)item * sizeof(item_t), &data, sizeof(item_t));
}

static void write_name(uint8_t *to, uint8_t item) {
    uint8_t i;
    load(item);
    for (i = 0; data.name[i]; i++) to[i] = data.name[i];
}

// \x22 is the font's question mark.
static void title(uint8_t x, uint8_t y, const char *text) {
    for (; *text; text++) set_win_tile_xy(x++, y, *text | 0x80);
}

static uint8_t able(uint8_t index) {
    return !(MEMBER(index)->condition & CONDITION_UNABLE);
}

// The party's HP and PP in the lower box.
static void write_status(void) {
    uint8_t i;
    const character_t *who;
    memset(dialogue_lines, CHAR_SPACE, sizeof(dialogue_lines));
    for (i = 0; i != PARTY && state.party[i]; i++) {
        who = MEMBER(i);
        dialogue_name(state.party[i], dialogue_lines[i] + 1);
        menu_write_number(dialogue_lines[i] + 12, who->hp);
        menu_write_number(dialogue_lines[i] + 16, who->pp);
    }
}

static void titles(uint8_t rows, const char *text) {
    title(2, 0, text);
    title(12, rows + 2, "HP");
    title(16, rows + 2, "PP");
}

// Lets the player point at someone in the lower box, below a box of this many
// rows. Returns 0 if cancelled.
static uint8_t pick_target(uint8_t rows) {
    uint8_t keys, i;
    target = user;
    if (!state.party[1]) return 1;
    title(2, rows + 2, "Who\x22");
    menu_pressed();
    do {
        for (i = 0; i != PARTY; i++) set_win_tile_xy(1, rows + 3 + i, cursor_up[i == target]);
        keys = menu_pressed();
        i = target;
        if ((keys & J_UP) && target) target--;
        if ((keys & J_DOWN) && target + 1 != PARTY && state.party[target + 1]) target++;
        if (target != i) sound_play(SOUND_MOVE);
    } while (!(keys & KEYS));
    sound_play(SOUND_PRESS);
    dialogue_release();
    fill_win_rect(1, rows + 3, 1, DIALOGUE_ROWS, CHAR_SPACE);
    fill_win_rect(2, rows + 2, 4, 1, 0xDC);
    return keys & J_A;
}

// Picks one of the rows from first on. Returns its index, MENU_CANCEL, or the
// other key: J_LEFT or J_RIGHT, shifted out of the way.
#define OTHER 0x80
static uint8_t pick_row(uint8_t first, uint8_t count, uint8_t sideways) {
    uint8_t at = resume < count ? resume : 0, keys, before;
    resume = 0;
    while (1) {
        for (keys = 0; keys != count; keys++)
            menu_text[first + keys][0] = cursor_up[keys == at];
        dialogue_draw_menu();
        keys = menu_pressed();
        before = at;
        if ((keys & J_DOWN) && at + 1 < count) at++;
        if ((keys & J_UP) && at) at--;
        if (sideways && (keys & (J_LEFT | J_RIGHT))) at = OTHER | keys;
        if (at != before) sound_play(SOUND_MOVE);
        if (at & OTHER) return at;
        if ((keys & J_B) || ((keys & J_A) && !count)) at = MENU_CANCEL;
        else if (!(keys & J_A)) continue;
        sound_play(SOUND_PRESS);
        dialogue_release();
        return at;
    }
}

// The next or previous member that may be shown.
static uint8_t turn(uint8_t index, uint8_t keys, uint8_t only_psi) {
    do {
        if (keys & J_LEFT) index = (index ? index : PARTY) - 1;
        else index = index + 1 == PARTY ? 0 : index + 1;
    } while (!state.party[index] || (only_psi && state.party[index] > 2));
    return index;
}

static uint8_t knows(uint8_t psi) {
    return MEMBER(user)->psi[psi >> 3] & FLAG_BIT(psi);
}

static void user_title(uint8_t arrows) {
    uint8_t name[NAME_LENGTH + 1] = {0}, i;
    fill_win_rect(1, 0, NAME_LENGTH + 4, 1, 0xDC);
    dialogue_name(state.party[user], name);
    for (i = 0; name[i]; i++) set_win_tile_xy(2 + i, 0, name[i]);
    if (arrows) set_win_tile_xy(3 + i, 0, CHAR_CURSOR);
}

// All of these return whether there is something to do. Zero goes back.

static uint8_t needs_target(void) {
    uint8_t action = data.action;
    if (action == ACT_BREAD || action == ACT_TOFU) return eating;
    return (action >= ACT_DRINK_10 && action <= ACT_MOUTHWASH)
        || (action >= ACT_SPEED && action <= ACT_FIGHT)
        || (action >= ACT_HEAL_30 && action <= ACT_REVIVE);
}

enum { DO_NOTHING, DO_USE, DO_EAT, DO_GIVE, DO_DROP, DO_LOOK, DO_CHECK };

static const char *const verbs[] = {"Use", "Eat", "Give", "Drop", "Look"};

static uint8_t pick_verb(void) {
    uint8_t i, first = DO_USE, count = 5;
    if (!able(user) && number != ITEM_CRUMBS) { // others can still take it
        first = DO_GIVE;
        count = 2;
    }
    menu_open(MENU_ROWS);
    write_name(menu_text[0] + 1, number);
    for (i = 0; i != count; i++) menu_write(menu_text[2 + i] + 1, verbs[first - 1 + i]);
    i = pick_row(2, count, 0);
    return i == MENU_CANCEL ? DO_NOTHING : first + i;
}

static uint8_t goods(void) {
    uint8_t i, count, what;
    const uint8_t *bag;
    menu_open(MENU_ROWS);
    titles(MENU_ROWS, "");
    user = 0;
    while (1) {
        user_title(state.party[1]);
        memset(menu_text, CHAR_SPACE, sizeof(menu_text));
        bag = MEMBER(user)->bag;
        for (count = 0; count != BAG && bag[count]; count++)
            write_name(menu_text[count] + 1, bag[count]);
        i = pick_row(0, count, state.party[1]);
        if (i == MENU_CANCEL) return DO_NOTHING;
        if (i & OTHER) {
            user = turn(user, i, 0);
            continue;
        }
        slot = i;
        load(bag[slot]);
        what = pick_verb();
        resume = slot; // if the player goes back
        if (what == DO_NOTHING) continue;
        eating = what == DO_EAT;
        if (what == DO_GIVE && state.party[1] && number != ITEM_CRUMBS
            && !pick_target(MENU_ROWS)) continue;
        if (what == DO_USE && !data.equipment
            && (data.flags & FLAG_USERS & (1 << (uint8_t)(state.party[user] - 1)))
            && needs_target() && !pick_target(MENU_ROWS)) continue;
        if (eating && (data.flags & FLAG_EAT) && needs_target() && !pick_target(MENU_ROWS))
            continue;
        return what;
    }
}

static uint8_t pick_place(void) {
    uint8_t i, count = 0, psi = number, places[8];
    memset(menu_text, CHAR_SPACE, sizeof(menu_text));
    fill_win_rect(1, 0, NAME_LENGTH + 4, 1, 0xDC);
    title(2, 0, "Where\x22");
    for (i = 0; i != 8; i++) {
        if (!(state.event_flags[PLACE_FLAGS] & FLAG_BIT(i))) continue;
        write_name(menu_text[count] + 1, ITEM_PLACES + i);
        places[count++] = ITEM_PLACES + i;
    }
    load(psi);
    if (!count) return 0;
    i = pick_row(0, count, 0);
    if (i == MENU_CANCEL) return 0;
    destination = places[i];
    return 1;
}

static uint8_t psi(void) {
    uint8_t i, count, known[MENU_ROWS];
    for (user = 0; user != PARTY && (!state.party[user] || state.party[user] > 2); user++) {}
    if (user == PARTY) return DO_NOTHING;
    i = turn(user, J_RIGHT, 1) != user; // whether two members have PSI
    menu_open(MENU_ROWS);
    titles(MENU_ROWS, "");
    while (1) {
        user_title(i);
        memset(menu_text, CHAR_SPACE, sizeof(menu_text));
        for (i = count = 0; i != PSI_COUNT && count != MENU_ROWS; i++) {
            if (!knows(i)) continue;
            load(ITEM_PSI + i);
            if (!data.action) continue; // for battles only
            write_name(menu_text[count] + 1, ITEM_PSI + i);
            menu_write_number(menu_text[count] + 16, data.price >> 8);
            known[count++] = ITEM_PSI + i;
        }
        i = pick_row(0, count, turn(user, J_RIGHT, 1) != user);
        if (i == MENU_CANCEL) return DO_NOTHING;
        if (i & OTHER) {
            user = turn(user, i, 1);
            continue;
        }
        if (!able(user)) continue;
        load(known[i]);
        i = turn(user, J_RIGHT, 1) != user;
        if (MEMBER(user)->pp >= data.price >> 8 && needs_target() && !pick_target(MENU_ROWS))
            continue;
        if (data.action == ACT_TELEPORT && MEMBER(user)->pp >= data.price >> 8
            && !event_flag(FLAG_FORCE) && !pick_place()) continue;
        return DO_USE;
    }
}

static uint8_t row[COLUMNS];

static void draw_row(uint8_t y) {
    set_win_tiles(1, y + 1, COLUMNS, 1, row);
    memset(row, CHAR_SPACE, sizeof(row));
}

static void stat_row(uint8_t y, const char *name, uint32_t value) {
    menu_write(row, name);
    menu_write_number(row + 16, value);
    draw_row(y);
}

static void of_row(uint8_t y, const char *name, uint16_t value, uint16_t maximum) {
    row[13] = '/' | 0x80;
    menu_write_number(row + 12, value);
    stat_row(y, name, maximum);
}

// From the least important condition on
static const char *const conditions[] = {
    "Cold", "Poison", "Puzzled", "Confused", "Asleep", "Paralyzed", "Stone", "Fainted"};
static const char *const stats[] = {"Fight", "Speed", "Wisdom", "Strength", "Force"};

static void draw_state(void) {
    const character_t *who = MEMBER(user);
    uint8_t i;
    dialogue_name(state.party[user], row);
    menu_write(row + 9, "Level");
    menu_write_number(row + 16, who->level);
    draw_row(0);
    of_row(1, "HP", who->hp, who->max_hp);
    of_row(2, "PP", who->pp, who->max_pp);
    stat_row(3, "Offense", who->offense);
    stat_row(4, "Defense", who->defense);
    for (i = 0; i != 5; i++) stat_row(5 + i, stats[i], (&who->fight)[i]);
    if (who->condition) {
        for (i = 7; !(who->condition & (1 << i)); i--) {}
        menu_write(row, conditions[i]);
        draw_row(10);
    } else {
        stat_row(10, "Exp", who->experience[0] | (uint32_t)who->experience[1] << 8
                            | (uint32_t)who->experience[2] << 16);
    }
    menu_write(row, "Melodies");
    for (i = 0; i != 8; i++)
        row[9 + i] = state.event_flags[30] & (1 << i) ? CHAR_MELODY : CHAR_DOT;
    draw_row(11);
    for (i = 0; i != EQUIPMENT; i++) {
        if (!i) menu_write(row, "Equip");
        if (who->equipment[i]) write_name(row + 6, who->equipment[i]);
        draw_row(12 + i);
    }
}

// Lists known PSI from a number on. Returns where to go on, or 0.
static uint8_t draw_psi(uint8_t from) {
    uint8_t y;
    menu_write(row, "PSI");
    draw_row(0);
    for (y = 1; y != PAGE_ROWS; y++) {
        while (from != PSI_COUNT && !knows(from)) from++;
        if (from != PSI_COUNT) write_name(row + 1, ITEM_PSI + from++);
        draw_row(y);
    }
    while (from != PSI_COUNT && !knows(from)) from++;
    return from == PSI_COUNT ? 0 : from;
}

static void party_state(void) {
    uint8_t keys, more = 1;
    user = 0;
    memset(row, CHAR_SPACE, sizeof(row));
    dialogue_open_page();
    draw_state();
    do {
        keys = menu_pressed();
        if (keys & (J_A | J_B | J_START)) sound_play(SOUND_PRESS);
        if (keys & J_A) {
            for (keys = 0; keys != PSI_COUNT && !knows(keys); keys++) {}
            if (more == 1 ? keys == PSI_COUNT : !more) { // no more pages
                user = turn(user, J_RIGHT, 0);
                more = 1;
                draw_state();
            } else {
                more = draw_psi(more == 1 ? 0 : more);
            }
            keys = 0;
        }
        if ((keys & (J_LEFT | J_RIGHT)) && state.party[1]) {
            sound_play(SOUND_MOVE);
            user = turn(user, keys, 0);
            more = 1;
            draw_state();
        }
    } while (!(keys & (J_B | J_START)));
}

// What follows happens after the menu has closed.

static void say(uint8_t speaker, uint16_t message) {
    script_user = state.party[speaker];
    dialogue_show(message);
}

static void nothing(void) {
    dialogue_show(MESSAGE_NOTHING);
}

static void spend(void) {
    if (number >= ITEM_PSI) MEMBER(user)->pp -= data.price >> 8;
    else script_remove(MEMBER(user)->bag, BAG, slot);
}

// Takes the item to the target, or tries the PSI. Returns 0 if that is in vain.
static uint8_t deliver(uint16_t message, uint8_t to_fainted) {
    uint8_t in_vain = !to_fainted && (MEMBER(target)->condition & CONDITION_FAINTED);
    script_target = state.party[target];
    if (number >= ITEM_PSI) say(user, MESSAGE_TRIED);
    else if (in_vain) say(user, MESSAGE_GAVE);
    else say(target, message);
    spend();
    if (in_vain) nothing();
    return !in_vain;
}

static void recovered(uint8_t speaker, uint16_t message, uint16_t amount) {
    say(speaker, message);
    script_number = amount;
    dialogue_continue(MESSAGE_RECOVERED);
}

static void heal(uint16_t amount, uint16_t message) {
    character_t *who = MEMBER(target);
    if (!deliver(message, 0)) return;
    sound_play(SOUND_HEAL);
    recovered(target, MESSAGE_HP, party_restore(&who->hp, who->max_hp, amount));
}

static void cure(uint8_t condition, uint16_t message, uint16_t cured) {
    if (!deliver(message, condition == CONDITION_FAINTED)) return;
    if (!(MEMBER(target)->condition & condition)) {
        nothing();
        return;
    }
    party_cure(MEMBER(target), condition);
    sound_play(SOUND_HEAL);
    script_target = state.party[target];
    say(target, cured);
}

static void raise(uint8_t stat) {
    uint8_t *value = &MEMBER(target)->fight + stat;
    uint8_t amount = (uint8_t)party_vary(5);
    if (amount > MAX_STAT - *value) amount = MAX_STAT - *value;
    *value += amount;
    say(target, MESSAGE_STAT + stat);
    script_number = amount;
    dialogue_continue(MESSAGE_INCREASED);
}

static void travel(uint16_t x, uint16_t y, uint8_t facing, uint8_t song, uint8_t how) {
    dialogue_close();
    effect_leave(how);
    world_music(song);
    world_warp(x, y, facing);
}

static void use_herb_bag(void) {
    character_t *who = MEMBER(target);
    if (who->condition & CONDITION_FAINTED) {
        deliver(0, 0); // hands over the whole bag, as in the source game
        return;
    }
    say(target, MESSAGE_HERB);
    if (!--state.herbs) {
        spend();
        say(target, MESSAGE_BAG_GONE);
    }
    sound_play(SOUND_HEAL);
    recovered(target, MESSAGE_HP, party_restore(&who->hp, who->max_hp, party_vary(30)));
}

static void act(void) {
    character_t *who = MEMBER(user);
    uint8_t place[6], actor;
    switch (data.action) {
        case ACT_TOFU:
            if (eating) {
                heal(party_vary(15), MESSAGE_ATE);
                return;
            } // fall through
        case ACT_ON_OBJECT: case ACT_ON_OBJECT_2: case ACT_TELEPATHY:
            if (data.action == ACT_TELEPATHY) spend();
            actor = world_ahead(ACTOR_TALKS);
            world_store(); // for the facing
            if (actor && script_use(actor, number >= ITEM_PSI ? EVENT_PSI : EVENT_ITEM,
                                    number >= ITEM_PSI ? number - ITEM_PSI : number,
                                    state.facing)) return;
            if (data.action == ACT_TELEPATHY) say(user, MESSAGE_TRIED);
            break;
        case ACT_BREAD:
            if (eating) {
                heal(party_vary(20), MESSAGE_ATE);
                return;
            }
            if (script_find(who->bag, BAG, ITEM_CRUMBS) != BAG) {
                say(user, MESSAGE_TRAIL_EXISTS);
                return;
            }
            world_store();
            who->bag[slot] = ITEM_CRUMBS;
            who->trail_x = state.x << 6 | state.song;
            who->trail_y = state.y << 6 | state.facing;
            say(user, MESSAGE_TRAIL);
            return;
        case ACT_CRUMBS:
            spend();
            say(user, MESSAGE_RETURNED);
            travel(who->trail_x >> 6, who->trail_y >> 6, (uint8_t)who->trail_y & 3,
                   (uint8_t)who->trail_x & 63, LEAVE_DOOR);
            return;
        case ACT_HOOK:
            if (event_flag(FLAG_FORCE)) {
                dialogue_show(MESSAGE_FORCE);
                return;
            }
            if (event_flag(FLAG_NO_RETURN)) break;
            say(user, MESSAGE_USED);
            pack_read(ASSET_RULES, 0, RULES_HOOK, place, sizeof(place));
            travel(*(uint16_t *)place, *(uint16_t *)(place + 2), place[4], place[5],
                   LEAVE_WHITE);
            return;
        case ACT_REPEL:
            spend();
            state.repel = 10;
            say(user, MESSAGE_USED);
            return;
        case ACT_DRINK_10: heal(party_vary(10), MESSAGE_DRANK); return;
        case ACT_EAT_20: heal(party_vary(20), MESSAGE_ATE); return;
        case ACT_EAT_30: heal(party_vary(30), MESSAGE_ATE); return;
        case ACT_EAT_60: heal(party_vary(60), MESSAGE_ATE); return;
        case ACT_DRINK_100: heal(party_vary(100), MESSAGE_DRANK); return;
        case ACT_CREAM: case ACT_HEAL_ALL: heal(1000, MESSAGE_USED); return;
        case ACT_HEAL_30: heal(party_vary(30), 0); return;
        case ACT_HEAL_80: heal(party_vary(80), 0); return;
        case ACT_HERB_BAG: use_herb_bag(); return;
        case ACT_ANTIDOTE: case ACT_PURIFY:
            cure(CONDITION_POISON, MESSAGE_DRANK, MESSAGE_CURED);
            return;
        case ACT_MOUTHWASH: cure(CONDITION_COLD, MESSAGE_USED, MESSAGE_COLD_GONE); return;
        case ACT_SOFTEN: cure(CONDITION_STONE, 0, MESSAGE_SOFTENED); return;
        case ACT_REVIVE: cure(CONDITION_FAINTED, 0, MESSAGE_REVIVED); return;
        case ACT_PSI_STONE:
            say(user, MESSAGE_STONE);
            recovered(user, MESSAGE_PP, party_restore(&who->pp, who->max_pp, party_vary(20)));
            if (party_random() < 25) {
                spend();
                say(user, MESSAGE_STONE_SPENT);
            }
            return;
        case ACT_RIBBON: case ACT_CANDY:
            target = user;
            say(user, data.action == ACT_RIBBON ? MESSAGE_RIBBON : MESSAGE_ATE);
            spend();
            raise(data.action == ACT_RIBBON ? 4 : 0);
            return;
        case ACT_SPEED: case ACT_WISDOM: case ACT_STRENGTH: case ACT_FORCE: case ACT_FIGHT:
            if (deliver(MESSAGE_DRANK, 0))
                raise(data.action == ACT_FIGHT ? 0 : data.action - ACT_SPEED + 1);
            return;
        case ACT_DIARY: say(user, MESSAGE_DIARY); return;
        case ACT_LAST_WEAPON: dialogue_show(MESSAGE_LAST_WEAPON); return;
        case ACT_RULER: say(user, MESSAGE_RULER); return;
        case ACT_MAP:
            dialogue_show(MESSAGE_MAP);
            if (map_here()) {
                dialogue_close();
                map_run();
            } else {
                dialogue_show(MESSAGE_NO_MAP);
            }
            return;
        case ACT_OCARINA:
            dialogue_show(MESSAGE_OCARINA);
            music_play(1);
            dialogue_show(MESSAGE_HEARD_IT);
            dialogue_close();
            music_play(state.song);
            return;
        case ACT_TELEPORT:
            if (event_flag(FLAG_FORCE)) {
                dialogue_show(MESSAGE_FORCE);
                return;
            }
            spend();
            say(user, MESSAGE_TRIED);
            dialogue_close();
            pack_read(ASSET_ITEMS, 0, (uint16_t)destination * sizeof(item_t) + ITEM_PLACE, place, 4);
            motion_teleport(*(uint16_t *)place, *(uint16_t *)(place + 2));
            return;
    }
    nothing();
}

static void equip(void) {
    character_t *who = MEMBER(user);
    uint8_t place = data.equipment >> 6, amount = data.equipment & 63;
    uint8_t old = who->equipment[place];
    item_t before;
    memset(&before, 0, sizeof(before));
    if (old) pack_read(ASSET_ITEMS, 0, (uint16_t)old * sizeof(item_t), &before, sizeof(before));
    before.equipment &= 63;
    if (place == 0) who->offense += amount - before.equipment;
    else if (place == 3) who->resistance = (who->resistance & ~(before.equipment << 1)) | amount << 1;
    else who->defense += amount - before.equipment;
    who->equipment[place] = number;
    if (old) who->bag[slot] = old;
    else script_remove(who->bag, BAG, slot);
    say(user, MESSAGE_EQUIPPED);
    sound_play(SOUND_EQUIP);
}

static void use(void) {
    uint8_t allowed = data.flags & FLAG_USERS & (1 << (uint8_t)(state.party[user] - 1));
    if (number >= ITEM_PSI) {
        if (MEMBER(user)->pp < data.price >> 8) dialogue_show(MESSAGE_NO_PP);
        else act();
    } else if (data.equipment) {
        if (allowed) equip();
        else say(user, MESSAGE_CANNOT_EQUIP);
    } else if (!(data.flags & FLAG_USERS)) {
        say(user, MESSAGE_USED);
        nothing();
    } else if (allowed) {
        act();
    } else {
        say(user, MESSAGE_CANNOT_USE);
    }
}

static void give(void) {
    uint8_t *from = MEMBER(user)->bag;
    uint16_t message;
    if (!state.party[1]) {
        dialogue_show(MESSAGE_ALONE);
        return;
    }
    script_target = state.party[target];
    if (number == ITEM_CRUMBS) {
        message = MESSAGE_CANNOT_HAND;
    } else if (user == target) {
        script_remove(from, BAG, slot); // to the end of the bag
        script_add(from, BAG, number);
        message = able(user) ? MESSAGE_DID_NOTHING : MESSAGE_LEADER_MOVED;
    } else if (!script_add(MEMBER(target)->bag, BAG, number)) {
        message = MESSAGE_FULL;
    } else {
        script_remove(from, BAG, slot);
        if (able(user)) message = able(target) ? MESSAGE_HANDED : MESSAGE_PUT_IN;
        else message = able(target) ? MESSAGE_PULLED : MESSAGE_LEADER_MOVED;
    }
    say(user, message);
}

static void drop(void) {
    if (data.flags & FLAG_KEEP) {
        say(user, MESSAGE_CANNOT_DROP);
        return;
    }
    script_remove(MEMBER(user)->bag, BAG, slot);
    say(user, able(user) ? MESSAGE_DROPPED : MESSAGE_LEADER_DROPPED);
}

// The A button only does this for things that do not answer.
static void check(void) {
    uint8_t ahead = world_ahead(ACTOR_TALKS | ACTOR_GIFT);
    if (ahead && (actor_get(ahead)->r.flags & ACTOR_GIFT)) script_open_gift(ahead);
    else if (!ahead || !script_run(ahead, EVENT_CHECK, PLAYER.r.facing))
        dialogue_show(MESSAGE_NO_PROBLEM);
}

#define CHAR_RING 0x94 // and then the filled one

enum { SET_B, SET_SELECT, SET_SPEED, SET_BACKGROUND, SETTINGS };
static const char *const settings[SETTINGS] = {
    "B button", "SELECT button", "Message speed", "Battle background"};
static const char *const functions[] = {"State", "Map", "Run"};
static const uint8_t function_columns[] = {0, 7, 13};
static const char *const pictures[] = {"Off", "Still", "Move"};
static const uint8_t picture_columns[] = {0, 5, 12};

static void setup(void) {
    uint8_t chosen[SETTINGS], keys = 0, line = 0, at, i, y, count;
    chosen[SET_B] = at = state.buttons[BUTTON_B];
    chosen[SET_SELECT] = state.buttons[BUTTON_SELECT];
    chosen[SET_SPEED] = state.speed;
    chosen[SET_BACKGROUND] = state.backgrounds;
    memset(row, CHAR_SPACE, sizeof(row));
    dialogue_open_page();
    menu_write(row, "Setup");
    for (y = 0; y != PAGE_ROWS - 1; y++) draw_row(y);
    menu_write(row, "Press A to change.");
    draw_row(y);
    do {
        if (keys & J_UP) line = line ? line - 1 : SETTINGS - 1;
        if (keys & J_DOWN) line = line == SETTINGS - 1 ? 0 : line + 1;
        count = line == SET_SPEED ? SPEEDS : 3;
        if (at >= count) at = count - 1;
        if ((keys & J_LEFT) && at) at--;
        if ((keys & J_RIGHT) && at + 1 != count) at++;
        if (keys & J_A) chosen[line] = at;
        if (keys & (J_UP | J_DOWN | J_LEFT | J_RIGHT)) sound_play(SOUND_MOVE);
        if (keys & J_A) sound_play(SOUND_PRESS);
        for (y = 0; y != SETTINGS; y++) {
            menu_write(row, settings[y]);
            draw_row(3 + 3 * y);
            count = y == SET_SPEED ? SPEEDS : 3;
            for (i = 0; i != count; i++) {
                uint8_t *to = row + (y == SET_SPEED ? 3 * i
                    : y == SET_BACKGROUND ? picture_columns[i] : function_columns[i]);
                *to++ = cursor_up[y == line && i == at];
                *to++ = CHAR_RING + (i == chosen[y]);
                if (y == SET_SPEED) *to = CHAR_ZERO + 1 + i;
                else menu_write(to, y == SET_BACKGROUND ? pictures[i] : functions[i]);
            }
            draw_row(4 + 3 * y);
        }
        keys = menu_pressed();
    } while (!(keys & (J_B | J_START)));
    state.buttons[BUTTON_B] = chosen[SET_B];
    state.buttons[BUTTON_SELECT] = chosen[SET_SELECT];
    state.speed = chosen[SET_SPEED];
    state.backgrounds = chosen[SET_BACKGROUND];
    sound_play(SOUND_PRESS);
}

static const char *const saved[] = {
    "The game is saved.", "Pick Quick on the", "title screen to go", "on from here."};

// The save that Continue uses stays as it is. What moves the party is not in the state,
// but there is no menu until they are on foot and free.
static void quick_save(void) {
    uint8_t i;
    world_store();
    state_save_quick();
    sound_play(SOUND_RECEIVE);
    dialogue_clear();
    for (i = 0; i != DIALOGUE_ROWS; i++) menu_write(dialogue_lines[i], saved[i]);
    dialogue_draw_lines();
    dialogue_wait();
    sound_play(SOUND_PRESS);
}

void command_button(uint8_t what) BANKED {
    sound_play(SOUND_PRESS);
    while (joypad()) vsync();
    if (what == BUTTON_STATE) {
        party_state();
        HIDE_WIN;
    } else if (map_here()) {
        map_run();
    } else {
        dialogue_show(MESSAGE_NO_MAP);
        dialogue_close();
    }
    actors_redraw();
    while (joypad()) vsync();
}

#define COMMANDS 6
static const char *const commands[COMMANDS] = {"Goods", "PSI", "State", "Check", "Setup", "Quick save"};

void command_menu(void) BANKED {
    uint8_t what, i = 0;
    sound_play(SOUND_PRESS);
    dialogue_show_cash();
    write_status();
    menu_keep_open(COMMANDS);
    do {
        menu_open(COMMANDS);
        titles(COMMANDS, "Command");
        resume = i;
        for (i = 0; i != COMMANDS; i++) menu_write(menu_text[i] + 1, commands[i]);
        i = pick_row(0, COMMANDS, 0);
        what = DO_NOTHING;
        resume = 0;
        if (i == 0) what = goods();
        if (i == 1) what = psi();
        if (i == 2 || i == 4) {
            if (i == 2) party_state();
            else setup();
            menu_keep_open(COMMANDS);
        }
        if (i == 3) what = DO_CHECK;
        if (i == 5) {
            quick_save();
            i = MENU_CANCEL;
        }
    } while (what == DO_NOTHING && i != MENU_CANCEL);
    menu_keep_open(0);
    dialogue_close();
    actors_redraw();
    if (what != DO_NOTHING) {
        script_select(number);
        switch (what) {
            case DO_USE: use(); break;
            case DO_EAT:
                if (data.flags & FLAG_EAT) act();
                else dialogue_show(MESSAGE_CANNOT_DO);
                break;
            case DO_GIVE: give(); break;
            case DO_DROP: drop(); break;
            case DO_LOOK: dialogue_show(MESSAGE_LOOK + number); break;
            case DO_CHECK: check(); break;
        }
        dialogue_close();
        actors_refresh();
    }
    while (joypad() & ~J_B) vsync();
    dialogue_release();
}
