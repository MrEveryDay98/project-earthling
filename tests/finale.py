"""An invented ending in the source game's layout, for the synthetic ROM."""
import struct

from earthling import ending, text, world

BANKS = 0x24, 0x25, 0x20, 0x22, 0x60, 0x70  # letters, picture, figures
OTHER_FIGURES = 0x72
SONG = 3
FIRST_TEXT, LAST_TEXT, HEADING, PLAYER, LONG = range(1100, 1105)  # messages
MESSAGES = {
    FIRST_TEXT: ["Here is ", (text.STRING, 0x7478), " with a very", (text.LINE,),
                 "long line, which needs", (text.LINE,), "some more room.", (text.END,)],
    LAST_TEXT: ["Bye.", (text.END,)],
    HEADING: ["By nobody", (text.END,)],
    PLAYER: [(text.STRING, 0x7420), (text.END,)],
    LONG: ["Thisisonewordthatislong.", (text.END,)]}  # not used
COLORS = bytes((0x0F, 0x30, 0x16, 0x12, 0x0F, 0x10, 0x26, 0x36, 0x0F, 0x1A, 0x2A, 0x3A,
                0x0F, 0x21, 0x31, 0x00))
SPRITE_COLORS = bytes((0x0F, 0x28, 0x18, 0x08, 0x0F, 0x24, 0x14, 0x04) * 2)
POSES, LARGE_POSE = 0x8700, 0x8780  # frames; every second pose has other tiles
CELLS = bytes(range(16, 24))        # of the picture, in two rows
ATTRIBUTES = 0b11100100             # a palette for each quarter of 4x4 cells
LARGE_AT = 10, 5                    # its cell; 4x3 cells


def _word(code, *arguments):
    return struct.pack("<BH", code, arguments[0]) + bytes(arguments[1:])


def script():
    e = ending
    picture = (_word(e.TILES, 0x2088, 4, 2) + CELLS
               + _word(e.PALETTES, 0x23CA, 1, 1) + bytes([ATTRIBUTES]))
    colours = bytes([e.COLORS]) + COLORS
    walk = bytes([e.MOVE, 0]) + struct.pack("<H2b", 4, 1, 0)
    large_x, large_y = (n * 8 for n in LARGE_AT)

    def place(number, count, x, y, pose=POSES):
        return bytes((e.PLACE, number, count, x, y)) + struct.pack("<H", pose)
    parts = [
        bytes((e.WAIT, 20, e.SONG, SONG, e.WAIT, 10, e.ALL_BANKS, *BANKS)), picture,
        place(0, 4, 64, 80), place(1, 12, large_x + 32, large_y - 8, LARGE_POSE),
        _word(e.TEXT, FIRST_TEXT), colours, bytes((e.WAIT, 60)), walk, bytes((e.WAIT, 100, e.CLEAR)),
        _word(e.WORD, HEADING, 6, 8), _word(e.WORD, PLAYER, 7, 10), colours,
        bytes((e.WAIT, 90, e.CLEAR)),
        # Two stay in the picture while others pass in front of it.
        picture, place(0, 4, 64, 80), place(1, 4, 120, 80, POSES + 8), colours,
        bytes((e.WAIT, 20, e.SPRITE_BANK, OTHER_FIGURES)),
        place(2, 0x84, 200, 200), bytes([e.MOVE, 2]) + struct.pack("<H2b", 4, 2, 0),
        bytes((e.REPEAT, 5)), "again", bytes((e.WAIT, 20)), "loop",
        bytes((e.REMOVE, 2, e.CLEAR)),
        picture, _word(e.TEXT, LAST_TEXT), colours, bytes((e.WAIT, 30, e.END))]
    out = b""
    for part in parts:
        if part == "again":
            again = ending.SCRIPT - ending.BANK + len(out)
        else:
            out += _word(e.AGAIN, again) if part == "loop" else part
    return out


def put(prg):
    data = script()
    prg[ending.SCRIPT:ending.SCRIPT + len(data)] = data
    prg[ending.SPRITE_COLORS:ending.SPRITE_COLORS + 16] = SPRITE_COLORS
    for i in range(8):  # two of each: a figure and the same one with other tiles
        struct.pack_into("<HBB", prg, world.SPRITES + POSES - 0x8000 + i * 4, 0x8100, i * 8, 0)
    struct.pack_into("<HBB", prg, world.SPRITES + LARGE_POSE - 0x8000, 0x87C0, 0x40, 0)
    prg[world.SPRITES + 0x7C0:world.SPRITES + 0x7F0] = b"".join(
        bytes((0x10 + i % 4 * 8, 0x20 + i // 4 * 8, 0x10, i)) for i in range(12))
