#pragma bank 2
// Script interpreter. The bytecode is the source game's own, see
// docs/objects-format.md. An instruction that needs something the engine lacks
// (battles, cutscene movement...) ends the script there.
#include "script.h"

#include <string.h>

#include "actors.h"
#include "menu.h"
#include "pack.h"
#include "screens.h"
#include "state.h"

#define MAX_CALLS 4
#define MELODY_FLAGS 30 // the flag byte that holds the eight melodies

#define EVENT_TRIGGER 0x40

#define MAX_ACCOUNT 0xFFFFFFul // as many bytes as the source game has for it

#define MESSAGE_YES_NO 823
#define MESSAGE_GIFT_OPENED 921
#define MESSAGE_GIFT_CONTENTS 922
#define MESSAGE_GIFT_TAKEN 923
#define MESSAGE_BAG_FULL 925
#define MESSAGE_GIFT_EMPTY 929

#define ITEM_KEEP 0x80 // item flag: may not be sold

// Script state
uint16_t script_number;
uint8_t script_item_name[12];
static uint8_t item, member; // the selected item; index of the selected character
static uint8_t item_flags;
static uint8_t offers[4]; // in a shop
static asset_t code;
static uint16_t base;
static uint8_t pc; // offset from base
static uint16_t return_base[MAX_CALLS];
static uint8_t return_pc[MAX_CALLS];
static uint8_t calls;
static uint8_t triggered; // object to run next: slot + 1
static uint8_t warp;
static uint16_t warp_x, warp_y;
static uint8_t warp_facing, warp_song;

// Selecting an item also makes its price the number.
static void select(uint8_t number) {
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
static uint8_t find(const uint8_t *slots, uint8_t count, uint8_t wanted) {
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

static uint8_t add(uint8_t *slots, uint8_t count) {
    uint8_t i = find(slots, count, NO_ITEM);
    if (i == count) return 0;
    slots[i] = item;
    return 1;
}

static uint8_t take(uint8_t *slots, uint8_t count) {
    uint8_t i = find(slots, count, item);
    if (i == count) return 0;
    for (count--; i != count; i++) slots[i] = slots[i + 1];
    slots[count] = NO_ITEM;
    return 1;
}

// Gives to the first member with room.
static uint8_t give_anyone(void) {
    for (member = 0; member != PARTY && state.party[member]; member++)
        if (add(state.bags[member], BAG)) return 1;
    member = 0;
    return 0;
}

// Lets the player pick one of some items. Returns whether they did.
static uint8_t pick(const uint8_t *items, uint8_t count, uint8_t prices) {
    uint8_t i = menu_items(items, count, prices);
    if (i == MENU_CANCEL) return 0;
    select(items[i]);
    return 1;
}

static uint8_t pick_member(void) {
    uint8_t i = menu_party();
    if (i == MENU_CANCEL) return 0;
    member = i;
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
        select(actor->r.start);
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
            finish();
            return;
        }
    }
    dialogue_show(MESSAGE_GIFT_EMPTY);
    finish();
}

// Executes until the end of the script.
static void execute(const actor_t *actor, uint8_t event, uint8_t player_facing) {
    uint8_t op, a, i, fail;
    uint16_t value;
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
            case 0x04: for (a = next(); a; a--) vsync(); continue;
            case 0x05: case 0x06: // presence, see actors_refresh()
            case 0x5B: case 0x5C: case 0x5D: // sound effects
            case 0x51: case 0x53: case 0x61: // healing: nothing can hurt yet
                pc++;
                continue;
            case 0x55: continue; // resting
            case 0x5A: world_music(next()); continue;
            case 0x1F: dialogue_show_cash(); continue;
            case 0x17: pc += 2; continue; // part of the saved game
            case 0x08: dialogue_show(next16()); continue;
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
            case 0x0C: case 0x0D: pc++; fail = 1; break; // PSI or item used on it

            case 0x10: a = next(); state.event_flags[a >> 3] |= FLAG_BIT(a); continue;
            case 0x11: a = next(); state.event_flags[a >> 3] &= ~FLAG_BIT(a); continue;
            case 0x12: fail = !event_flag(next()); break;
            case 0x65: fail = state.event_flags[MELODY_FLAGS] != 0xFF; break;
            case 0x13: state.counters[next() & 31]--; continue;
            case 0x14: state.counters[next() & 31]++; continue;
            case 0x15: state.counters[next() & 31] = 0; continue;
            case 0x16: a = state.counters[next() & 31]; fail = a < next(); break;

            case 0x19: a = find_member(next()); if (a == PARTY) return; member = a; continue;
            case 0x1A: fail = state.party[member] != next(); break;
            case 0x33: fail = find_member(next()) == PARTY; break;
            case 0x3A:
                a = next();
                if (a < PARTY && state.party[a]) member = a;
                else fail = 1;
                break;
            case 0x50: case 0x60: case 0x52: // HP and PP are full, nobody is ill
                if (op == 0x52) pc++;
                pc++;
                continue;
            case 0x54: fail = next() > 1; break; // everybody is at level 1

            case 0x1B: fail = 1; break; // no money earned: there are no battles
            case 0x1D: script_number = next16(); continue;
            case 0x1E: fail = script_number < next16(); break;
            case 0x58: script_number = state.cash; continue;
            case 0x32:
                script_number = (uint16_t)((uint32_t)script_number * next() / 100);
                continue;
            case 0x45: // everybody in the party is able
                for (a = 0, value = 0; a != PARTY; a++)
                    if (state.party[a]) value += script_number;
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

            case 0x25: select(next()); continue;
            case 0x26: fail = item != next(); break;
            case 0x23: select(next()); fail = find(state.bags[member], BAG, item) == BAG; break;
            case 0x27:
                select(next());
                i = member;
                for (member = 0; member != PARTY; member++)
                    if (state.party[member] && find(state.bags[member], BAG, item) != BAG) break;
                if (member == PARTY) { member = i; fail = 1; }
                break;
            case 0x2D: fail = !add(state.bags[member], BAG); break;
            case 0x2C: // sell
                fail = (item_flags & ITEM_KEEP) || !take(state.bags[member], BAG);
                break;
            case 0x2E: fail = !take(state.bags[member], BAG); break;
            case 0x24: select(next()); fail = find(state.storage, STORAGE, item) == STORAGE; break;
            case 0x2F: fail = !add(state.storage, STORAGE); break;
            case 0x30: fail = !take(state.storage, STORAGE); break;
            case 0x39: fail = !state.storage[0]; break;
            case 0x31:
                a = next();
                if (a < BAG && state.bags[member][a]) select(state.bags[member][a]);
                else fail = 1;
                break;
            case 0x38:
                fail = 1;
                for (a = 0; a != PARTY; a++)
                    if (state.bags[a][0]) fail = 0;
                break;

            case 0x18: fail = !pick_member(); break;
            case 0x1C: fail = !menu_number(&script_number); break;
            case 0x20:
                fail = (state.party[1] && !pick_member()) || !pick(state.bags[member], BAG, 0);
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

            case 0x57: { // everybody is at level 1, without any experience
                uint8_t needed;
                pack_read(ASSET_START, 0, START_EXPERIENCE + state.party[member], &needed, 1);
                script_number = needed;
                continue;
            }
            case 0x56: world_store(); state_save(); continue;
            case 0x0F: dialogue_close(); reset(); continue;

            case 0x36: fail = player_facing != actor->home_facing; break;
            case 0x4F: fail = actor->r.x != actor->home_x || actor->r.y != actor->home_y; break;
            case 0x3D: // packed like a door's destination
                warp = 1;
                value = next16();
                warp_x = value >> 6;
                warp_song = (uint8_t)value & 63;
                value = next16();
                warp_y = value >> 6;
                warp_facing = ((uint8_t)value & 7) >> 1;
                continue;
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

uint8_t script_run(uint8_t number, uint8_t event, uint8_t player_facing) BANKED {
    const actor_t *actor;
    uint8_t shown;
    warp = 0;
    while (1) {
        actor = actor_get(number);
        if (!(actor->r.flags & ACTOR_TALKS)) break;
        if (!pack_find(ASSET_SCRIPTS, actors_script_chunk, &code)) break;
        base = actor->r.script;
        pc = actor->r.start;
        calls = triggered = 0;
        execute(actor, event, player_facing);
        if (!triggered) break;
        number = actor_in_slot(triggered - 1);
        if (!number) break;
        event = EVENT_TRIGGER;
    }
    shown = dialogue_is_open();
    finish();
    if (warp) {
        world_music(warp_song);
        world_warp(warp_x, warp_y, warp_facing);
    }
    return shown || warp;
}
