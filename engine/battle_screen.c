#pragma bank 10
// The battle screen: enemies on the background, a box with the party on top of
// the dialogue window, and the battle's messages in it.
#include <gb/cgb.h>
#include <string.h>

#include "background.h"
#include "battle.h"
#include "music.h"
#include "screens.h"

#define WIDTH DIALOGUE_COLUMNS
#define COLUMNS 21 // on screen, if scrolled by half a tile
#define ROWS 10
#define MAX_ROWS 3 // members shown
#define FLOOR 9 // enemies stand here if the party's box leaves room

// A message stays at least this long.
#define SHOWN_FRAMES ((uint8_t)(state.speed << 4) + 1)

#define BLANK CHAR_SPACE
#define BORDER_TOP 0xDC

// VRAM bank 1: sprites 0-127, then a CHR bank for each kind of enemy. Sprites
// can use the first two of those as well.
#define OVERLAY_CHR 0x78
#define ARROW 127 // a tile no overlay uses
#define SPRITE_COPIES 4 // sprite palettes from here on repeat the background's

// Codes in the texts
#define CODE_END 0
#define CODE_LINE 1
#define CODE_INDENT 2
#define CODE_PAUSE 3
#define CODE_ACTOR 0x10
#define CODE_TARGET 0x11
#define CODE_ITEM 0x12
#define CODE_NUMBER 0x13
#define CODE_NUMBER_2 0x14
#define CODE_LEADER 0x15
#define CODE_SPACE 0x16 // one that stays at the start of a line

#define MESSAGE_ENEMY 0xFF
#define ENEMY_TEXTS 172 // the first of them

group_t battle_group;
uint8_t battle_rows;

static asset_t data, texts;
static place_t places[PLACES];
static uint8_t hidden; // the place that blinks + 1
static uint8_t sprites, rear; // the first and last that are free
static uint8_t arrow_palette;
static uint8_t tiles[COLUMNS], attributes[COLUMNS];
static uint8_t colours[64];
static uint8_t soft; // flashes, as chosen when the ROM was built

static uint8_t byte(uint16_t offset) {
    return pack_byte(&data, offset);
}

static uint16_t word(const asset_t *asset, uint16_t offset) {
    return pack_byte(asset, offset) | (uint16_t)pack_byte(asset, offset + 1) << 8;
}

static uint16_t record(uint8_t place) {
    return (uint16_t)battle_group.places[place].enemy << 5;
}

void battle_write_number(uint8_t *end, uint32_t value) {
    do {
        *end-- = CHAR_ZERO + (uint8_t)(value % 10);
        value /= 10;
    } while (value);
}

void battle_wait(uint8_t frames) BANKED {
    // B may still be held from running.
    uint8_t keys = state.buttons[BUTTON_B] == BUTTON_RUN ? J_A : J_A | J_B;
    for (; frames && !(joypad() & keys); frames--) vsync();
}

void battle_name(uint8_t slot, uint8_t *to) {
    uint16_t at;
    if (slot < FIRST_ENEMY) {
        memset(to, 0, NAME_LENGTH + 1);
        dialogue_name(CHARACTER_OF(fighters + slot), to);
        return;
    }
    at = word(&data, record(slot - FIRST_ENEMY) + ENEMY_NAME);
    while ((*to = byte(at++))) to++;
    if (fighters[slot].letter) {
        *to++ = CHAR_SPACE;
        *to++ = fighters[slot].letter + ('@' | 0x80);
        *to = 0;
    }
}

// The party

void battle_status(void) BANKED {
    uint8_t slot, *row = menu_text[0];
    const fighter_t *who = fighters;
    memset(menu_text, BLANK, sizeof(menu_text));
    for (slot = 0; slot != FIRST_ENEMY; slot++, who++) {
        if (!who->present || ACTS_ALONE(who) || row == menu_text[MAX_ROWS]) continue;
        dialogue_name(CHARACTER_OF(who), row);
        battle_write_number(row + 9, MEMBER(slot)->level);
        battle_write_number(row + 13, who->hp);
        battle_write_number(row + 17, who->pp);
        row += WIDTH;
    }
    dialogue_draw_menu();
}

static void heading(uint8_t x, const char *text) {
    for (; *text; text++) set_win_tile_xy(x++, 0, *text | 0x80);
}

// The enemies

static uint8_t is_shown(uint8_t place) {
    return fighters[FIRST_ENEMY + place].present && hidden != place + 1;
}

static void put_sprite(uint8_t i, uint8_t x, uint8_t y, uint8_t tile, uint8_t attribute) {
    OAM_item_t *item = shadow_OAM + i;
    item->y = y + DEVICE_SPRITE_PX_OFFSET_Y;
    item->x = x + DEVICE_SPRITE_PX_OFFSET_X;
    item->tile = tile;
    item->prop = attribute;
}

static void add_sprite(uint8_t x, uint8_t y, uint8_t tile, uint8_t attribute) {
    if (sprites <= rear) put_sprite(sprites++, x, y, tile, attribute);
}

// Where enemies overlap, those in front use sprites.
static void draw_enemy_row(const place_t *place, uint8_t y) {
    uint8_t row = y - place->y, x, tile, drawn, taken;
    const uint8_t *cell;
    uint16_t from;
    if (row >= place->rows) return;
    drawn = row * place->columns;
    from = place->shape + drawn;
    cell = place->cells + drawn;
    for (x = place->x; x != place->x + place->columns; x++) {
        tile = byte(from++) + place->tile;
        taken = attributes[x] & BKGF_BANK1;
        if (background_on) {
            drawn = *cell++;
            if (drawn == CELL_EMPTY) continue;
            if (!taken && tiles[x] >= BACKGROUND_EDGES) {
                tiles[x] = background_cover(tiles[x], place - places, cell - place->cells - 1);
                taken = 1;
            }
            if (drawn && !taken) {
                tiles[x] = drawn;
                drawn -= BACKGROUND_EDGES;
                attributes[x] = background_palettes[drawn];
                tile = background_sprites[drawn];
                // Last, as others may be in front of it
                if (tile && sprites <= rear)
                    put_sprite(rear--, (x << 3) - battle_group.scroll, y << 3, tile,
                               OAMF_BANK1 | SPRITE_COPIES + place->palette);
                continue;
            }
        }
        if (taken) {
            add_sprite((x << 3) - battle_group.scroll, y << 3, tile,
                       OAMF_BANK1 | SPRITE_COPIES + place->palette);
        } else {
            tiles[x] = tile;
            attributes[x] = BKGF_BANK1 | place->palette;
        }
    }
}

static void draw_overlay(uint8_t i) {
    const place_t *place = places + i;
    uint8_t number = byte(record(i) + 6) >> 2, count, sprite[4];
    uint16_t from;
    if (!number) return;
    from = word(&data, DATA_OVERLAYS + (number << 1));
    for (count = byte(from++); count; count--, from += 4) {
        pack_read(ASSET_BATTLE, 0, from, sprite, 4);
        add_sprite((place->x << 3) - battle_group.scroll + sprite[0], (place->y << 3) + sprite[1],
                   sprite[2], sprite[3]);
    }
}

void battle_draw(void) BANKED {
    uint8_t y, i, pass;
    sprites = 1; // after the arrow
    rear = 39;
    for (i = 0; i != PLACES; i++)
        if (is_shown(i)) draw_overlay(i);
    for (y = 0; y != ROWS; y++) {
        if (background_on) {
            for (i = 0; i != COLUMNS; i++) tiles[i] = BACKGROUND_TILE(i, y);
            memset(attributes, BACKGROUND_PALETTE, sizeof(attributes));
        } else {
            memset(tiles, BLANK, sizeof(tiles));
            memset(attributes, DIALOGUE_PALETTE, sizeof(attributes));
        }
        for (pass = 2; pass; pass--)
            for (i = 0; i != PLACES; i++)
                if (is_shown(i) && places[i].behind == pass - 1) draw_enemy_row(places + i, y);
        VBK_REG = VBK_ATTRIBUTES;
        set_bkg_tiles(0, y, COLUMNS, 1, attributes);
        VBK_REG = VBK_TILES;
        set_bkg_tiles(0, y, COLUMNS, 1, tiles);
    }
    for (i = sprites; i <= rear; i++) shadow_OAM[i].y = 0;
}

void battle_point(uint8_t slot) {
    const place_t *place = places + (slot - FIRST_ENEMY);
    uint8_t y;
    shadow_OAM[0].y = 0;
    if (slot < FIRST_ENEMY || slot == NOBODY) return;
    y = place->y << 3;
    shadow_OAM[0].x = (place->x << 3) + (place->columns << 2) - 4 - battle_group.scroll
        + DEVICE_SPRITE_PX_OFFSET_X;
    shadow_OAM[0].tile = ARROW;
    shadow_OAM[0].prop = OAMF_BANK1 | arrow_palette;
    shadow_OAM[0].y = (y < 3 ? 0 : y - 3) + DEVICE_SPRITE_PX_OFFSET_Y;
}

// All flashes of a battle go through here, one call for each change of colour.
static void tint(palette_color_t colour, uint8_t count) {
    uint8_t i, j;
    vsync();
    for (i = 0; i != TEXT_PALETTE + 1; i++)
        for (j = 0; j != count; j++) set_bkg_palette_entry(i, j, colour);
}

static void backdrop(palette_color_t colour) {
    tint(colour, 1);
}

// Soft flashes: up to a quarter of the colour comes and goes in so many steps.
#define STRENGTH 8

palette_color_t battle_dim(palette_color_t colour, uint8_t strength) {
    uint8_t red = (uint8_t)colour & 31, green = (uint8_t)(colour >> 5) & 31;
    uint8_t blue = (uint8_t)(colour >> 10);
    return RGB(red * strength >> 5, green * strength >> 5, blue * strength >> 5);
}

static void glow(palette_color_t colour, uint8_t step, uint8_t steps) {
    if (step > steps - step) step = steps - step;
    backdrop(battle_dim(colour, step < STRENGTH ? step : STRENGTH));
}

// The world goes: one white picture, then a black circle grows from the middle.
#define MIDDLE_X 11
#define MIDDLE_Y 10
#define LAST_RADIUS 15

void battle_close(void) BANKED {
    uint8_t *kept = colours, i, radius, x, y, square, from;
    pack_read(ASSET_RULES, 0, RULES_SOFT, &soft, 1);
    if (battle.kind == KIND_FINAL) return; // it is gone already
    vsync();
    for (i = 0; i != 64; i++) {
        BCPS_REG = i;
        *kept++ = BCPD_REG;
    }
    if (!soft) tint(RGB_WHITE, 4);
    vsync();
    set_bkg_palette(0, 8, (const palette_color_t *)colours);
    for (radius = 1; radius != LAST_RADIUS + 1; radius++) {
        for (y = 0; y != SCREEN_HEIGHT; y++) {
            i = y < MIDDLE_Y ? MIDDLE_Y - y : y - MIDDLE_Y;
            square = i * i;
            for (x = 0; x != COLUMNS - 1; x++) {
                i = x < MIDDLE_X ? MIDDLE_X - x : x - MIDDLE_X;
                from = square + i * i;
                if (from >= (uint8_t)(radius * radius)
                    || from < (uint8_t)((radius - 1) * (radius - 1))) continue;
                i = (SCX_REG >> 3) + x & 31;
                from = (SCY_REG >> 3) + y & 31;
                VBK_REG = VBK_ATTRIBUTES;
                set_bkg_tile_xy(i, from, DIALOGUE_PALETTE);
                VBK_REG = VBK_TILES;
                set_bkg_tile_xy(i, from, BLANK);
            }
        }
        battle_wait(2);
    }
}

#define BLINK_FRAMES 18

static void blink(uint8_t place, palette_color_t colour) {
    uint8_t i;
    if (soft) {
        for (i = 1; i <= BLINK_FRAMES; i++) glow(colour, i, BLINK_FRAMES);
        return;
    }
    for (i = 0; i != 3; i++) {
        hidden = place + 1;
        battle_draw();
        backdrop(colour);
        hidden = 0;
        battle_draw(); // takes most of 3 frames
        backdrop(RGB_BLACK);
        battle_wait(1);
    }
}

// How the picture moves: how often, then steps of x and y
static const int8_t shudder[] = {5, 3, 2, -3, -2, 3, -2, -3, 2, 0};
static const int8_t sway[] = {
    3, -2, 0, -1, 0, 0, 0, 1, 0, 2, 0, 2, 0, 1, 0, 0, 0, -1, 0, -2, 0, 0};
static const int8_t jolt[] = {3, 6, 2, -6, -2, 6, -2, -6, 2, 0};

static void move_enemies(int8_t x, int8_t y) {
    uint8_t i;
    OAM_item_t *item = shadow_OAM + 1;
    for (i = 1; i != 40; i++, item++) {
        if (!item->y) continue;
        item->x -= x;
        item->y -= y;
    }
}

static void shake(const int8_t *steps, uint8_t count, palette_color_t colour) {
    uint8_t times, i, done = 0;
    const int8_t *step;
    for (times = steps[0]; times; times--) {
        for (i = 0, step = steps + 1; i != count; i++, step += 2) {
            if (soft) glow(colour, ++done, steps[0] * count);
            else backdrop(i & 1 ? colour : RGB_BLACK);
            move_enemies(step[0], step[1]);
            move_bkg(battle_group.scroll + step[0], step[1]);
            battle_wait(1);
            move_enemies(-step[0], -step[1]);
        }
    }
    backdrop(RGB_BLACK);
    move_bkg(battle_group.scroll, 0);
}

void battle_show(uint8_t how) BANKED {
    static const palette_color_t tones[] = {
        RGB_BLACK, RGB_BLACK, 0, 0, 0, RGB(26, 4, 2), RGB(7, 7, 31), RGB(22, 27, 31), RGB(24, 24, 0), RGB(8, 30, 1)};
    palette_color_t colour = tones[how - SHOW_HIT];
    if (!fighters[battle.target].present) return;
    battle_cue(battle.target >= FIRST_ENEMY ? CUE_HIT : CUE_STRUCK);
    if (battle.target >= FIRST_ENEMY) blink(battle.target - FIRST_ENEMY, colour);
    else if (how == SHOW_SWAY) shake(sway, 10, colour);
    else if (how == SHOW_LAST) shake(jolt, 4, colour);
    else shake(shudder, 4, colour);
}

void battle_sing(uint8_t turns) BANKED {
    static const palette_color_t tones[8] = {
        RGB(10, 22, 31), RGB(17, 17, 31), RGB(25, 13, 31), RGB(31, 11, 31),
        RGB(31, 11, 26), RGB(31, 11, 31), RGB(25, 13, 31), RGB(17, 17, 31)};
    uint8_t i;
    music_play(SONG_SUNG);
    for (; turns; turns--) {
        for (i = 47; i; i--) {
            backdrop(soft ? battle_dim(tones[(i & 15) >> 1], STRENGTH) : tones[(i & 15) >> 1]);
            battle_wait(2);
        }
    }
    backdrop(RGB_BLACK);
    sound_play(SOUND_NOISE + 3);
    if (battle.kind == KIND_SONG) {
        battle_cue(CUE_STRUCK);
        shake(jolt, 4, RGB_BLACK);
    } else {
        battle_wait(56);
    }
}

void battle_rage(uint8_t times) BANKED {
    static const palette_color_t tones[4] = {
        RGB(0, 5, 20), RGB(2, 1, 25), RGB(8, 0, 25), RGB(13, 0, 18)};
    while (times--) {
        battle_cue(CUE_HIT);
        blink(0, tones[times]);
    }
}

static const uint8_t arrow[16] = {0xFF, 0xFF, 0x7E, 0x7E, 0x3C, 0x3C, 0x18, 0x18};
static const palette_color_t white[4] = {RGB_BLACK, RGB_WHITE, RGB_WHITE, RGB_WHITE};

// The arrow takes a palette that no overlay uses, as enemies may need all of theirs.
static void load_arrow(void) {
    uint8_t i, number, count, used = 0;
    uint16_t from;
    for (i = 0; i != PLACES; i++) {
        if (battle_group.places[i].enemy == NOBODY) continue;
        number = byte(record(i) + 6) >> 2;
        if (!number) continue;
        from = word(&data, DATA_OVERLAYS + (number << 1));
        for (count = byte(from++); count; count--, from += 4) used |= 1 << (byte(from + 3) & 7);
    }
    for (arrow_palette = 0; used >> arrow_palette & 1; arrow_palette++) {}
    set_sprite_palette(arrow_palette, 1, white);
    VBK_REG = VBK_BANK_1;
    set_sprite_data(ARROW, 1, arrow);
    VBK_REG = VBK_BANK_0;
}

static void load_palettes(void) {
    pack_read(ASSET_BATTLE, 0, DATA_PALETTES + ((uint16_t)battle_group.palettes << 6), colours, 64);
    set_bkg_palette(0, 4, (const palette_color_t *)colours);
    set_sprite_palette(0, 4, (const palette_color_t *)(colours + 32));
    set_sprite_palette(SPRITE_COPIES, 4, (const palette_color_t *)colours);
}

static void load_enemies(void) {
    uint8_t banks[PLACES], used = 0, i, j, ground, chr;
    uint16_t enemy, shape;
    place_t *place = places;
    ground = SCREEN_HEIGHT - 7 - battle_rows;
    if (ground > FLOOR) ground = FLOOR;
    for (i = 0; i != PLACES; i++, place++) {
        if (battle_group.places[i].enemy == NOBODY) continue;
        enemy = record(i);
        chr = byte(enemy + ENEMY_CHR);
        for (j = 0; j != used && banks[j] != chr; j++) {}
        if (j == used) {
            banks[used++] = chr;
            pack_load_chr_bank(chr, 0x88 + (j << 2));
        }
        shape = word(&data, DATA_SHAPES + ((byte(enemy + 4) >> 4) << 1));
        place->tile = 128 + (j << 6);
        place->palette = byte(enemy + 4) >> 2 & 3;
        place->rows = byte(shape);
        place->columns = byte(shape + 1);
        place->shape = shape + 2;
        place->x = battle_group.places[i].place & 31;
        j = battle_group.places[i].place >> 5;
        place->behind = j != 0;
        place->y = ground - j - place->rows;
    }
}

void battle_open(uint8_t number) BANKED {
    uint8_t i;
    if (!data.length) {
        pack_find(ASSET_BATTLE, 0, &data);
        pack_find(ASSET_BATTLE, 1, &texts);
    }
    battle_rows = hidden = 0;
    for (i = 0; i != FIRST_ENEMY; i++)
        if (fighters[i].present && !ACTS_ALONE(fighters + i) && battle_rows != MAX_ROWS)
            battle_rows++;
    // The display stays on, as a switched-off one is white.
    HIDE_SPRITES;
    vsync();
    VBK_REG = VBK_ATTRIBUTES;
    fill_bkg_rect(0, 0, 32, 32, DIALOGUE_PALETTE);
    VBK_REG = VBK_TILES;
    fill_bkg_rect(0, 0, 32, 32, BLANK);
    move_bkg(battle_group.scroll, 0);
    load_palettes();
    pack_load_chr_bank(OVERLAY_CHR, 0x80);
    pack_load_chr_bank(OVERLAY_CHR + 1, 0x84);
    load_arrow();
    load_enemies();
    background_open(number, places);
    battle_draw();
    battle_point(NOBODY);
    SPRITES_8x8;
    vsync();
    SHOW_SPRITES;
    dialogue_open_battle(battle_rows);
    heading(1, "Name");
    heading(9, "Lv");
    heading(12, "HP");
    heading(16, "PP");
    battle_status();
    battle_clear();
    background_appear();
}

// Messages. They are wrapped here, as the names vary so much in length.

static uint8_t empty; // nothing in the window yet
static uint8_t column, margin;
static uint8_t gap; // a space is due before the next word
static uint8_t text[WIDTH + 1], length;

static const uint8_t automatic[4] = {'A' | 0x80, 'u' | 0x80, 't' | 0x80, 'o' | 0x80};

void battle_clear(void) {
    dialogue_clear();
    empty = 1;
}

static void new_line(void) {
    dialogue_unread = 0; // no waiting for buttons
    dialogue_new_line();
    column = 0;
}

static void end_word(void) {
    uint8_t i;
    if (!length) return;
    if (column && column + gap + length > WIDTH) {
        new_line();
        gap = 0;
    }
    if (!column && margin) {
        dialogue_put(BLANK);
        column = 1;
        gap = 0;
    }
    if (gap) {
        dialogue_put(BLANK);
        column++;
    }
    for (i = 0; i != length; i++) dialogue_put(text[i]);
    column += length;
    gap = length = 0;
}

static void add(uint8_t character) {
    if (character == BLANK) {
        end_word();
        if (column > margin) gap = 1;
        return;
    }
    if (length == WIDTH) end_word();
    text[length++] = character;
}

static void add_all(const uint8_t *from) {
    while (*from) add(*from++);
}

static void add_number(uint16_t value) {
    uint8_t digits[6], i = 5;
    digits[i] = 0;
    do {
        digits[--i] = CHAR_ZERO + (uint8_t)(value % 10);
        value /= 10;
    } while (value);
    add_all(digits + i);
}

void battle_say(uint8_t message) BANKED {
    uint16_t at = message;
    uint8_t code, name[20];
    if (message == MESSAGE_ENEMY) at = ENEMY_TEXTS + fighters[battle.target].enemy;
    battle_status();
    if (battle.automatic) set_win_tiles(2, dialogue_top, 4, 1, automatic);
    else fill_win_rect(2, dialogue_top, 4, 1, BORDER_TOP);
    at = word(&texts, at << 1);
    column = margin = gap = length = 0;
    if (!pack_byte(&texts, at)) return;
    if (!empty) new_line();
    empty = 0;
    while ((code = pack_byte(&texts, at++))) {
        switch (code) {
            case CODE_LINE:
                end_word();
                new_line();
                margin = gap = 0;
                break;
            case CODE_INDENT: margin = 1; break;
            case CODE_PAUSE: end_word(); dialogue_wait(); break;
            case CODE_ACTOR: battle_name(battle.actor, name); add_all(name); break;
            case CODE_TARGET: battle_name(battle.target, name); add_all(name); break;
            case CODE_ITEM:
                memset(name, 0, sizeof(name));
                pack_read(ASSET_ITEMS, 0, (uint16_t)battle.item * sizeof(item_t), name, 16);
                add_all(name);
                break;
            case CODE_NUMBER: add_number(battle.shown); break;
            case CODE_NUMBER_2: add_number(battle.shown2); break;
            case CODE_LEADER:
                memset(name, 0, sizeof(name));
                dialogue_name(state.party[0], name);
                add_all(name);
                break;
            case CODE_SPACE: dialogue_put(BLANK); column++; break;
            default: add(code);
        }
    }
    end_word();
    battle_wait(SHOWN_FRAMES);
}
