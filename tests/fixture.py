"""Builds a synthetic ROM with original content in the source game's layout."""
import struct

from earthling import items, objects, party, text, world
from earthling.ines import NesRom

START = (100, 200)
STATUE = (98, 200)  # stands still
WANDERER = (100, 197)
GHOST = (99, 201)  # hidden until its flag is set
GHOST_FLAG = 9
GIFT = (100, 201)
GIFT_ITEM, GIFT_FLAG = 3, 0x105
ITEM_NAME = "Rope"
SHOP = (109, 193)  # outside the fence
SHOP_ITEM, SHOP_NAME, SHOP_PRICE = 183, "Kite", 90  # the table's last record
# Hands out 200, sells one of two items, saves, then states the price.
SHOP_SCRIPT = bytes((
    0x0A, 31, 0x1D, 200, 0, 0x28, 28,                # record offsets 6-12
    0x22, GIFT_ITEM, SHOP_ITEM, 0, 0, 28, 0x29, 28,  # 13-20
    0x2D, 28, 0x56, 0x08, 7, 0, 0x00,                # 21-27
    0x08, 8, 0, 0x00))                               # 28-31
TELLER = (111, 193)
# Hands out 200, takes a deposit, pays out, then passes an item through storage
# and a bag. Ends with message 8 if anything fails or is cancelled.
TELLER_SCRIPT = bytes((
    0x0A, 43, 0x1D, 200, 0, 0x28, 50, 0x1C, 50, 0x29, 50, 0x2A, 50,  # record offsets 6-18
    0x1C, 50, 0x2B, 50, 0x28, 50, 0x08, 7, 0,                        # 19-27
    0x25, SHOP_ITEM, 0x2F, 50, 0x18, 50, 0x21, 50,                   # 28-35
    0x2D, 50, 0x30, 50, 0x39, 44, 0x00, 0x00,                        # 36-43
    0x20, 50, 0x08, 7, 0, 0x00,                                      # 44-49
    0x08, 8, 0, 0x00))                                               # 50-53
TRIGGER = (101, 204)  # invisible, inside a wall; speaks when walked into
SOUP, STICK, CLUB, WHISTLE, FEATHER = range(20, 25)
MEND = items.PSI + 8
# name, flags, equipment, field action, battle action, price
GOODS = {
    SOUP: ("Soup", 0x7F, 0, 0x0B, 0, 8), STICK: ("Stick", 0x01, 5, 0, 0, 30),
    CLUB: ("Club", 0x01, 9, 0, 0, 40), WHISTLE: ("Whistle", 0x81, 0, 0x01, 0, 0),
    FEATHER: ("Feather", 0x01, 0, 0x1E, 0, 0), MEND: ("Mend", 1, 0xFF, 0x27, 0, 3 << 8)}
FEATHER_TO = (300, 400)
HERBS, VARIATION = 7, 10
# Talking to the statue: a question; yes reveals the ghost and states a number.
STATUE_SCRIPT = bytes((
    0x0A, 26, 0x08, 5, 0, 0x09, 22,              # record offsets 6-12
    0x10, GHOST_FLAG, 0x1D, 250, 0, 0x08, 7, 0,  # 13-20
    0x00, 0x08, 8, 0, 0x00,                      # 21-25; "no" jumps to 22
    0x0B, 32, 0x08, 8, 0, 0x00,                  # 26-31
    0x0D, WHISTLE, 38, 0x08, 5, 0, 0x00))        # 32-38
LIST_CHR = 0x62
DOOR = (103, 200, 300, 400)  # x, y, to_x, to_y
FIRST_SONG, DOOR_SONG = 3, 5
AREA_A, AREA_B = 1, 2
CHR_A, CHR_B = 4, 5
OPEN, WALL, BORROWED, FILL = 0, 1, 2, 3  # block numbers


# Original test messages: id -> tokens.
BULLET = text.char(0xC0)
MESSAGES = {
    901: [BULLET + "Testing the window", (text.LINE,), " with a long line here",
          (text.LINE,), " and here.", (text.LINE,), (text.PAUSE,),
          BULLET + "Page two.", (text.LINE,), (text.END,)],
    5: [BULLET + "Hi ", (text.STRING, 0x7478), "!", (text.LINE,), (text.END,)],
    6: [(text.MOVE, 3, 4), "Credits", (text.LINE,), (text.END,)],
    7: [BULLET + "I count ", (text.NUMBER, 0x2A, 2, 0), ".", (text.LINE,), (text.END,)],
    8: [BULLET + "Oh well.", (text.LINE,), (text.END,)],
    823: ["  Yes      No", (text.END,)],
    921: [BULLET + "A box!", (text.LINE,), (text.END,)],
    922: [BULLET + "It has", (text.LINE,), " ", (text.STRING, 0x6D04), ".",
          (text.LINE,), (text.END,)],
    923: [BULLET + "Taken.", (text.LINE,), (text.END,)],
    910: [BULLET, (text.STRING, 0x6D20), " waves", (text.LINE,), (text.STRING, 0x6D24), ".",
          (text.LINE,), (text.END,)],
    913: [BULLET + "Wears ", (text.STRING, 0x6D24), ".", (text.LINE,), (text.END,)],
    916: [BULLET + "Keep it.", (text.LINE,), (text.END,)],
    920: [BULLET + "Nothing.", (text.LINE,), (text.END,)],
    1021: [BULLET + "A stick.", (text.LINE,), (text.END,)],
    1711: [BULLET + "Tasty.", (text.LINE,), (text.END,)],
    1713: [" up ", (text.NUMBER, 0x2A, 2, 0), ".", (text.LINE,), (text.END,)],
    1715: [BULLET + "Health is", (text.LINE,), (text.END,)],
    1735: [BULLET + "Trying.", (text.LINE,), (text.END,)],
    929: [BULLET + "Nothing left.", (text.LINE,), (text.END,)],
}
_CODES = {text.END: 0, text.LINE: 1, text.STOP: 2, text.PAUSE: 3, text.JUMP: 4,
          text.MOVE: 0x20, text.STRING: 0x21, text.REPEAT: 0x22, text.NUMBER: 0x23}


def put_messages(prg, chr_):
    for code, byte in _CODES.items():
        prg[text.CONTROL + byte] = code
    at = 0
    for number in range(text.COUNT):
        out = bytearray()
        for token in MESSAGES.get(number, [(text.END,)] if number == 0 else []):
            if isinstance(token, str):
                out += bytes(map(text.tile, token))
            else:
                out.append(_CODES[token[0]])
                if token[0] == text.STRING:
                    out += struct.pack("<H", token[1])
                elif token[0] == text.NUMBER:
                    out += struct.pack("<H2B", *token[1:])
                else:
                    out += bytes(token[1:])
        if out:
            prg[text.POINTERS + number * 3:text.POINTERS + number * 3 + 3] = (
                at.to_bytes(3, "little"))
            chr_[text.SCRIPT + at:text.SCRIPT + at + len(out)] = out
            at += len(out)


# Original test songs: number -> a pattern for each channel, None = unused.
A4, A5 = 70, 94  # note bytes
SONGS = {
    FIRST_SONG: (  # 32 frames, repeated
        bytes((0x9F, 0x01, 0x95, 0xB2, A4, 0x02, 0)),
        None,
        bytes((0x9F, 0x00, 0x00, 0xB2, A4, 0x9F, 0x80, 0x00, 0xB1, A5, 0x02, 0)),
        bytes((0xC2, 0xB1, 0x43, 0x03, 0xFF, 0))),
    DOOR_SONG: (None, bytes((0x9F, 0x20, 0x57, 0xB3, A4, 0)), None, None),
}
ENVELOPE = (8, 6, 5, 4)  # then the instrument's level
BEND = (0, 1, 1, 2, 1, 0, -1, -1, -2, -1)


def put_music(prg):
    def put(address, data, bank=0x1C):
        at = (bank if address < 0xA000 else 0x1D) * 0x2000 + address % 0x2000
        prg[at:at + len(data)] = data

    for note in range(2, 69):
        period = round(1789773 / 16 / (65.406 * 2 ** ((note - 2) / 12))) - 1
        put(0x8FEA + note * 2, period.to_bytes(2, "big"))
    put(0x9074, bytes((4, 8, 16, 128)))  # lengths
    put(0x8E85, struct.pack("<H", 0x8F00))
    put(0x8F00, bytes((0x86, 0x54, 0xFF)))
    put(0x8AB2, struct.pack("10b", *BEND))
    put(0x89AA, bytes((0x1C, 0x05, 0x08)))  # drum hit 3
    for address in (0x910E, 0x91FE, 0x92F8):  # all other songs are empty
        put(address, b"\0\0" + b"\xff" * 8)
    for address in (0x89C3, 0x89CD):
        put(address, b"\0\0" + b"\xff" * 8, bank=0x1B)
    at = 0xA000
    for index, (song, channels) in enumerate(SONGS.items(), 1):
        header = bytearray(2)
        for pattern in channels:
            if not pattern:
                header += b"\xff\xff"
                continue
            header += struct.pack("<H", at)
            after = (0xFFFF, at) if song == FIRST_SONG else (0, 0)
            put(at, struct.pack("<3H", at + 6, *after) + pattern)
            at += 6 + len(pattern)
        put(0x90DC + song - 1, bytes((index * 10,)))
        put(0x910E + index * 10, header)


def character(bag=()):
    """The first character's record. HP 15 of 40, PP 5 of 9, one healing PSI."""
    return (struct.pack("<3x4H6B3B2H8x", 40, 9, 11, 12, 13, 14, 15, 16, 17, 1, 0, 0, 0, 15, 5)
            + bytes(bag).ljust(16, b"\0") + bytes((0, 0x80)).ljust(16, b"\0"))


def put_characters(prg):
    for i in range(party.COUNT):
        prg[party.CHARACTERS + i * 64:party.CHARACTERS + i * 64 + 64] = character()
    prg[party.SPREAD:party.SPREAD + 128] = bytes((VARIATION,)) * 128
    x, y = FEATHER_TO
    struct.pack_into("<2H", prg, party.HOOK, (x - 8) << 6, (y - 7) << 6 | 4)
    prg[party.HERBS] = HERBS


def build():
    prg, chr_ = bytearray(0x40000), bytearray(0x40000)
    for tile in range(len(chr_) // 16):  # every tile encodes its own number
        chr_[tile * 16:tile * 16 + 4] = struct.pack("<I", tile * 0x9E3779B1 & 0xFFFFFFFF)

    for chr_bank in (CHR_A, CHR_B):
        base, slot = (chr_bank >> 1 | 1) * 0x2000, chr_bank & 3
        for block, metatile in ((OPEN, 0), (WALL, 1), (BORROWED, 0x80), (FILL, 3)):
            for i in range(16):
                prg[base + slot * 0x400 + block * 16 + i] = metatile
                prg[base + 0x1000 + slot * 0x400 + block * 16 + i] |= (block & 3) << 6
        for metatile in range(4):
            for i in range(4):
                prg[base + 0x1000 + slot * 0x200 + metatile * 4 + i] |= (
                    metatile * 4 + i + chr_bank)
        prg[world.COLLISION + chr_bank * 0x80 + 1] = 0x1F

    def put_block(x, y, value):
        prg[(y >> 5) * 0x4000 + (y & 31) * 256 + x] = value

    def put_sector(sx, sy, area):
        at = ((sy >> 3) * 2 + 1) * 0x2000 + 0x1800 + (sy & 7) * 256 + sx * 4
        # The top bits belong to other tables, so they must be ignored.
        prg[at:at + 4] = bytes(b | prg[at + i] & 0xC0 for i, b in enumerate(
            (area, 7, CHR_A, CHR_B)))

    for sy in range(8, 64):
        for sx in range(64):
            put_sector(sx, sy, AREA_B)
    for x, y, area in ((100, 200, AREA_A), (300, 400, AREA_B)):
        put_sector(x >> 4, y >> 4, area)
    put_block(100 >> 2, (200 >> 2) + 1, WALL)
    # With the blocks below, this fences in x 96-103, y 196-203 (less the top left).
    for x, y in ((24, 48), (25, 48), (26, 48), (24, 49), (26, 49), (23, 50),
                 (26, 50), (24, 51)):
        put_block(x, y, WALL)
    put_block((100 >> 2) + 1, (200 >> 2) + 1, BORROWED)
    put_block((100 >> 2) + 2, (200 >> 2), 0x80 | 9)  # via saved state

    for area in (AREA_A, AREA_B):
        prg[world.AREAS + area * 16:world.AREAS + area * 16 + 16] = bytes(
            (0x0F, 0x30, 0x10, area, 0x0F, 0x16, 0x26, 0x36, 0x0F, 0x1A, 0x2A,
             0x3A, 5, 0x12, FILL, 0x32))
    for index, bank in enumerate(world.OBJECT_BANKS):
        count = (26, 17, 21)[index]
        at = bank * 0x2000
        for i in range(count):  # all lists empty...
            struct.pack_into("<H", prg, at + i * 2, 0x8000 + count * 2)
    at = 0x10 * 0x2000  # ...except number 7, with one door and one non-door
    struct.pack_into("<H", prg, at + 14, 0x8100)
    struct.pack_into("<9H", prg, at + 0x100, 0x8120, 0x8140, 0x8180, 0x81C0, 0x8200,
                     0x8240, 0x8280, 0x82C0, 0)
    x, y, to_x, to_y = DOOR
    struct.pack_into("<4H", prg, at + 0x120, x << 6 | 1, y << 6 | 2, to_x << 6 | DOOR_SONG,
                     to_y << 6 | 4)
    gift = bytes((GIFT_ITEM | GIFT_FLAG >> 8 << 7, GIFT_FLAG & 255))
    for i, thing in enumerate((
            (0x10, STATUE, STATUE_SCRIPT), (0x12, WANDERER, bytes(1)),
            (0x14, GHOST, bytes((objects.HIDE_IF_CLEAR, GHOST_FLAG, 0))),
            (objects.GIFT, GIFT, gift), None, (0x10, SHOP, SHOP_SCRIPT),
            (0x10, TELLER, TELLER_SCRIPT))):
        if not thing:
            continue  # the trigger's place, below
        kind, (x, y), rest = thing
        picture = 0x8040 if kind == objects.GIFT else 0x8000
        record = struct.pack("<3H", x << 6 | kind, y << 6 | 4, picture) + rest
        prg[at + 0x140 + i * 64:at + 0x140 + i * 64 + len(record)] = record
        # Four sprites; solid, talks (not the gift box), script at offset 6.
        prg[objects.TYPE_ATTRIBUTES + kind * 4 + 2] = 4
        prg[objects.TYPE_ATTRIBUTES + kind * 4 + 3] = (
            0x88 if kind == objects.GIFT else 0xC6)
    x, y = TRIGGER
    struct.pack_into("<2H6B", prg, at + 0x240, x << 6 | 0x1B, y << 6,
                     0x35, 9, 0x08, 8, 0, 0)
    prg[objects.TYPE_ATTRIBUTES + 0x1B * 4 + 3] = 0x44  # talks, script at offset 4
    for i in range(items.COUNT):
        struct.pack_into("<H", prg, items.ITEMS + i * 8, 0x8000)
    at = 1
    for item, (name, *data) in {
            GIFT_ITEM: (ITEM_NAME, 0x3F, 0, 0, 0, 120),
            SHOP_ITEM: (SHOP_NAME, 0x3F, 0, 0, 0, SHOP_PRICE), **GOODS}.items():
        struct.pack_into("<H4BH", prg, items.ITEMS + item * 8, 0x8000 + at, *data)
        prg[at:at + len(name)] = bytes(map(text.tile, name))
        at += len(name) + 1
    for facing in range(8):
        prg[objects.FACING_FRAMES + facing * 8] = facing // 2 * 8
    prg[objects.LIST_CHR + 7] = LIST_CHR

    struct.pack_into("<2H", prg, world.NEW_GAME_STATE + 4,
                     (START[0] - 8) << 6 | FIRST_SONG, (START[1] - 7) << 6 | 4)
    prg[world.NEW_GAME_STATE + 9] = WALL
    for frame in range(8):
        struct.pack_into("<HBB", prg, world.SPRITES + frame * 4, 0x8100, 0, 0x1D)
    for opened in range(2):  # the gift box
        struct.pack_into("<HBB", prg, world.SPRITES + 0x40 + opened * 4,
                         0x8100, opened * 8, 0x1D)
    prg[world.SPRITES + 0x100:world.SPRITES + 0x110] = bytes(
        (0x10, 0x20, 0x10, 4, 0x18, 0x20, 0x10, 5, 0x10, 0x28, 0x12, 6, 0x18, 0x28, 0x50, 7))
    prg[world.SPRITE_PALETTES:world.SPRITE_PALETTES + 16] = bytes((15, 0x30, 0x16, 0x12) * 4)
    put_characters(prg)
    put_messages(prg, chr_)
    put_music(prg)
    return NesRom(bytes(prg), bytes(chr_), 4, True)
