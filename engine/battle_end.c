#pragma bank 10
// A whole battle, with what follows: experience, levels, money and defeat.
#include "battle.h"

#include <gb/cgb.h>

#include "actors.h"
#include "background.h"
#include "ending.h"
#include "motion.h"
#include "music.h"
#include "screens.h"
#include "ship.h"

#define MAX_LEVEL 99
#define MAX_STAT 255
#define MAX_ACCOUNT 0xFFFFFFul
#define STATS 5
#define PSI_COUNT 64
#define SONG_LEVEL 0x1F
#define LAST_FRAMES 60 // before the screen goes

enum {
    MESSAGE_LEVEL = 0x82,
    MESSAGE_LEARNED,
    MESSAGE_MAX_HP,
    MESSAGE_MAX_PP,
    MESSAGE_STATS,
    MESSAGE_FOUND = 0x8C
};

// Of a character
typedef struct {
    uint8_t experience, unused, psi; // psi: where a PSI record has their level
    uint8_t gains[STATS];
} growth_t;

static growth_t growth;

static void load_growth(uint8_t character) {
    pack_read(ASSET_BATTLE, 0, DATA_GROWTH + ((uint16_t)character << 3), &growth, sizeof(growth));
}

// Where a level ends
static uint32_t needed(uint8_t level) {
    return (uint32_t)((uint16_t)(level + 1) * (level + 1)) * (uint8_t)(level + 2)
        * growth.experience >> 8;
}

static uint32_t experience_of(const character_t *who) {
    return who->experience[0] | (uint32_t)who->experience[1] << 8
        | (uint32_t)who->experience[2] << 16;
}

uint16_t battle_to_next_level(uint8_t character) BANKED {
    const character_t *who = state.characters + (uint8_t)(character - 1);
    uint32_t goal, has = experience_of(who);
    load_growth(character);
    goal = needed(who->level);
    return goal > has ? (uint16_t)(goal - has) : 0;
}

static void grow(uint16_t *maximum, uint16_t goal, uint8_t message) {
    uint8_t pace = 16, amount;
    uint16_t lack = goal - *maximum;
    amount = (uint8_t)lack << 1; // It may overflow, as in the game.
    if (goal < *maximum) pace = 2;
    else if (lack < 256 && amount < 16) pace = amount;
    amount = (uint16_t)(battle_random() >> 4) * pace >> 4;
    *maximum += amount;
    battle.shown = amount;
    if (amount) battle_say(message);
}

static void gain_level(character_t *who, uint8_t character) {
    uint8_t gains[STATS], i, *stat = &who->fight;
    uint16_t more;
    music_play(SONG_LEVEL);
    who->level++;
    battle_say(MESSAGE_LEVEL);
    for (i = 0; i != STATS; i++) gains[i] = (uint8_t)((battle_random() >> 6) + growth.gains[i]) >> 1;
    for (i = 0; i != STATS; i++, stat++) {
        if (gains[i] > MAX_STAT - *stat) gains[i] = MAX_STAT - *stat;
        *stat += gains[i];
        battle.shown = gains[i];
        if (gains[i]) battle_say(MESSAGE_STATS + i);
    }
    who->offense += gains[0];
    who->defense += gains[1];
    more = who->strength + 20;
    if (more > MAX_STAT) more = MAX_STAT;
    grow(&who->max_hp, who->strength + more, MESSAGE_MAX_HP);
    if (character < 3) grow(&who->max_pp, (uint16_t)who->force + (who->force >> 1), MESSAGE_MAX_PP);
}

static void learn(character_t *who) {
    uint8_t i, level;
    if (!growth.psi) return;
    for (i = 0; i != PSI_COUNT; i++) {
        // The levels are where items have their flags and equipment.
        pack_read(ASSET_ITEMS, 0, (uint16_t)(ITEM_PSI + i) * sizeof(item_t) + 14 + growth.psi,
                  &level, 1);
        if (level >= who->level || (who->psi[i >> 3] & FLAG_BIT(i))) continue;
        if (battle_random() & 0xC0) continue;
        who->psi[i >> 3] |= FLAG_BIT(i);
        sound_play(SOUND_LEARN);
        battle_say(MESSAGE_LEARNED);
    }
}

// Whether there is a member here who gains experience.
static uint8_t is_real(uint8_t index) {
    return index != PARTY && state.party[index] && state.party[index] < 6;
}

static uint8_t is_standing(uint8_t index) {
    return !(MEMBER(index)->condition & CONDITION_FAINTED);
}

static void find_drop(void) {
    uint8_t price, mask = 0xFF, i, j, *bag;
    if (!battle.drop) return;
    pack_read(ASSET_ITEMS, 0, (uint16_t)battle.drop * sizeof(item_t) + 21, &price, 1);
    for (i = 0x80, price |= 0x1F; mask <<= 1, !(price & i); i >>= 1) {}
    if (battle_random() & mask) return;
    for (i = 0; is_real(i); i++) {
        bag = MEMBER(i)->bag;
        for (j = 0; j != BAG && bag[j]; j++) {}
        if (j == BAG) continue;
        bag[j] = battle.item = battle.drop;
        battle.actor = i;
        sound_play(SOUND_RECEIVE);
        battle_say(MESSAGE_FOUND);
        return;
    }
}

static void reward(void) {
    uint8_t i, standing = 0, won = battle.result == WON;
    uint32_t share;
    character_t *who;
    for (i = 0; is_real(i); i++)
        if (is_standing(i)) standing++;
    share = (battle.experience + standing - 1) / standing;
    for (i = 0; is_real(i); i++) {
        if (!is_standing(i)) continue;
        who = MEMBER(i);
        battle.actor = i;
        load_growth(state.party[i]);
        if (won && share) {
            battle_earn(i, share);
            while (who->level < MAX_LEVEL && experience_of(who) >= needed(who->level))
                gain_level(who, state.party[i]);
        }
        if (!battle.scripted) learn(who);
    }
    if (!won) return;
    find_drop();
    state.earned += battle.money;
    state.account += battle.money;
    if (state.account > MAX_ACCOUNT) state.account = MAX_ACCOUNT;
}

static void leave(uint8_t character) {
    uint8_t i;
    for (i = 0; i != PARTY && state.party[i] != character; i++) {}
    if (i == PARTY) return;
    for (; i != PARTY - 1; i++) state.party[i] = state.party[i + 1];
    state.party[PARTY - 1] = 0;
}

static void keep_conditions(void) {
    uint8_t i;
    character_t *member;
    const fighter_t *who = fighters;
    for (i = 0; i != FIRST_ENEMY; i++, who++) {
        if (!who->present) continue;
        member = MEMBER(i);
        member->condition = who->condition & CONDITION_AFTER;
        member->hp = who->hp;
        member->pp = who->pp;
    }
}

static void turn_line(uint8_t count) {
    uint8_t first = state.party[0], i;
    for (i = 0; i != count - 1; i++) state.party[i] = state.party[i + 1];
    state.party[i] = first;
}

// Character 1 leads, or else the next one who stands.
static void line_up(void) {
    uint8_t count = 0, i;
    while (is_real(count)) count++;
    for (i = 0; i != count && state.party[0] != 1; i++) turn_line(count);
    for (i = 0; i != count && !is_standing(0); i++) turn_line(count);
}

static void lose(void) {
    character_t *first = state.characters;
    first->condition = 0;
    first->hp = first->max_hp;
    first->pp = 0;
    state.cash = (state.cash >> 1) + (state.cash & 1);
    leave(7);
    leave(6);
}

// ASSET_RULES has two of these.
typedef struct {
    uint16_t x, y;
    uint8_t facing, song;
} destination_t;

static void go_back(uint8_t story) {
    destination_t place;
    pack_read(ASSET_RULES, 0, RULES_DEFEAT + (story ? sizeof(place) : 0), &place, sizeof(place));
    motion_ride(ON_FOOT, 0);
    world_music(place.song);
    world_warp(place.x, place.y, place.facing);
}

static void load_party_palettes(void) {
    palette_color_t colours[16];
    pack_read(ASSET_PLAYER, 0, 0, colours, sizeof(colours));
    set_sprite_palette(0, 4, colours);
}

uint8_t battle_run(uint8_t number, uint8_t scripted) BANKED {
    uint8_t lost, i;
    dialogue_close();
    battle.scripted = scripted;
    battle.tank = vehicle;
    battle_prepare(number);
    if (battle.kind == KIND_FINAL) ship_rise();
    music_play(battle_group.song);
    battle_close();
    battle_open(number);
    battle_fight();
    battle.automatic = 0;
    lost = battle.result >= LOST_STORY;
    keep_conditions();
    for (i = 6; i != 8; i++)
        if (state.characters[i - 1].condition & CONDITION_FAINTED) leave(i);
    if (lost) lose();
    else reward();
    line_up();
    battle_wait(LAST_FRAMES);
    dialogue_close();
    background_motion = 0;
    screen_hide(0);
    if (!lost && battle.kind >= KIND_FINAL) {
        ship_sink();
        ending_run();
    }
    load_party_palettes();
    if (lost) {
        go_back(battle.result == LOST_STORY);
    } else {
        world_return();
        music_play(state.song);
    }
    return !lost;
}
