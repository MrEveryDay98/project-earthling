#pragma bank 8
// The rules of battles, see docs/battle-format.md. Everything the player sees
// happens in battle_screen.c and battle_menu.c.
#include "battle.h"

#include <string.h>

#include "music.h"

#define ITEM_BADGE 0x68
#define HEALING 0xB80A // adds up to full HP
#define NO_MATCH 0xFF
#define SONG_WON 5
#define NO_SONG 0xFF
#define LONG_WAIT 200

#define FLAG_EDIBLE 0x40 // of items

enum {
    MESSAGE_VOICE = 0x01,
    MESSAGE_LOST = 0x0E,
    MESSAGE_WON = 0x0D,
    MESSAGE_DAMAGE = 0x0C,
    MESSAGE_MEMBER_BEATEN = 0x10,
    MESSAGE_REFLECTING = 0x17,
    MESSAGE_STONE = 0x19,
    MESSAGE_BLINDED = 0x1B,
    MESSAGE_ROPED = 0x1C,
    MESSAGE_OFFENSE_UP = 0x20,
    MESSAGE_OFFENSE_DOWN,
    MESSAGE_DEFENSE_UP,
    MESSAGE_SPEED_UP,
    MESSAGE_OFFENSE_IS,
    MESSAGE_DEFENSE_IS,
    MESSAGE_FIGHT_DOWN,
    MESSAGE_DEFENSE_DOWN,
    MESSAGE_CALLS = 0x2D,
    MESSAGE_SOWS,
    MESSAGE_EXPERIENCE,
    MESSAGE_TANK_BROKEN = 0x31,
    MESSAGE_CRITICAL_STATE = 0x38,
    MESSAGE_CONFUSED,
    MESSAGE_IS_CONFUSED,
    MESSAGE_ASLEEP,
    MESSAGE_IS_ASLEEP,
    MESSAGE_PP_UP,
    MESSAGE_HP_UP,
    MESSAGE_NOBODY_CAME = 0x40,
    MESSAGE_SILENCE,
    MESSAGE_JOINED,
    MESSAGE_CANNOT_MOVE = 0x46,
    MESSAGE_IS_STONE,
    MESSAGE_PP_TAKEN,
    MESSAGE_PARALYSED,
    MESSAGE_POISONED = 0x4B,
    MESSAGE_BLOCKED = 0x4D,
    MESSAGE_BOUND,
    MESSAGE_SHIELDED,
    MESSAGE_PSI_BLOCKED = 0x51,
    MESSAGE_REFLECTED = 0x53,
    MESSAGE_NO_PP,
    MESSAGE_NO_EFFECT,
    MESSAGE_ASTHMA,
    MESSAGE_READY = 0x59,
    MESSAGE_APPROACHED = 0x5C,
    MESSAGE_POISON_GONE,
    MESSAGE_SENSES,
    MESSAGE_CAN_MOVE = 0x60,
    MESSAGE_WOKE,
    MESSAGE_REVIVED,
    MESSAGE_USED,
    MESSAGE_TRIED,
    MESSAGE_DREAMS = 0x67,
    MESSAGE_IS_DREAMING,
    MESSAGE_SHIELD_GONE,
    MESSAGE_CHECKED,
    MESSAGE_RESISTS_FIRE,
    MESSAGE_RESISTS_FREEZE,
    MESSAGE_RESISTS_THUNDER,
    MESSAGE_FEARS_SPRAY = 0x6F,
    MESSAGE_ASTHMA_GONE,
    MESSAGE_STONE_GONE,
    MESSAGE_HAS_ASTHMA = 0x74,
    MESSAGE_BROKE,
    MESSAGE_ITEM_STONE = 0x78,
    MESSAGE_BEATEN, // + how, in the enemy's record
    MESSAGE_STOLEN = 0x81,
    MESSAGE_ROPE_GONE = 0x8B,
    MESSAGE_NOT_CONFUSED = 0x8D,
    MESSAGE_AWAKE,
    MESSAGE_STORY_LOST,
    MESSAGE_CHECK_FAILS,
    MESSAGE_BAG_EMPTY,
    MESSAGE_LINGERS,
    MESSAGE_CHECK_4,
    MESSAGE_CHECK_3,
    MESSAGE_CHECK_2,
    MESSAGE_SPEECH,
    MESSAGE_SPEECH_END = 0x9E,
    MESSAGE_DEFEAT = 0xA9,
    MESSAGE_ENEMY = 0xFF // about the target
};

// The source game's numbers; action scripts have more.
enum {
    CUE_ATTACK = 1,
    CUE_STORY_LOST = 4,
    CUE_STRONGER = 9,
    CUE_BETTER = 10,
    CUE_ENEMY_ATTACK = 15,
    CUE_FAINT = 21
};

fighter_t fighters[FIGHTERS];
battle_t battle;
static asset_t data;
static uint16_t pc; // address in the source game
static item_t used; // the last item or PSI read
static uint8_t next_cue; // for when it has been named

static fighter_t *actor(void) { return fighters + battle.actor; }
static fighter_t *target(void) { return fighters + battle.target; }

static void act(uint8_t action);

static uint8_t byte(uint16_t offset) {
    return pack_byte(&data, offset);
}

uint8_t battle_byte(uint16_t offset) BANKED {
    return byte(offset);
}

void battle_cue(uint8_t cue) BANKED {
    static const uint8_t kinds[] = {SOUND_NOISE, SOUND_PULSE, SOUND_TRIANGLE, SOUND_BOTH};
    uint16_t at = DATA_CUES + (cue << 2);
    if (!cue) return;
    sound_play(kinds[byte(at) & 3] + byte(at + 1));
    battle_wait(byte(at + 2));
}

static uint8_t roll(void) {
    battle.random = (battle.random + (battle.random << 8)) + 0x6375;
    return battle.random >> 8;
}

uint8_t battle_random(void) BANKED {
    return roll();
}

static uint16_t vary(uint16_t amount) {
    uint8_t percent, number = roll();
    uint16_t scaled = amount << 6, change;
    pack_read(ASSET_RULES, 0, number >> 1, &percent, 1);
    change = scaled / 100 * percent;
    if (number & 1) scaled = (scaled - change) >> 6;
    else if (scaled + change < scaled) scaled = ((scaled + change) >> 6) + 1024;
    else scaled = (scaled + change) >> 6;
    return scaled | (amount & 0xFC00);
}

static uint16_t vary_amount(void) {
    return vary(battle.amount);
}

static uint8_t record_byte(uint8_t slot, uint8_t offset) {
    if (slot < FIRST_ENEMY)
        return ((const uint8_t *)MEMBER(slot))[offset];
    return byte(DATA_ENEMIES + ((uint16_t)fighters[slot].enemy << 5) + offset);
}

static uint16_t record_word(uint8_t slot, uint8_t offset) {
    return record_byte(slot, offset) | (uint16_t)record_byte(slot, offset + 1) << 8;
}

// What the fighter's record says; the fields are where a fighter has them.
#define AT_HP 3
#define AT_PP 5
#define AT_OFFENSE 7
#define AT_DEFENSE 9
#define AT_SPEED 12

static uint16_t base(uint8_t slot, uint8_t offset) {
    return record_word(slot, offset) & 1023;
}

static uint8_t stands(uint8_t slot) {
    return fighters[slot].present && !(fighters[slot].condition & CONDITION_FAINTED);
}

static uint8_t is_weak(uint8_t slot) {
    return fighters[slot].hp < base(slot, AT_HP) >> 2;
}

static uint8_t cannot_be_hurt(void) {
    return battle.target >= FIRST_ENEMY && battle.kind >= KIND_2;
}

static uint8_t is_character_6(void) {
    return battle.target < FIRST_ENEMY && CHARACTER_OF(target()) == 6;
}

static void say(uint8_t message) {
    battle.message = message;
    battle_say(message);
}

static uint8_t find_character(uint8_t character) {
    uint8_t slot;
    for (slot = FIRST_ENEMY; slot; slot--)
        if (state.party[slot - 1] == character && stands(slot - 1)) return slot - 1;
    return NO_MATCH;
}

static uint8_t draw_standing(void) {
    uint8_t slot;
    do slot = roll() >> 5; while (!stands(slot));
    return slot;
}

uint8_t battle_target_kind(uint8_t action) BANKED {
    return byte(ACTION_TARGETS + (action >> 2)) >> (uint8_t)(6 - ((action & 3) << 1)) & 3;
}

// Choosing

static const uint8_t first_targets[] = {1, 2, 4};

static void choose_for_enemy(void) {
    fighter_t *who = actor();
    uint8_t kind, i, slot = NO_MATCH;
    who->action = who->actions[roll() & 7];
    kind = battle_target_kind(who->action);
    if (kind == TARGET_OWN) {
        do slot = draw_standing(); while (slot < FIRST_ENEMY);
    } else if (kind == TARGET_OTHER) {
        if (battle.kind == KIND_3) slot = find_character(6);
        if (battle.kind == KIND_4)
            for (i = 0; i != 3 && slot == NO_MATCH; i++) slot = find_character(first_targets[i]);
        if (slot == NO_MATCH) slot = find_character(7);
        if (slot == NO_MATCH)
            do slot = draw_standing(); while (slot >= FIRST_ENEMY);
    } else {
        slot = battle.target;
    }
    battle.target = who->target = slot;
}

static void load_item(uint8_t item) {
    pack_read(ASSET_ITEMS, 0, (uint16_t)item * sizeof(item_t), &used, sizeof(item_t));
}

// Prepares a PSI if the actor knows it and can use it now.
static uint8_t try_psi(uint8_t number) {
    fighter_t *who = actor();
    if (!(MEMBER(battle.actor)->psi[number >> 3] & FLAG_BIT(number))) return 0;
    load_item(ITEM_PSI + number);
    who->action = used.battle_action;
    battle.amount = used.price >> 8;
    if (who->pp < battle.amount || (who->flags & FIGHTER_BLOCKED)) return 0;
    who->target = battle.target;
    return 1;
}

// Slot in the bag, or BAG
static uint8_t find_food(uint8_t slot) {
    const uint8_t *bag = MEMBER(slot)->bag;
    uint8_t i;
    for (i = 0; i != BAG; i++) {
        if (!bag[i]) continue;
        load_item(bag[i]);
        if (used.flags & FLAG_EDIBLE) break;
    }
    return i;
}

static uint8_t cure_someone(void) {
    uint8_t condition, i;
    for (i = 0; i != FIRST_ENEMY; i++) {
        battle.target = i;
        condition = fighters[i].condition;
        if (!stands(i) || ACTS_ALONE(fighters + i) || !(condition & CONDITION_UNABLE)) continue;
        if ((condition & CONDITION_PARALYSED) && try_psi(0x11)) return 1;
        if ((condition & (CONDITION_PARALYSED | CONDITION_ASLEEP)) && try_psi(0x13)) return 1;
        return try_psi(0x12);
    }
    return 0;
}

static uint8_t heal_someone(void) {
    uint8_t i, food;
    for (i = 0; i != FIRST_ENEMY; i++)
        if (stands(i) && !ACTS_ALONE(fighters + i) && is_weak(i)) break;
    if (i == FIRST_ENEMY) return 0;
    for (i = 0; i != FIRST_ENEMY; i++)
        if (stands(i) && is_weak(i)) battle.target = i;
    if (try_psi(0x0A) || try_psi(0x09) || try_psi(0x08)) return 1;
    food = find_food(battle.actor);
    if (food == BAG || used.battle_action == 0x7C || used.battle_action == 0x84) return 0;
    USED_SLOT(actor()) = food;
    actor()->action = used.battle_action;
    actor()->target = battle.target;
    return 1;
}

static void choose_automatically(void) {
    uint8_t i;
    for (i = 0; i != FIRST_ENEMY; i++) {
        battle.target = i;
        if (!fighters[i].present || ACTS_ALONE(fighters + i) || stands(i)) continue;
        if (try_psi(0x14)) return;
        break;
    }
    if (heal_someone() || cure_someone()) return;
    actor()->action = ACTION_FIGHT;
    do i = roll() >> 5 | FIRST_ENEMY; while (!stands(i));
    actor()->target = i;
}

static uint8_t may_choose(uint8_t slot) {
    return fighters[slot].present && !(fighters[slot].condition & CONDITION_NO_CHOICE)
        && !(fighters[slot].flags & FIGHTER_ROPED);
}

static void choose(void) {
    fighter_t *who;
    uint8_t slot = 0;
    if (joypad() & J_B) battle.automatic = 0;
    while (slot != FIGHTERS) {
        battle.actor = slot;
        who = actor();
        who->action = ACTION_NONE;
        who->flags &= ~FIGHTER_GUARD;
        if (!may_choose(slot++)) continue;
        if (slot > FIRST_ENEMY) {
            choose_for_enemy();
        } else if (battle.automatic || ACTS_ALONE(who)) {
            choose_automatically();
        } else if (!battle_choose()) { // back to the member before
            slot = battle.actor;
            while (slot && !(may_choose(--slot) && !ACTS_ALONE(fighters + slot))) {}
            continue;
        } else if (battle.automatic) {
            choose_automatically();
        }
        if (who->action == ACTION_GUARD || who->action == ACTION_GUARD_2)
            who->flags |= FIGHTER_GUARD;
    }
}

// Changing fighters

static void raise(uint16_t *value, uint16_t amount, uint16_t limit) {
    uint16_t to = *value + amount;
    if (to < amount || to > limit) to = limit;
    if (to > *value) *value = to;
}

static void lower(uint16_t *value, uint16_t amount) {
    uint16_t to = *value > amount ? *value - amount : 1;
    if (to < *value) *value = to;
}

static void heal_fully(void) {
    battle.amount = 0xFFFF;
    raise(&target()->hp, HEALING, base(battle.target, AT_HP));
}

static void lose_item(uint8_t slot, uint8_t from) {
    uint8_t *bag = MEMBER(slot)->bag;
    for (; from != BAG - 1; from++) bag[from] = bag[from + 1];
    bag[BAG - 1] = NO_ITEM;
}

void battle_earn(uint8_t slot, uint32_t experience) BANKED {
    uint8_t *to = MEMBER(slot)->experience;
    experience += to[0] | (uint32_t)to[1] << 8 | (uint32_t)to[2] << 16;
    if (experience > 0xFFFFFF) experience = 0xFFFFFF;
    to[0] = (uint8_t)experience;
    to[1] = (uint8_t)(experience >> 8);
    to[2] = (uint8_t)(experience >> 16);
}

static void faint(uint8_t slot) {
    fighter_t *who = fighters + slot;
    who->hp = 0;
    who->condition = CONDITION_FAINTED;
    if (slot < FIRST_ENEMY) {
        battle_cue(CUE_FAINT);
        return;
    }
    who->present = 0;
    battle.experience = (battle.experience + record_word(slot, ENEMY_EXPERIENCE)) & 0xFFFFFF;
    battle.money += record_word(slot, ENEMY_MONEY);
    if (record_byte(slot, ENEMY_ITEM)) battle.drop = record_byte(slot, ENEMY_ITEM);
    sound_play(SOUND_BEATEN);
    battle_draw();
}

static void beat(uint8_t slot) {
    uint8_t last = 0, old_actor = battle.actor, old_target = battle.target;
    uint16_t old_pc = pc;
    if (slot < FIRST_ENEMY) {
        if (CHARACTER_OF(fighters + slot) == 6) {
            battle.kind = KIND_NORMAL;
            last = 0x88;
        }
    } else {
        last = record_byte(slot, AT_OFFENSE + 1) >> 2 & 7;
        last = last == 1 ? 0x19 : last == 2 ? 0x1A : 0;
    }
    if (last) {
        battle.actor = slot;
        act(last);
        pc = old_pc;
        battle.actor = old_actor;
        battle.target = slot = old_target;
    } else {
        faint(slot);
    }
    if (slot < FIRST_ENEMY) {
        if (CHARACTER_OF(fighters + slot) != 6) say(MESSAGE_MEMBER_BEATEN);
    } else if (battle.kind != KIND_SONG) {
        say(MESSAGE_BEATEN + (record_byte(slot, AT_DEFENSE + 1) >> 2 & 7));
    }
}

static uint16_t resist(uint16_t amount, uint8_t slot) {
    if (fighters[slot].resistance & battle.element) {
        amount >>= 1;
        if (!amount) amount = 1;
    }
    battle.element = 0;
    return amount;
}

static void hurt(void) {
    uint8_t slot = battle.target, old_target = battle.target, beaten;
    uint16_t amount = vary_amount();
    fighter_t *who = fighters + slot;
    if (who->flags & FIGHTER_REFLECTS) {
        say(MESSAGE_REFLECTED);
        battle.target = slot = battle.actor;
        who = fighters + slot;
    }
    if (who->flags & FIGHTER_SHIELD) amount >>= 1;
    if (who->flags & FIGHTER_GUARD) amount >>= 1;
    amount = resist(amount, slot);
    if (!amount) amount = 1;
    battle.shown = amount;
    say(MESSAGE_DAMAGE);
    if ((battle.kind == KIND_3 || !is_character_6()) && !cannot_be_hurt()) {
        beaten = who->hp <= amount;
        who->hp -= amount; // may wrap: a last blow that hits itself doesn't count
        if (beaten) {
            beat(slot);
            battle.target = old_target;
            return;
        }
    }
    if ((who->condition & (CONDITION_CONFUSED | CONDITION_LOST)) && !(roll() & 0xC0)) {
        who->condition &= ~(CONDITION_CONFUSED | CONDITION_LOST);
        say(MESSAGE_NOT_CONFUSED);
    }
    if ((who->condition & CONDITION_ASLEEP) && !(roll() & 0xC0)) {
        who->condition &= ~CONDITION_ASLEEP;
        say(MESSAGE_WOKE);
    }
    battle.target = old_target;
}

static void hurt_in_vain(void) {
    battle.amount = roll() & (CHARACTER_OF(actor()) == 6 ? 63 : 3);
    hurt();
}

static void no_effect(void) {
    say(MESSAGE_NO_EFFECT);
}

static uint8_t overcomes(uint8_t guard) {
    uint8_t wisdom = actor()->wisdom, chance;
    guard >>= 1;
    chance = guard >= wisdom ? 0 : (uint8_t)(((uint16_t)(uint8_t)(wisdom - guard) << 8) / wisdom);
    return roll() < chance;
}

static void say_better(uint8_t message) {
    battle_cue(CUE_BETTER);
    say(message);
}

// Sets a bit, or reports that it was set already.
static uint8_t set(uint8_t *bits, uint8_t bit, uint8_t message) {
    if (*bits & bit) {
        no_effect();
        return 0;
    }
    *bits |= bit;
    if (message == MESSAGE_SHIELDED || message == MESSAGE_REFLECTING) battle_cue(CUE_BETTER);
    say(message);
    return 1;
}

static void clear(uint8_t *bits, uint8_t bit, uint8_t message) {
    if (!(*bits & bit)) {
        no_effect();
        return;
    }
    *bits &= ~bit;
    battle_cue(message == MESSAGE_SHIELD_GONE ? CUE_HIT : CUE_BETTER);
    say(message);
}

static void sing(void) {
    uint8_t i;
    battle_sing(battle.kind == KIND_SONG ? battle.speech - MESSAGE_SPEECH_END + 2 : 2);
    if (battle.kind == KIND_SONG) say(battle.speech);
    music_play(battle_group.song);
    if (battle.kind != KIND_SONG) return;
    if (battle.speech + 1 != MESSAGE_DEFEAT) {
        battle.speech++;
        return;
    }
    for (i = 0; i != 3; i++) battle_rage((roll() & 3) + 1);
    music_play(NO_SONG);
    battle_wait(LONG_WAIT);
    for (battle.speech = MESSAGE_DEFEAT; battle.speech != MESSAGE_DEFEAT + 3; battle.speech++)
        say(battle.speech);
    battle.speech--;
    beat(FIRST_ENEMY);
}

static void raise_by_base(uint16_t *value, uint8_t offset, uint8_t message) {
    uint16_t start = base(battle.target, offset), before = *value;
    raise(value, vary(start), start << 1);
    battle.shown = *value - before;
    if (!message) return;
    battle_cue(CUE_STRONGER);
    say(message);
}

static void change(uint16_t *value, uint16_t before, uint8_t message) {
    if (message == MESSAGE_HP_UP || message == MESSAGE_PP_UP) battle_cue(CUE_BETTER);
    battle.shown = *value > before ? *value - before : before - *value;
    say(message);
}

static void effect(uint8_t number) {
    fighter_t *who = target(), *user = actor();
    uint8_t *conditions = &who->condition, *flags = &who->flags;
    uint8_t slot = battle.target, a, b;
    uint16_t amount, before;
    switch (number) {
        case 0x00:
            before = who->hp;
            raise(&who->hp, vary_amount(), base(slot, AT_HP));
            change(&who->hp, before, MESSAGE_HP_UP);
            return;
        case 0x01:
            before = who->pp;
            raise(&who->pp, vary_amount(), base(slot, AT_PP));
            change(&who->pp, before, MESSAGE_PP_UP);
            return;
        case 0x02:
            a = (uint8_t)vary_amount();
            b = who->speed;
            a = (uint8_t)(a + b) < a ? 0xFF : a + b;
            if (a > (uint8_t)(record_byte(slot, AT_SPEED) << 1)) a = record_byte(slot, AT_SPEED) << 1;
            if (a > b) who->speed = a;
            battle.shown = who->speed - b;
            battle_cue(CUE_STRONGER);
            say(MESSAGE_SPEED_UP);
            return;
        case 0x03: raise_by_base(&who->offense, AT_OFFENSE, MESSAGE_OFFENSE_UP); return;
        case 0x04: raise_by_base(&who->defense, AT_DEFENSE, MESSAGE_DEFENSE_UP); return;
        case 0x05:
            before = who->hp;
            heal_fully();
            change(&who->hp, before, MESSAGE_HP_UP);
            return;
        case 0x06:
            if (battle.kind < KIND_FINAL && cannot_be_hurt()) hurt_in_vain();
            else hurt();
            return;
        case 0x07:
            before = who->defense;
            lower(&who->defense, resist(vary_amount(), slot));
            change(&who->defense, before, MESSAGE_DEFENSE_DOWN);
            return;
        case 0x08:
            a = (uint8_t)vary_amount();
            b = who->fight;
            if (b > 1) who->fight = b > a ? b - a : 1;
            battle.shown = (uint8_t)(b - who->fight);
            say(MESSAGE_FIGHT_DOWN);
            return;
        case 0x09:
            if (cannot_be_hurt() || is_character_6()) hurt_in_vain();
            else beat(slot);
            return;
        case 0x0A:
            if (cannot_be_hurt() || is_character_6()) break;
            a = (roll() & 3) + 1;
            if (a >= who->hp) break;
            who->hp = a;
            say(MESSAGE_CRITICAL_STATE);
            return;
        case 0x0B:
            before = who->offense;
            lower(&who->offense, vary(base(slot, AT_OFFENSE) >> 1));
            change(&who->offense, before, MESSAGE_OFFENSE_DOWN);
            return;
        case 0x0C:
            before = who->defense;
            lower(&who->defense, vary(base(slot, AT_DEFENSE) >> 1));
            change(&who->defense, before, MESSAGE_DEFENSE_DOWN);
            return;
        case 0x0D:
            amount = vary_amount();
            if (slot < FIRST_ENEMY) battle_earn(slot, amount);
            say_better(MESSAGE_EXPERIENCE);
            return;
        case 0x0E: faint(battle.actor); return;
        case 0x0F:
            amount = vary_amount();
            a = user->hp <= amount;
            user->hp -= amount;
            if (a) beat(battle.actor);
            return;
        case 0x10:
            before = user->offense;
            raise(&user->offense, vary_amount(), base(battle.actor, AT_OFFENSE) << 1);
            change(&user->offense, before, MESSAGE_APPROACHED);
            return;
        case 0x11:
            before = who->offense;
            raise(&who->offense, vary_amount(), base(slot, AT_OFFENSE) << 1);
            change(&who->offense, before, MESSAGE_OFFENSE_UP);
            return;
        case 0x12:
            if (cannot_be_hurt() || !overcomes(who->strength)) break;
            set(flags, FIGHTER_BLINDED, MESSAGE_BLINDED);
            return;
        case 0x13:
            if (cannot_be_hurt() || !overcomes(who->strength)) break;
            set(conditions, CONDITION_POISON, MESSAGE_POISONED);
            return;
        case 0x14: case 0x15:
            if (cannot_be_hurt() || is_character_6() || !overcomes(who->force)) break;
            if (number == 0x14) set(conditions, CONDITION_CONFUSED, MESSAGE_CONFUSED);
            else set(conditions, CONDITION_ASLEEP, MESSAGE_ASLEEP);
            return;
        case 0x16:
            if (cannot_be_hurt() || is_character_6() || !overcomes(who->strength)) break;
            set(conditions, CONDITION_PARALYSED, MESSAGE_PARALYSED);
            return;
        case 0x17:
            if (cannot_be_hurt() || !record_word(slot, AT_PP)) break;
            set(flags, FIGHTER_BLOCKED, MESSAGE_BLOCKED);
            return;
        case 0x18: *flags |= FIGHTER_GUARD; return;
        case 0x19: set(flags, FIGHTER_SHIELD, MESSAGE_SHIELDED); return;
        case 0x1A:
            if (battle.kind >= KIND_2) break;
            set(flags, FIGHTER_REFLECTS, MESSAGE_REFLECTING);
            return;
        case 0x1B:
            if (cannot_be_hurt() || is_character_6()) break;
            set(flags, FIGHTER_ROPED, MESSAGE_BOUND);
            return;
        case 0x1C:
            if (cannot_be_hurt() || is_character_6()) break;
            if (set(conditions, CONDITION_STONE, MESSAGE_STONE))
                raise_by_base(&who->defense, AT_DEFENSE, 0);
            return;
        case 0x1D:
            if (CHARACTER_OF(who) == 1 && !(*flags & FIGHTER_ASTHMA)) {
                *flags |= FIGHTER_ASTHMA;
                say(MESSAGE_HAS_ASTHMA);
            }
            return;
        case 0x1E:
            if (!overcomes(who->force)) break;
            set(conditions, CONDITION_LOST, MESSAGE_DREAMS);
            return;
        case 0x1F: clear(conditions, CONDITION_POISON, MESSAGE_POISON_GONE); return;
        case 0x20: clear(conditions, CONDITION_ASLEEP, MESSAGE_WOKE); return;
        case 0x21: clear(conditions, CONDITION_PARALYSED, MESSAGE_CAN_MOVE); return;
        case 0x22: clear(flags, FIGHTER_ASTHMA, MESSAGE_ASTHMA_GONE); return;
        case 0x23: clear(conditions, CONDITION_CONFUSED | CONDITION_LOST, MESSAGE_SENSES); return;
        case 0x24: clear(flags, FIGHTER_SHIELD, MESSAGE_SHIELD_GONE); return;
        case 0x25:
            if (!(*conditions & CONDITION_FAINTED)) break;
            *conditions = 0;
            heal_fully();
            say_better(MESSAGE_REVIVED);
            return;
        case 0x26: clear(conditions, CONDITION_STONE, MESSAGE_STONE_GONE); return;
        case 0x27:
            if (!who->pp) break;
            amount = battle.shown = who->pp < 10 ? who->pp : 10;
            who->pp -= amount;
            say(MESSAGE_PP_TAKEN);
            before = user->pp;
            raise(&user->pp, amount, base(battle.actor, AT_PP));
            battle.target = battle.actor;
            change(&user->pp, before, MESSAGE_PP_UP);
            return;
        case 0x28:
            a = slot < FIRST_ENEMY ? find_food(slot) : BAG;
            if (a == BAG) {
                say(MESSAGE_READY);
                return;
            }
            battle.item = MEMBER(slot)->bag[a];
            lose_item(slot, a);
            say(MESSAGE_STOLEN);
            return;
        case 0x29: sing(); return;
        case 0x2A:
            if (*conditions & CONDITION_CONFUSED) return;
            *conditions |= CONDITION_CONFUSED;
            say(MESSAGE_CONFUSED);
            return;
        default: return;
    }
    no_effect();
}

// Action scripts

static uint8_t advantage(uint8_t a, uint8_t b) {
    uint8_t half = (uint16_t)(256 + a - b) >> 1;
    return half > 102 ? half - 102 : 0;
}

static uint8_t carries_badge(void) {
    const uint8_t *bag = MEMBER(battle.target)->bag;
    uint8_t i;
    for (i = 0; i != BAG; i++)
        if (bag[i] == ITEM_BADGE) return 1;
    return 0;
}

static uint8_t condition(uint8_t number) {
    const fighter_t *who = target(), *user = actor();
    uint8_t value;
    switch (number) {
        case 0x0: return stands(battle.actor) && stands(battle.target);
        case 0x1:
            if (battle.tank || (who->condition & (CONDITION_UNABLE ^ CONDITION_FAINTED))
                || (who->flags & FIGHTER_BLINDED)) return 1;
            value = advantage(who->fight, user->fight);
            return value < roll();
        case 0x2:
            if (cannot_be_hurt()) return 0;
            value = advantage(user->fight, who->fight);
            return roll() < value;
        case 0x3: return (user->flags & FIGHTER_BLINDED) && !(roll() & 0x80);
        case 0x4: return battle.actor < FIRST_ENEMY && battle.tank;
        case 0x5:
            return battle.target < FIRST_ENEMY && carries_badge();
        case 0x6: return stands(battle.target);
        case 0x7: return (who->resistance & 0x81) == 1;
        case 0x8: return !(roll() & 0x80);
        case 0x9: return who->resistance & 0x80;
        case 0xA: return who->resistance & 0x04;
        case 0xB: return battle.scripted;
        case 0xC: return ACTS_ALONE(who);
        default: return battle.kind >= KIND_FINAL;
    }
}

static void aim(uint8_t how) {
    uint8_t slot = battle.actor, own = slot & FIRST_ENEMY;
    uint8_t confused = fighters[slot].condition & CONDITION_CONFUSED;
    switch (how) {
        case 1: battle.target = confused ? draw_standing() : fighters[slot].target; break;
        case 2: battle.target = confused && (roll() & 0x80) ? own : own ^ FIRST_ENEMY; break;
        case 3: battle.target = confused && (roll() & 0x80) ? own ^ FIRST_ENEMY : own; break;
        case 4: battle.target = slot; break;
        case 5: battle.target = own; break;
        case 6: battle.target = (battle.target + 1) & (FIGHTERS - 1); break;
    }
}

static void check(void) {
    fighter_t *who = target();
    say(MESSAGE_CHECKED);
    if (battle.kind == KIND_2) { say(MESSAGE_CHECK_2); return; }
    if (battle.kind == KIND_3) { say(MESSAGE_CHECK_3); return; }
    if (battle.kind == KIND_4) { say(MESSAGE_CHECK_4); return; }
    if (battle.kind >= KIND_FINAL) { say(MESSAGE_VOICE); return; }
    if (battle.target < FIRST_ENEMY) { say(MESSAGE_CHECK_FAILS); return; }
    battle.shown = who->offense;
    battle.shown2 = who->defense;
    say(MESSAGE_OFFENSE_IS);
    say(MESSAGE_DEFENSE_IS);
    if (who->resistance & 0x40) say(MESSAGE_RESISTS_FIRE);
    if (who->resistance & 0x20) say(MESSAGE_RESISTS_FREEZE);
    if (who->resistance & 0x10) say(MESSAGE_RESISTS_THUNDER);
    if ((who->resistance & 0x81) == 1) say(MESSAGE_FEARS_SPRAY);
    say(MESSAGE_ENEMY);
}

static void instruct(uint8_t what, uint8_t value) {
    uint16_t offense = actor()->offense, defense = target()->defense;
    switch (what) {
        case 0x0:
            if (battle.kind == KIND_DUEL) offense = (roll() & 7) | 4;
            else if (offense >= defense) offense -= defense >> 1;
            else offense = offense * 3 > defense ? (offense * 3 - defense) >> 2 : 0;
            battle.amount = offense ? offense : 1;
            return;
        case 0x1: battle.amount = battle.kind == KIND_DUEL ? (roll() & 15) | 8 : offense; return;
        case 0x2: battle.amount = value; return;
        case 0x3:
            if (battle.kind != KIND_FINAL) return;
            say(battle.speech);
            if (++battle.speech == MESSAGE_SPEECH_END) battle.kind = KIND_SONG;
            return;
        case 0x4: battle.element |= value; return;
        case 0x5: check(); return;
        case 0x6: battle_cue(battle.actor < FIRST_ENEMY ? CUE_ATTACK : CUE_ENEMY_ATTACK); return;
        case 0x7: next_cue = value; return;
        case 0x9: battle_cue(value); return;
        case 0x8: say(value); return;
    }
}

static uint8_t call_help(void) {
    uint8_t slot;
    fighter_t *who;
    for (slot = FIRST_ENEMY; slot != FIGHTERS; slot++) {
        who = fighters + slot;
        if (slot == battle.actor || !(who->flags & FIGHTER_WAITING)) continue;
        battle.target = slot;
        who->flags &= ~FIGHTER_WAITING;
        who->action = ACTION_NONE;
        who->present = actor()->present;
        battle_draw();
        say(MESSAGE_JOINED);
        return 1;
    }
    return 0;
}

// Returns 0 if the script ends because the actor can't pay.
static uint8_t pay_psi(uint8_t number) {
    fighter_t *who = actor();
    uint16_t cost;
    battle.item = number | ITEM_PSI;
    load_item(battle.item);
    cost = battle.amount = used.price >> 8;
    say(MESSAGE_TRIED);
    if (who->flags & FIGHTER_BLOCKED) {
        say(MESSAGE_PSI_BLOCKED);
        return 0;
    }
    if (who->pp < cost) {
        say(MESSAGE_NO_PP);
        return 0;
    }
    who->pp -= cost;
    battle_status();
    battle_cue(next_cue);
    return 1;
}

static void wear(uint8_t how) {
    uint8_t message;
    if (battle.actor >= FIRST_ENEMY) return;
    if (how == 2) {
        if (--state.herbs) return;
        message = MESSAGE_BAG_EMPTY;
    } else {
        if (roll() & 0xE0) return;
        message = how ? MESSAGE_ITEM_STONE : MESSAGE_BROKE;
    }
    lose_item(battle.actor, USED_SLOT(actor()));
    say(message);
}

static uint8_t next(void) {
    return byte(pc++ - ACTIONS_ADDRESS + DATA_ACTIONS);
}

static uint16_t next16(void) {
    uint8_t low = next();
    return low | (uint16_t)next() << 8;
}

static void run(uint16_t start) {
    uint8_t op, how, i, value;
    uint16_t to;
    pc = start;
    while (1) {
        op = next();
        how = op & 15;
        switch (op >> 4) {
            case 0x0: return;
            case 0x1:
                switch (how) {
                    case 0x1:
                        if (battle.target >= FIRST_ENEMY) {
                            target()->present = 0;
                            battle_draw();
                        } else {
                            battle.result = FLED;
                        }
                        break;
                    case 0x4: say(MESSAGE_CALLS); if (!call_help()) say(MESSAGE_NOBODY_CAME); break;
                    case 0x5: say(MESSAGE_SOWS); if (!call_help()) say(MESSAGE_SILENCE); break;
                    case 0x6: battle.result = ENDED; break;
                    case 0x0: break;
                    default: battle_show(how);
                }
                break;
            case 0x2: if (!pay_psi(next())) return; break;
            case 0x3:
                battle.item = next();
                if (how == 1 && battle.actor < FIRST_ENEMY)
                    lose_item(battle.actor, USED_SLOT(actor()));
                say(MESSAGE_USED);
                battle_cue(next_cue);
                break;
            case 0x4: effect(next()); break;
            case 0x5: aim(how); break;
            case 0x6: value = next(); instruct(how, value); break;
            case 0x7: case 0x8:
                to = next16();
                value = condition(how) != 0;
                if (value == (op < 0x80)) pc = to;
                break;
            case 0x9:
                to = next16();
                {
                    uint16_t back = pc;
                    run(to);
                    pc = back;
                }
                break;
            case 0xA: pc = next16(); break;
            case 0xB:
                to = pc;
                for (i = 0; i != how; i++) run(to);
                break;
            case 0xC: battle.item = next(); wear(how); break;
            default: return;
        }
    }
}

static void act(uint8_t action) {
    pc = ACTIONS_ADDRESS + ((uint16_t)action << 1);
    run(next16());
}

// Turns

static void take_turn(void) {
    fighter_t *who = actor();
    uint8_t condition = who->condition;
    if (!who->present || (condition & CONDITION_FAINTED)) return;
    if (condition & CONDITION_STONE) { say(MESSAGE_IS_STONE); return; }
    if (condition & CONDITION_PARALYSED) { say(MESSAGE_CANNOT_MOVE); return; }
    if (condition & CONDITION_ASLEEP) {
        if (roll() & 0xE0) { say(MESSAGE_IS_ASLEEP); return; }
        who->condition &= ~CONDITION_ASLEEP;
        battle.target = battle.actor;
        say(MESSAGE_AWAKE);
        return;
    }
    if (condition & CONDITION_LOST) { say(MESSAGE_IS_DREAMING); return; }
    if ((who->flags & FIGHTER_ASTHMA) && who->action != 0x76) { say(MESSAGE_ASTHMA); return; }
    if (who->flags & FIGHTER_ROPED) {
        if (roll() & 0xC0) { say(MESSAGE_ROPED); return; }
        who->flags &= ~FIGHTER_ROPED;
        say(MESSAGE_ROPE_GONE);
        return;
    }
    if (condition & CONDITION_CONFUSED) say(MESSAGE_IS_CONFUSED);
    act(who->action);
}

static uint8_t fastest(void) {
    uint8_t slot, best = 0, first = 0;
    uint16_t speed;
    for (slot = 0; slot != FIGHTERS; slot++) {
        if (fighters[slot].action == ACTION_DONE) continue;
        if (fighters[slot].action == ACTION_APPEAR) return slot;
        speed = vary(fighters[slot].speed);
        if (speed > 255) speed = 255;
        if ((uint8_t)speed >= best) {
            best = speed;
            first = slot;
        }
    }
    return first;
}

static uint8_t is_over(void) {
    uint8_t slot, any = 0;
    if (battle.result == FLED || battle.result == ENDED) return 1;
    for (slot = 0; slot != FIRST_ENEMY; slot++)
        if (fighters[slot].present && !ACTS_ALONE(fighters + slot)
            && !(fighters[slot].condition & 0xE0)) any = 1;
    if (!any) {
        for (slot = 0; slot != FIRST_ENEMY; slot++) fighters[slot].condition = CONDITION_FAINTED;
        if (battle.kind == KIND_4) {
            battle.result = LOST_STORY;
            battle_cue(CUE_STORY_LOST);
            say(MESSAGE_STORY_LOST);
        } else {
            battle.actor = 0;
            battle.result = LOST;
            say(MESSAGE_LOST);
        }
        return 1;
    }
    for (slot = FIRST_ENEMY; slot != FIGHTERS; slot++)
        if (fighters[slot].present) return battle.kind == KIND_DUEL && is_weak(0);
    if (battle.tank) say(MESSAGE_TANK_BROKEN);
    if (battle.kind == KIND_SONG) {
        for (slot = 0; slot != 3; slot++) {
            fighters[slot].condition = 0;
            if (fighters[slot].present) fighters[slot].hp = base(slot, AT_HP);
            battle_cue(CUE_BETTER);
            battle_status();
            battle_wait(20);
        }
        return 1;
    }
    battle.result = WON;
    music_play(SONG_WON);
    say(MESSAGE_WON);
    return 1;
}

// All turns of a round. Returns whether the battle goes on.
static uint8_t take_turns(void) {
    uint8_t left;
    battle.actor = 0;
    if (is_over()) return 0;
    for (left = FIGHTERS; left; left--) {
        battle.actor = fastest();
        take_turn();
        actor()->action = ACTION_DONE;
        battle_status();
        if (is_over()) return 0;
    }
    if (--battle.rounds) return 1;
    if (battle.kind != KIND_DUEL) say(MESSAGE_LINGERS);
    return 0;
}

void battle_fight(void) BANKED {
    while (take_turns()) choose();
}

// Beginning

#define LONGEST_WAIT 2 // steps of the odds that a battle just before adds
#define AREAS 64

uint8_t battle_meet(uint8_t objects) BANKED {
    static uint8_t before; // battles since the last quiet area
    uint8_t what, number, rate;
    if (!data.length) pack_find(ASSET_BATTLE, 0, &data);
    what = byte(DATA_AREAS + (objects & (AREAS - 1)));
    if (!what) {
        before = 0;
        return 0;
    }
    if (!(what & 7)) what = state.story[(what >> 3) & 3];
    rate = (what & 7) + before;
    if (rate > 8) rate = 8;
    battle.random ^= DIV_REG;
    if (roll() >= byte(DATA_RATES + rate)) return 0;
    if (before != LONGEST_WAIT) before++;
    do number = byte(DATA_LISTS + ((uint16_t)(what & 0xF8) << 1) + (roll() >> 4));
    while (!number);
    if (state.repel && byte(DATA_REPEL + number) < state.characters[0].level) {
        state.repel--;
        return 0;
    }
    return number;
}

void battle_prepare(uint8_t number) BANKED {
    uint8_t slot, i;
    uint16_t random;
    fighter_t *who = fighters;
    const character_t *member;
    if (!data.length) pack_find(ASSET_BATTLE, 0, &data);
    memset(fighters, 0, sizeof(fighters));
    slot = battle.scripted;
    i = battle.tank;
    random = battle.random ^ DIV_REG;
    memset(&battle, 0, sizeof(battle));
    battle.random = random;
    battle.scripted = slot;
    battle.tank = i;
    pack_read(ASSET_BATTLE, 0, DATA_GROUPS + (uint16_t)number * GROUP_SIZE, &battle_group,
              GROUP_SIZE);
    battle.kind = battle_group.kind;
    for (slot = 0; slot != FIRST_ENEMY; slot++, who++) {
        if (!state.party[slot] || (slot && battle.kind == KIND_DUEL)) continue;
        member = MEMBER(slot);
        memcpy(who, member, 0x10); // the same layout, but for current HP and PP
        who->present = 1;
        who->hp = member->hp;
        who->pp = member->pp;
        CHARACTER_OF(who) = state.party[slot];
        if (battle.tank) who->flags = FIGHTER_REFLECTS;
    }
    for (i = 0; slot != FIGHTERS; slot++, who++, i++) {
        if (battle_group.places[i].enemy == NOBODY) continue;
        pack_read(ASSET_BATTLE, 0, (uint16_t)battle_group.places[i].enemy << 5, who, 0x18);
        who->hp &= 1023;
        who->pp &= 1023;
        who->offense &= 1023;
        who->defense &= 1023;
        who->enemy = battle_group.places[i].enemy;
        who->letter = battle_group.places[i].letter & 7;
        who->present = 1;
        who->action = ACTION_APPEAR;
        if (battle_group.places[i].letter & 0x80) {
            who->present = 0;
            who->action = ACTION_NONE;
            who->flags = FIGHTER_WAITING;
        }
    }
    if (battle.tank) battle.kind = KIND_NORMAL;
    if (battle.kind == KIND_DUEL) {
        fighters[FIRST_ENEMY].hp = 0xFFFF;
        battle.rounds = 4;
    }
    if (battle.kind == KIND_FINAL) {
        battle.speech = MESSAGE_SPEECH;
        fighters[FIRST_ENEMY].speed = fighters[0].speed;
    }
}
