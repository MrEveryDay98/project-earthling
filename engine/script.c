#pragma bank 2
// Script interpreter. The bytecode is the source game's own, see
// docs/objects-format.md. An instruction that needs something the engine lacks
// (battles, cutscene movement...) ends the script there.
#include "script.h"

#include <string.h>

#include "actors.h"
#include "battle.h"
#include "effects.h"
#include "menu.h"
#include "motion.h"
#include "music.h"
#include "pack.h"
#include "party.h"
#include "screens.h"
#include "state.h"
#include "title.h"

#define MAX_CALLS 4
#define MELODIES 0x24 // the first of eight songs

#define EVENT_TRIGGER 0x40

#define SILENCE 0x3F
#define SONG_NIGHT 0x20
#define NIGHT 216 // frames
#define NIGHT_AFTER_TEXT 60
#define NIGHT_AFTER_WARP 90

#define MAX_ACCOUNT 0xFFFFFFul // as many bytes as the source game has for it

#define PSI_TELEPORT 0x20 // its bit in the first byte
#define FIRST_TICKET 0x90 // the first item that stands for a train ride

#define MESSAGE_YES_NO 823
#define MESSAGE_GIFT_OPENED 921
#define MESSAGE_GIFT_CONTENTS 922
#define MESSAGE_GIFT_TAKEN 923
#define MESSAGE_BAG_FULL 925
#define MESSAGE_GIFT_EMPTY 929

#define ITEM_KEEP 0x80 // item flag: may not be sold
#define CHARACTER(number) (state.characters + (uint8_t)((number) - 1))
#define BAG_OF(number) (CHARACTER(number)->bag)

// Script state
uint16_t script_number;
uint8_t script_item_name[16];
uint8_t script_user = 1, script_target = 1;
static uint8_t item, member; // the selected item and character (numbers)
static uint8_t item_flags;
static uint8_t used; // on the object: the item or PSI
static uint8_t offers[4]; // in a shop
static asset_t code;
static uint16_t base;
static uint8_t pc; // offset from base
static uint16_t return_base[MAX_CALLS];
static uint8_t return_pc[MAX_CALLS];
static uint8_t calls;
static uint8_t running; // the actor whose script this is
static uint8_t triggered; // object to run next: slot + 1
static uint8_t warp;
static uint16_t warp_x, warp_y;
static uint8_t warp_facing, warp_song;
static uint8_t sparks; // have borrowed the actors' tiles
static uint8_t leaving; // how the picture goes, see effects.h
static uint8_t lost; // a battle

// Selecting an item also makes its price the number.
void script_select(uint8_t number) {
    item_t data;
    item = number;
    pack_read(ASSET_ITEMS, 0, (uint16_t)item * sizeof(item_t), &data, sizeof(item_t));
    script_number = data.price;
    item_flags = data.flags;
    memcpy(script_item_name, data.name, sizeof(script_item_name));
}

static uint8_t next(void) {
    return pack_byte(&code, base + pc++);
}

static uint16_t next16(void) {
    uint8_t low = next();
    return low | ((uint16_t)next() << 8);
}

// Slot of an item in a bag or in storage, or count.
uint8_t script_find(const uint8_t *slots, uint8_t count, uint8_t wanted) {
    uint8_t i;
    for (i = 0; i != count; i++)
        if (slots[i] == wanted) break;
    return i;
}

static uint8_t find_member(uint8_t character) {
    uint8_t i;
    for (i = 0; i != PARTY; i++)
        if (state.party[i] == character) break;
    return i;
}

uint8_t script_add(uint8_t *slots, uint8_t count, uint8_t what) {
    uint8_t i = script_find(slots, count, NO_ITEM);
    if (i == count) return 0;
    slots[i] = what;
    return 1;
}

void script_remove(uint8_t *slots, uint8_t count, uint8_t i) {
    for (count--; i != count; i++) slots[i] = slots[i + 1];
    slots[count] = NO_ITEM;
}

static uint8_t add(uint8_t *slots, uint8_t count) {
    return script_add(slots, count, item);
}

static uint8_t take(uint8_t *slots, uint8_t count) {
    uint8_t i = script_find(slots, count, item);
    if (i == count) return 0;
    script_remove(slots, count, i);
    return 1;
}

// Gives to the first member with room.
static uint8_t give_anyone(void) {
    uint8_t i;
    for (i = 0; i != PARTY && state.party[i]; i++) {
        member = state.party[i];
        if (add(BAG_OF(member), BAG)) return 1;
    }
    member = state.party[0];
    return 0;
}

static void rest(void) {
    uint8_t i;
    character_t *who;
    for (i = 0; i != PARTY && state.party[i]; i++) {
        who = MEMBER(i);
        if (who->condition & CONDITION_FAINTED) continue;
        who->hp = who->max_hp;
        who->pp = who->max_pp;
    }
}

static void wait(uint8_t frames) {
    while (frames--) vsync();
}

// Everybody sleeps, in the dark. Pressing B ends it.
static void sleep(void) {
    uint8_t i, keys = 0xFF, before;
    rest();
    music_play(SONG_NIGHT);
    for (i = NIGHT; i; i--) {
        vsync();
        before = keys;
        keys = joypad();
        if (keys & ~before & J_B) break;
    }
    music_play(state.song);
}

// The same in the middle of a conversation, which goes on in an empty window.
static void stay_the_night(void) {
    wait(NIGHT_AFTER_TEXT);
    effect_leave(LEAVE_PLAIN);
    HIDE_WIN;
    dialogue_clear();
    sleep();
    world_return();
    dialogue_close_menu(); // brings the window back
    dialogue_unread = 1;
    SHOW_WIN;
}

// Keeps a character's weapon until later.
static uint8_t disarm(character_t *who) {
    item_t data;
    uint8_t weapon = who->equipment[0];
    if (!weapon) return 0;
    pack_read(ASSET_ITEMS, 0, (uint16_t)weapon * sizeof(item_t), &data, sizeof(item_t));
    who->offense -= data.equipment & 63;
    who->equipment[0] = NO_ITEM;
    state.kept_weapon = weapon;
    return 1;
}

// Shows who is in the party now, also while a message is open.
static void show_party(void) {
    motion_party();
    actors_draw();
    if (dialogue_is_open()) actors_hide_below((16 - DIALOGUE_ROWS) << 3);
    vsync();
}

static uint8_t join(uint8_t character) {
    uint8_t i = find_member(0);
    if (i == PARTY) return 0;
    state.party[i] = character;
    show_party();
    return 1;
}

static uint8_t leave(uint8_t character) {
    uint8_t i = find_member(character);
    if (i == PARTY) return 0;
    script_remove(state.party, PARTY, i);
    show_party();
    return 1;
}

// Lets the player pick one of some items. Returns whether they did.
static uint8_t pick(const uint8_t *items, uint8_t count, uint8_t prices) {
    uint8_t i = menu_items(items, count, prices);
    if (i == MENU_CANCEL) return 0;
    script_select(items[i]);
    return 1;
}

static uint8_t pick_member(void) {
    uint8_t i = menu_party();
    if (i == MENU_CANCEL) return 0;
    member = state.party[i];
    return 1;
}

static void finish(void) {
    dialogue_close();
    actors_refresh();
}

void script_open_gift(uint8_t number) BANKED {
    actor_t *actor = actor_get(number);
    uint16_t flag = actor->r.script;
    if (!gift_flag(flag)) {
        actor->walk_frame = 1; // the open picture
        actors_redraw();
        dialogue_show(MESSAGE_GIFT_OPENED);
        sound_play(SOUND_OPEN);
        script_select(actor->r.start);
        if (item != NO_ITEM) {
            dialogue_show(MESSAGE_GIFT_CONTENTS);
            if (!give_anyone()) {
                dialogue_show(MESSAGE_BAG_FULL);
                finish(); // shuts it again
                return;
            }
        }
        state.gift_flags[(uint8_t)(flag >> 3)] |= FLAG_BIT(flag);
        if (item != NO_ITEM) {
            dialogue_show(MESSAGE_GIFT_TAKEN);
            sound_play(SOUND_RECEIVE);
            finish();
            return;
        }
    }
    dialogue_show(MESSAGE_GIFT_EMPTY);
    finish();
}

void script_travel(uint16_t x, uint16_t y) {
    warp = 1;
    warp_x = x >> 6;
    warp_song = (uint8_t)x & 63;
    warp_y = y >> 6;
    warp_facing = (uint8_t)y & 7;
}

// Executes until the end of the script, or until its actor starts walking.
static void execute(const actor_t *actor, uint8_t event, uint8_t player_facing) {
    uint8_t op, a, i, fail;
    character_t *who;
    uint16_t value, place[2];
    while (1) {
        op = next();
        fail = 0; // whether to take the jump that ends the instruction
        switch (op) {
            case 0x01: pc = next(); if (!pc) return; continue;
            case 0x02:
                if (calls == MAX_CALLS) return;
                value = next16() & 0x1FFF;
                a = next();
                return_base[calls] = base;
                return_pc[calls++] = pc;
                base = value;
                pc = a;
                continue;
            case 0x03:
                if (!calls) return;
                base = return_base[--calls];
                pc = return_pc[calls];
                continue;
            case 0x04:
                a = next();
                if (state.song >= MELODIES && state.song < MELODIES + 8) effect_melody(a);
                else wait(a);
                continue;
            case 0x05: case 0x06: // presence, see actors_refresh()
                pc++;
                continue;
            case 0x5A: world_music(next()); continue;
            case 0x5B: sound_play(SOUND_NOISE + next()); continue;
            case 0x5C: sound_play(SOUND_PULSE + next()); continue;
            case 0x5D: sound_play(SOUND_TRIANGLE + next()); continue;
            case 0x1F: dialogue_show_cash(); continue;
            case 0x17: a = next(); state.story[a & 3] = next(); continue;
            case 0x08: script_target = member; dialogue_show(next16()); continue;
            case 0x09: fail = dialogue_choose(MESSAGE_YES_NO) != 0; break;
            case 0x37:
                a = dialogue_choose(next16());
                if (a == 0) { pc += 2; continue; }
                if (a == 2) pc++;
                pc = next();
                if (!pc) return;
                continue;

            case EVENT_TALK: case EVENT_CHECK: case EVENT_TOUCH: case EVENT_TRIGGER:
            case 0x34: fail = op != event; break;
            case EVENT_PSI: case EVENT_ITEM: fail = next() != used || op != event; break;

            case 0x10: a = next(); state.event_flags[a >> 3] |= FLAG_BIT(a); continue;
            case 0x11: a = next(); state.event_flags[a >> 3] &= ~FLAG_BIT(a); continue;
            case 0x12: fail = !event_flag(next()); break;
            case 0x65: fail = state.event_flags[MELODY_FLAGS] != 0xFF; break;
            case 0x13: state.counters[next() & 31]--; continue;
            case 0x14: state.counters[next() & 31]++; continue;
            case 0x15: state.counters[next() & 31] = 0; continue;
            case 0x16: a = state.counters[next() & 31]; fail = a < next(); break;

            case 0x19: member = next(); continue; // in the party or not
            case 0x1A: fail = member != next(); break;
            case 0x33: member = next(); fail = find_member(member) == PARTY; break;
            case 0x42: member = next(); fail = !join(member); break;
            case 0x43: member = next(); fail = !leave(member); break;
            case 0x3A:
                a = next();
                if (a < PARTY && state.party[a]) member = state.party[a];
                else fail = 1;
                break;
            case 0x50: who = CHARACTER(member); fail = who->hp < who->max_hp; break;
            case 0x60: who = CHARACTER(member); fail = who->pp < who->max_pp; break;
            case 0x51: who = CHARACTER(member); party_restore(&who->hp, who->max_hp, next()); continue;
            case 0x61: who = CHARACTER(member); party_restore(&who->pp, who->max_pp, next()); continue;
            case 0x52: fail = CHARACTER(member)->condition & next(); break;
            case 0x53: party_cure(CHARACTER(member), ~next()); continue;
            case 0x59: CHARACTER(member)->condition |= next(); continue;
            case 0x54: fail = CHARACTER(member)->level < next(); break;
            case 0x55: stay_the_night(); continue;

            case 0x1B: fail = !state.earned; break;
            case 0x1D: script_number = next16(); continue;
            case 0x1E: fail = script_number < next16(); break;
            case 0x58: script_number = state.cash; continue;
            case 0x32:
                script_number = (uint16_t)((uint32_t)script_number * next() / 100);
                continue;
            case 0x45: // the first member always counts
                for (a = 1, value = script_number; a != PARTY && state.party[a]; a++)
                    if (!(MEMBER(a)->condition & CONDITION_FAINTED)) value += script_number;
                script_number = value;
                continue;
            case 0x28:
                if (state.cash + script_number < state.cash) fail = 1;
                else state.cash += script_number;
                break;
            case 0x29:
                if (state.cash < script_number) fail = 1;
                else state.cash -= script_number;
                break;

            case 0x25: script_select(next()); continue;
            case 0x26: fail = item != next(); break;
            case 0x23: script_select(next()); fail = script_find(BAG_OF(member), BAG, item) == BAG; break;
            case 0x27:
                script_select(next());
                for (i = 0; i != PARTY; i++)
                    if (state.party[i] && script_find(BAG_OF(state.party[i]), BAG, item) != BAG) break;
                if (i == PARTY) fail = 1;
                else member = state.party[i];
                break;
            case 0x2D: fail = !add(BAG_OF(member), BAG); break;
            case 0x2C: // sell
                fail = (item_flags & ITEM_KEEP) || !take(BAG_OF(member), BAG);
                break;
            case 0x2E: fail = !take(BAG_OF(member), BAG); break;
            case 0x24: script_select(next()); fail = script_find(state.storage, STORAGE, item) == STORAGE; break;
            case 0x2F: fail = !add(state.storage, STORAGE); break;
            case 0x30: fail = !take(state.storage, STORAGE); break;
            case 0x62: fail = !disarm(CHARACTER(member)); break;
            case 0x63: a = state.kept_weapon; if (a) script_select(a); fail = !a; break;
            case 0x39: fail = !state.storage[0]; break;
            case 0x31:
                a = next();
                if (a < BAG && BAG_OF(member)[a]) script_select(BAG_OF(member)[a]);
                else fail = 1;
                break;
            case 0x38:
                fail = 1;
                for (a = 0; a != PARTY; a++)
                    if (state.party[a] && BAG_OF(state.party[a])[0]) fail = 0;
                break;

            case 0x18: fail = !pick_member(); break;
            case 0x1C: fail = !menu_number(&script_number); break;
            case 0x20:
                fail = (state.party[1] && !pick_member()) || !pick(BAG_OF(member), BAG, 0);
                break;
            case 0x21: fail = !pick(state.storage, STORAGE, 0); break;
            case 0x22:
                for (a = 0; a != sizeof(offers); a++) offers[a] = next();
                fail = !pick(offers, sizeof(offers), 1);
                break;

            case 0x2A:
                if (state.account + script_number > MAX_ACCOUNT) fail = 1;
                else state.account += script_number;
                break;
            case 0x2B:
                if (state.account < script_number) fail = 1;
                else state.account -= script_number;
                break;

            case 0x57:
                world_store();
                state_set_home();
                script_number = battle_to_next_level(member);
                continue;
            case 0x41:
                warp = 1;
                warp_x = state.home_x;
                warp_y = state.home_y;
                warp_facing = state.home_facing;
                warp_song = state.home_song;
                continue;
            case 0x44:
                if (battle_run(next(), 1)) continue;
                lost = 1;
                return;
            case 0x66: title_ask_player(); continue;
            case 0x56: world_store(); state_save(); continue;
            case 0x0F: dialogue_close(); reset(); continue;

            case 0x36: fail = player_facing != actor->home_facing; break;
            case 0x4F: fail = actor->r.x != actor->home_x || actor->r.y != actor->home_y; break;
            case 0x3D: // packed like a door's destination
                value = next16();
                script_travel(value, next16());
                warp_facing >>= 1;
                continue;
            case 0x4E: // crumbs would lead back here
                for (i = 0; i != PARTY && state.party[i]; i++) {
                    MEMBER(i)->trail_x = warp_x << 6 | warp_song;
                    MEMBER(i)->trail_y = warp_y << 6 | warp_facing;
                }
                continue;
            case 0x3C: leaving = next(); continue;
            case 0x3B: motion_flee(running); pc++; continue; // the only type it turns into
            case 0x3E: value = next16(); motion_path(running, value & 0x1FFF, pc); return;
            case 0x46: case 0x47: case 0x48: case 0x49:
                finish();
                motion_ride(op - 0x46 + ABSENT, next());
                continue;
            case 0x4A:
                pack_read(ASSET_ITEMS, 0, (uint16_t)item * sizeof(item_t) + ITEM_PLACE, place, sizeof(place));
                script_travel(place[0], place[1]);
                motion_ride(TRAIN, item - FIRST_TICKET);
                continue;
            case 0x4B: finish(); motion_ride(ROPEWAY, next()); continue;
            case 0x4C: motion_ride(ON_FOOT, next()); continue;
            case 0x4D: motion_land(); continue;
            case 0x5F: // learn to teleport
                state.characters[0].psi[0] |= PSI_TELEPORT;
                state.characters[1].psi[0] |= PSI_TELEPORT;
                continue;
            case 0x67: effect_darken(); continue;
            case 0x68: effect_flash(); continue;
            case 0x69: effect_shake(); continue;
            case 0x6B: continue; // does nothing in the source either
            case 0x64: effect_concert(); continue;
            case 0x6A: effect_sparks(running); sparks = 1; continue;
            case 0x3F: triggered = next() + 1; continue;
            default: return; // 0x00, or not supported
        }
        a = next();
        if (fail) {
            if (!a) return; // some impossible failures lead nowhere
            pc = a;
        }
    }
}

uint8_t script_use(uint8_t number, uint8_t event, uint8_t what, uint8_t player_facing) BANKED {
    used = what;
    return script_run(number, event, player_facing);
}

uint8_t script_run(uint8_t number, uint8_t event, uint8_t player_facing) BANKED {
    const actor_t *actor;
    uint8_t shown = 0, resume = 0;
    warp = lost = 0;
    member = state.party[0];
    do {
        actor = actor_get(number);
        running = number;
        triggered = 0;
        // Actors on a path do not listen, except to each other.
        if ((resume || event == EVENT_TRIGGER || (actor->r.flags & ACTOR_TALKS))
            && pack_find(ASSET_SCRIPTS, actors_script_chunk, &code)) {
            base = actor->r.script;
            pc = resume ? resume : actor->r.start;
            calls = 0;
            execute(actor, event, player_facing);
        }
        resume = 0;
        if (lost) { // The party is elsewhere. A step ahead sets off what follows.
            finish();
            motion_run(); // The path that led here no longer holds the player.
            motion_step(PLAYER.r.facing << 1);
            return 1;
        }
        if (triggered) {
            number = actor_in_slot(triggered - 1);
            event = EVENT_TRIGGER;
            if (number) continue;
        }
        shown |= dialogue_is_open() | warp | motion_busy;
        if (sparks) actor_get(running)->r.sprites = 0;
        finish();
        if (sparks) actors_load_tiles();
        sparks = 0;
        if (warp) {
            warp = 0;
            if (leaving) effect_leave(leaving);
            if (leaving == LEAVE_NIGHT) {
                music_play(SILENCE);
                wait(NIGHT_AFTER_WARP);
                sleep();
            }
            motion_in_line = leaving == LEAVE_FLASHING || leaving >= LEAVE_IN_LINE;
            leaving = 0;
            world_music(warp_song);
            world_warp(warp_x, warp_y, warp_facing);
        }
        number = motion_run();
        resume = motion_resume;
        if (!resume) {
            event = EVENT_TOUCH;
            player_facing = motion_facing;
        }
    } while (number);
    return shown;
}
