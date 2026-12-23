"""Builds a synthetic ROM with original content in the source game's layout."""
import struct

from earthling import text, world
from earthling.ines import NesRom

START = (100, 200)
DOOR = (103, 200, 300, 400)  # x, y, to_x, to_y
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
                else:
                    out += bytes(token[1:])
        if out:
            prg[text.POINTERS + number * 3:text.POINTERS + number * 3 + 3] = (
                at.to_bytes(3, "little"))
            chr_[text.SCRIPT + at:text.SCRIPT + at + len(out)] = out
            at += len(out)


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
    struct.pack_into("<3H", prg, at + 0x100, 0x8110, 0x8120, 0)
    x, y, to_x, to_y = DOOR
    struct.pack_into("<4H", prg, at + 0x110, x << 6 | 1, y << 6 | 2, to_x << 6, to_y << 6 | 4)
    struct.pack_into("<4H", prg, at + 0x120, 5 << 6 | 0x10, 5 << 6, 0, 0)

    struct.pack_into("<2H", prg, world.NEW_GAME_STATE + 4,
                     (START[0] - 8) << 6 | 3, (START[1] - 7) << 6 | 4)
    prg[world.NEW_GAME_STATE + 9] = WALL
    for frame in range(8):
        struct.pack_into("<HBB", prg, world.SPRITES + frame * 4, 0x8100, 0, 0x1D)
    prg[world.SPRITES + 0x100:world.SPRITES + 0x110] = bytes(
        (0x10, 0x20, 0x10, 4, 0x18, 0x20, 0x10, 5, 0x10, 0x28, 0x12, 6, 0x18, 0x28, 0x50, 7))
    prg[world.SPRITE_PALETTES:world.SPRITE_PALETTES + 16] = bytes((15, 0x30, 0x16, 0x12) * 4)
    put_messages(prg, chr_)
    return NesRom(bytes(prg), bytes(chr_), 4, True)
