"""Builds a synthetic ROM with original content in the source game's layout."""
import struct

from earthling import items, objects, party, text, title, world
from earthling.ines import NesRom
from tests import fights, finale

START = (100, 200)
FIRST_SONG, DOOR_SONG = 3, 5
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
SOUP, STICK, CLUB, WHISTLE, FEATHER, CHART, CRUMBS = range(20, 27)
MEND, HOP = items.PSI + 8, items.PSI + 9
# name, flags, equipment, field action, battle action, price
GOODS = {
    SOUP: ("Soup", 0x7F, 0, 0x0B, 0, 8), STICK: ("Stick", 0x01, 5, 0, 0, 30),
    CLUB: ("Club", 0x01, 9, 0, 0, 40), WHISTLE: ("Whistle", 0x81, 0, 0x01, 0, 0),
    FEATHER: ("Feather", 0x01, 0, 0x1E, 0, 0), CHART: ("Chart", 0x01, 0, 0x22, 0, 0),
    CRUMBS: ("Crumbs", 0x01, 0, 0x1F, 0, 0), MEND: ("Mend", 1, 0xFF, 0x27, 0, 3 << 8),
    HOP: ("Hop", 1, 0xFF, 0x26, 0, 2 << 8)}
FEATHER_TO = (300, 400)
# Places to hop to: their names, positions and facings.
PLACES = {0: ("Hill", (260, 330), 4), 3: ("Lake", (300, 420), 2), 5: ("Moon", (200, 380), 0)}
SOOT_TILES = 0xEC
HERBS, VARIATION = 7, 10
# Talking to the statue: a question; yes reveals the ghost and states a number.
STATUE_SCRIPT = bytes((
    0x0A, 26, 0x08, 5, 0, 0x09, 22,              # record offsets 6-12
    0x10, GHOST_FLAG, 0x1D, 250, 0, 0x08, 7, 0,  # 13-20
    0x00, 0x08, 8, 0, 0x00,                      # 21-25; "no" jumps to 22
    0x0B, 32, 0x08, 8, 0, 0x00,                  # 26-31
    0x0D, WHISTLE, 38, 0x08, 5, 0, 0x00))        # 32-38
CLERK = (113, 193)
CLERK_SCRIPT = bytes((0x0A, 12, 0x66, 0x08, 10, 0, 0x00))  # asks the player's name, says it
# A stage of its own, all in area B.
GUIDE = (200, 300)  # leads the player along a path
GUIDE_PATH = bytes((0x72, 2, 0x30, 3, 0x32, 2, 0xF6, 1, 0))
GUIDE_SCRIPT = bytes((0x0A, 18, 0x3E, 0x00, 0x87, 0x08, 8, 0,
                      0x10, 235, 0x10, 237, 0x00))  # opens two of the places
# Two members join, or the first of them leaves. Joining goes on to select a
# character who is not in the party.
JOINER, JOINED = (239, 302), 10
JOINER_SCRIPT = bytes((
    0x0A, 34, 0x12, JOINED, 18, 0x43, 2, 34, 0x08, 8, 0, 0x00,     # record offsets 6-17
    0x42, 2, 34, 0x42, 3, 34, 0x19, 5, 0x1A, 5, 34, 0x10, JOINED,  # 18-30
    0x08, 7, 0, 0x00))
WARPER, WARP_TO = (240, 301), (250, 320)  # shakes, flashes, darkens, then warps
WARPER_SCRIPT = bytes((0x0A, 19, 0x69, 0x68, 0x67, 0x3C, 6, 0x3D)) + struct.pack(
    "<2HB", WARP_TO[0] << 6, WARP_TO[1] << 6 | 2, 0)
SPINNER, SHAKER = (252, 322), (248, 322)
MARKER, MARKED = (245, 298), 11  # sets this flag when near
FLEER = (240, 297)  # runs away if the flag is set
FLEER_SCRIPT = bytes((0x0A, 13, 0x12, MARKED, 13, 0x3B, 0x26, 0x00))
PILOT = (239, 308)  # flies the party 19 to the left
PILOT_PATHS = bytes((0x16, 14, 0)), bytes((0x16, 5, 0))
PILOT_SCRIPT = bytes((0x0A, 19, 0x47, 6, 0x3E, 0x10, 0x87, 0x4D, 0x3E, 0x18, 0x87, 0x4C, 4, 0x00))
# Brings in the large member; then hides the party and makes the ground shake.
GIANT, MET = (239, 313), 12
GIANT_SCRIPT = bytes((
    0x0A, 27, 0x12, MET, 19, 0x10, 0xFF, 0x10, 0xF8, 0x08, 8, 0, 0x00,  # offsets 6-18
    0x42, 6, 27, 0x10, MET, 0x08, 8, 0, 0x00))
# Opens a wall, puts a weapon aside, goes elsewhere, where crumbs then lead back to,
# and returns the weapon.
KEEPER, STORY_BLOCK = (243, 318), (244 >> 2, 316 >> 2)
KEEPER_SCRIPT = bytes((0x0A, 26, 0x17, 0x1B, 0, 0x62, 27, 0x3D)) + struct.pack(
    "<2H", WARP_TO[0] << 6 | 5, WARP_TO[1] << 6 | 2) + bytes((
    0x4E, 0x63, 27, 0x2D, 27, 0x08, 7, 0, 0x00, 0x08, 8, 0, 0x00))
# A concert, whose other picture has other tiles. The second place is invisible: it
# throws sparks, says something, and plays a melody.
SINGER, SINGER_TILES = (244, 313), (0xD0, 0xD8)
SINGER_SCRIPT = bytes((0x0A, 11, 0x64, 0x5A, FIRST_SONG, 0x00))
SPARKLER, SPARK_TILE, STONE_TILES = (244, 309), 0xE4, 0xE8
MELODY, MELODY_FRAMES = 0x24, 64
SPARKLER_SCRIPT = bytes((0x0A, 17, 0x6A, 0x08, 8, 0, 0x5A, MELODY, 0x04, MELODY_FRAMES,
                         0x5A, FIRST_SONG, 0x00))
# Sells a train ride: along a bend, then a straight stretch elsewhere.
STATION, TICKET = (220, 300), 0x90
STATION_SCRIPT = bytes((0x0A, 11, 0x25, TICKET, 0x4A, 0x00))
RIDE_FROM, RIDE_OVER, RIDE_TO = (230, 330), (260, 330), (220, 302)
TANK, TANK_STOP = (271, 300), (280, 301)  # it drives on TRACK only
TANK_SCRIPT = bytes((0x0A, 10, 0x48, 2, 0x00))
TRACK_BLOCKS, STAIRS_BLOCK = ((68, 75), (69, 75), (70, 75)), (77, 75)
LIST_CHR = 0x62
DOOR = (103, 200, 300, 400)  # x, y, to_x, to_y
AREA_A, AREA_B, AREA_C = 1, 2, 3
INDOORS = (330, 400)  # in area C, where maps don't work
CHR_A, CHR_B = 4, 5
OPEN, WALL, BORROWED, FILL, TRACK, STAIRS = range(6)  # block numbers


# Original test messages: id -> tokens.
BULLET = text.char(0xC0)
MESSAGES = {
    901: [BULLET + "Testing the window", (text.LINE,), " with a long line here",
          (text.LINE,), " and here.", (text.LINE,), (text.PAUSE,),
          BULLET + "Page two.", (text.LINE,), (text.END,)],
    903: [BULLET + "All is well.", (text.LINE,), (text.END,)],
    5: [BULLET + "Hi ", (text.STRING, 0x7478), "!", (text.LINE,), (text.END,)],
    6: [(text.MOVE, 3, 4), "Credits", (text.LINE,), (text.END,)],
    7: [BULLET + "I count ", (text.NUMBER, 0x2A, 2, 0), ".", (text.LINE,), (text.END,)],
    8: [BULLET + "Oh well.", (text.LINE,), (text.END,)],
    10: [BULLET + "So ", (text.STRING, 0x7420), (text.LINE,), " eats ", (text.STRING, 0x7689), ".",
        (text.LINE,), (text.END,)],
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
    1742: [BULLET + "No use.", (text.LINE,), (text.END,)],
    1743: [BULLET + "Unfolded.", (text.LINE,), (text.END,)],
    929: [BULLET + "Nothing left.", (text.LINE,), (text.END,)],
    **fights.MESSAGES, **finale.MESSAGES,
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
MELODY_NOTE, MISSING_NOTE = 60, 100  # song 1: melody n is one note, n semitones higher
ENVELOPE = (8, 6, 5, 4)  # then the instrument's level
BEND = (0, 1, 1, 2, 1, 0, -1, -1, -2, -1)


def _code(text):
    return bytes.fromhex("".join(line.split("#")[0] for line in text.split("\n")))


# Stands in for the sound driver, at $8000: every effect is one note of 6 frames whose
# pitch is its number. Those of the triangle also depend on the random number in $BB.
DRIVER = _code("""
    4c0980 606060 606060    # jmp frame; reset: rts
    a204                    # frame: ldx #4
    bdf007 f033             # loop: lda $07f0,x; beq play
    9df807 a906 9de007      # sta $07f8,x; lda #6; sta $07e0,x: frames left
    bc5680                  # ldy channel,x
    bdf807 290f 09f0 990040 # lda $07f8,x; and #15; ora #$f0; sta $4000,y: volume
    a908 990140             # lda #8; sta $4001,y
    a5bb 3d5b80             # lda $bb; and mask,x
    1df807 0980 990240      # ora $07f8,x; ora #$80; sta $4002,y
    a901 990340             # lda #1; sta $4003,y
    a900 9df007 f00f        # lda #0; sta $07f0,x; beq next
    bdf807 f00a             # play: lda $07f8,x; beq next
    dee007 d005             # dec $07e0,x; bne next
    a900 9df807             # lda #0; sta $07f8,x
    ca 10b6 60              # next: dex; bpl loop; rts
    0c00000800              # channel: noise, pulse, unused, triangle, both
    0000001f00              # mask
""")


def put_music(prg):
    def put(address, data, bank=0x1C):
        at = (bank if address < 0xA000 else 0x1D) * 0x2000 + address % 0x2000
        prg[at:at + len(data)] = data

    put(0x8000, DRIVER)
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

    # Song 1 is for the triangle. Its list is made from these two in RAM.
    put(0x90DC, bytes((index * 10 + 10,)))
    put(0x910E + index * 10 + 10, struct.pack("<2x4H", 0xFFFF, 0xFFFF, 0x076C, 0xFFFF))
    melodies = [bytes((0xB0, MELODY_NOTE + n * 2, 0)) for n in range(8)]
    parts = [bytes((0x9F, 0x80, 0, 0)), bytes((0xB1, MISSING_NOTE, 0x02, 0)), *melodies]
    addresses = []
    for part in parts:
        addresses.append(at)
        put(at, part)
        at += len(part)
    put(0x80E6, struct.pack("<10H", addresses[0], *addresses[1:2] * 8, 0))
    put(0x8238, struct.pack("<8H", *addresses[2:]))


def character(bag=(), sprites=4, frames=0x8000, psi=0x80):
    """A character's record. HP 15 of 40, PP 5 of 9, one healing PSI, drawn like
    the actors by default."""
    return (struct.pack("<3x4H6B3B2H5xBH", 40, 9, 11, 12, 13, 14, 15, 16, 17, 1, 0, 0, 0, 15, 5,
                        sprites, frames)
            + bytes(bag).ljust(16, b"\0") + bytes((0, psi)).ljust(16, b"\0"))


# The large one: 5 rows of 2 sprites, with other tiles for every other frame. The
# two legs differ in the last rows of the walking picture.
LARGE = {"sprites": 10, "frames": 0x8400}
LARGE_TILES = 0xB0, 0xC0


def characters():
    return character() * 5 + character(**LARGE) + character()


def put_large_character(prg, chr_):
    at = world.SPRITES + LARGE["frames"] - 0x8000
    for frame in range(8):
        entry = struct.pack("<HBB", 0x8500, LARGE_TILES[frame & 1], 0x1D)
        for fainted in (0, objects.FAINTED):
            prg[at + fainted + frame * 4:at + fainted + frame * 4 + 4] = entry
    for i in range(10):
        prg[at + 0x100 + i * 4:at + 0x104 + i * 4] = bytes(
            (0x10 + (i & 1) * 8, (i >> 1) * 8, 0x10, i))
    first, other = (bank * 0x400 for bank in objects.ROBOT_CHR)
    end = (LARGE_TILES[1] + 6 - 128) * 16
    chr_[other:other + end] = chr_[first:first + end]


def put_characters(prg):
    prg[party.CHARACTERS:party.CHARACTERS + party.COUNT * 64] = characters()
    prg[party.SPREAD:party.SPREAD + 128] = bytes((VARIATION,)) * 128
    x, y = FEATHER_TO
    struct.pack_into("<2H", prg, party.HOOK, (x - 8) << 6, (y - 7) << 6 | 4)
    prg[party.HERBS] = HERBS


# Original texts for the screens before the game.
QUESTIONS = (("Who is", "this one?"), ("Who is", "this two?"), ("A third", "name?"),
             ("One", "more?"), ("Which", "soup?"))
LETTERS = "ABCDEFG HIJKLMN", "OPQRSTU VWXYZ.'", "abcdefg hijklmn", "opqrstu vwxyz-:"
TAKEN = "Bob", "Abigail"
PROLOGUE = (("Once there was", "a test, and", "it passed.", " ", "It was short."),
            ("The end", " ", "of it."))
TITLE_SONG = 5
LOGO, NOTICE = 0x90, 0xF0  # first tiles
PORTRAIT = 0x8000 + 0x300


def block(*parts):
    """A text block: strings, and codes from text.py with their arguments."""
    out = bytearray()
    for part in parts:
        if isinstance(part, str):
            out += bytes(map(text.tile, part))
        elif isinstance(part, bytes):
            out += part
        else:
            out += bytes((_CODES[part[0]], *part[1:]))
    return bytes(out) + b"\0"


def lines(*parts):
    return block(*[x for part in parts for x in ((text.LINE,), part)][1:])


def put_title(prg, chr_):
    def put(data, at, value):
        data[at:at + len(value)] = value

    line = (text.REPEAT, text.tile("L"), 19)
    put(prg, title.CREDITS[0], block((text.MOVE, 13, 11), "First", (text.LINE,), line))
    put(prg, title.CREDITS[1], block((text.MOVE, 0, 11), line, (text.LINE,), "Second"))
    put(prg, title.TITLE, block((text.MOVE, 8, 7), bytes((LOGO, LOGO + 1)), (text.LINE,),
                                bytes((LOGO,)), (text.MOVE, 7, 23), bytes((NOTICE,))))
    prg[title.TITLE_SONG] = TITLE_SONG
    for at in (title.CREDITS_BANKS, title.TITLE_BANKS):
        put(prg, at, bytes((0x42, 0x72, 0x7C, 0x41, 0xD8, 0xD9)))
    for at in (title.CREDITS_PALETTES, title.TITLE_PALETTES):
        put(prg, at, bytes((0x0F, 0x21, 0x30, 0x16)) * 8)
    for frame in range(title.GLOBE_FRAMES):
        struct.pack_into("<HB", prg, title.GLOBE + frame * 4, 0x9800, frame * 4)
    for i in range(16):
        prg[world.SPRITES + 0x1800 + i * 4 + 3] = i >> 2 << 4 | i & 3
    put(prg, title.MAP_BANKS, bytes((0, 0x78, 0x58, 0x59, 0x5A, 0)))
    put(prg, title.MAP_PALETTES, bytes((0x0F, 0x36, 0x30, 0x2A)) * 5)
    names = bytearray(i % 7 + (i >> 5) for i in range(0x3C0)) + bytes((0xE4,)) * 64
    put(chr_, title.MAP_NAMES * title.CHR_BANK, names)

    at = title.PROLOGUE[1] + 0x40  # room for the texts of the questions
    for i, question in enumerate(QUESTIONS):
        struct.pack_into("<2H", prg, title.QUESTIONS + i * 6, PORTRAIT if i < 4 else 0,
                         at - title.QUESTIONS + 0x62CA)
        put(prg, at, lines(*question))
        at += 40
    struct.pack_into("<HBB", prg, world.SPRITES + 0x300, 0x8100, 4, 0)
    for i, row in enumerate(LETTERS):
        put(prg, title.LETTERS + i * 16, block(row))
    put(prg, title.REFUSAL, lines("Not", "that."))
    put(prg, title.REASON, lines("It is", "taken."))
    taboo = [name.ljust(7, "?") for name in TAKEN]
    put(prg, title.TABOO, lines(*taboo, "")[:-1] + b"\0")
    for at, page in zip(title.PROLOGUE, PROLOGUE):
        put(prg, at, lines(*page))
    put(chr_, title.FOOD_LABEL, block("Best soup: ")[:-1] + bytes((title.FOOD_LABEL_END,)))
    put(chr_, title.OK_LABEL, block("Good? ")[:-1] + bytes((title.OK_LABEL_END,)))


def put_ride(prg):
    def place(position, facing=2):
        return struct.pack("<2H", position[0] << 6, position[1] << 6 | facing)

    struct.pack_into("<H", prg, 0x25DE6, 0x9E00)
    ride = (bytes((0x12, 4, 0x13, 3, 1)) + place(RIDE_OVER)
            + bytes((0x12, 5, 0x90, 2, 0)) + place(RIDE_TO))
    prg[0x25E00:0x25E00 + len(ride)] = ride
    GOODS[TICKET] = ("Ride", *place(RIDE_FROM), 0)
    for i, (name, position, facing) in PLACES.items():
        GOODS[0x80 + i] = (name, *place(position, facing), 0)


def build():
    prg, chr_ = bytearray(0x40000), bytearray(0x40000)
    for tile in range(len(chr_) // 16):  # every tile encodes its own number
        chr_[tile * 16:tile * 16 + 4] = struct.pack("<I", tile * 0x9E3779B1 & 0xFFFFFFFF)

    for chr_bank in (CHR_A, CHR_B):
        base, slot = (chr_bank >> 1 | 1) * 0x2000, chr_bank & 3
        for block, metatile in ((OPEN, 0), (WALL, 1), (BORROWED, 0x80), (FILL, 3),
                                (TRACK, 2), (STAIRS, 4)):
            for i in range(16):
                prg[base + slot * 0x400 + block * 16 + i] = metatile
                prg[base + 0x1000 + slot * 0x400 + block * 16 + i] |= (block & 3) << 6
        for metatile in range(4):
            for i in range(4):
                prg[base + 0x1000 + slot * 0x200 + metatile * 4 + i] |= (
                    metatile * 4 + i + chr_bank)
        prg[world.COLLISION + chr_bank * 0x80 + 1] = 0x1F
        prg[world.COLLISION + chr_bank * 0x80 + 2] = 0x50
        prg[world.COLLISION + chr_bank * 0x80 + 4] = 0x80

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
    for x, y, area in ((100, 200, AREA_A), (300, 400, AREA_B), (*INDOORS, AREA_C)):
        put_sector(x >> 4, y >> 4, area)
    put_block(100 >> 2, (200 >> 2) + 1, WALL)
    # With the blocks below, this fences in x 96-103, y 196-203 (less the top left).
    for x, y in ((24, 48), (25, 48), (26, 48), (24, 49), (26, 49), (23, 50),
                 (26, 50), (24, 51)):
        put_block(x, y, WALL)
    put_block((100 >> 2) + 1, (200 >> 2) + 1, BORROWED)
    for x, y in TRACK_BLOCKS:
        put_block(x, y, TRACK)
    put_block(*STAIRS_BLOCK, STAIRS)
    put_block((100 >> 2) + 2, (200 >> 2), 0x80 | 0x1B)  # via saved state
    put_block(*STORY_BLOCK, 0x80 | 0x1B)

    for area in (AREA_A, AREA_B, AREA_C):
        prg[world.AREAS + area * 16:world.AREAS + area * 16 + 16] = bytes(
            (0x0F, 0x30, 0x10, area, 0x0F, 0x16, 0x26, 0x36, 0x0F, 0x1A, 0x2A,
             0x3A, 5, 0x12, FILL, 0x32))
    for index, bank in enumerate(world.OBJECT_BANKS):
        count = (26, 17, 21)[index]
        at = bank * 0x2000
        for i in range(count):  # all lists empty...
            struct.pack_into("<H", prg, at + i * 2, 0x8000 + count * 2)
    at = 0x10 * 0x2000  # ...except number 7, with one door and one non-door
    struct.pack_into("<H", prg, at + 14, 0x8040)
    struct.pack_into("<25H", prg, at + 0x40, 0x8120, *range(0x8140, 0x8700, 64), 0)
    x, y, to_x, to_y = DOOR
    struct.pack_into("<4H", prg, at + 0x120, x << 6 | 1, y << 6 | 2, to_x << 6 | DOOR_SONG,
                     to_y << 6 | 4)
    gift = bytes((GIFT_ITEM | GIFT_FLAG >> 8 << 7, GIFT_FLAG & 255))
    for i, thing in enumerate((
            (0x10, STATUE, STATUE_SCRIPT), (0x12, WANDERER, bytes(1)),
            (0x14, GHOST, bytes((objects.HIDE_IF_CLEAR, GHOST_FLAG, 0))),
            (objects.GIFT, GIFT, gift), None, (0x10, SHOP, SHOP_SCRIPT),
            (0x10, TELLER, TELLER_SCRIPT), (0x10, CLERK, CLERK_SCRIPT),
            (0x10, GUIDE, GUIDE_SCRIPT),
            (0x10, JOINER, JOINER_SCRIPT), (0x10, WARPER, WARPER_SCRIPT),
            (0x28, SPINNER, bytes(1)), (0x21, SHAKER, bytes(1)),
            (0x10, FLEER, FLEER_SCRIPT), (0x10, STATION, STATION_SCRIPT),
            (0x10, TANK, TANK_SCRIPT))):
        if not thing:
            continue  # the trigger's place, below
        kind, (x, y), rest = thing
        picture = {objects.GIFT: 0x8040, 0x28: 0x8030}.get(kind, 0x8000)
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
    x, y = TANK_STOP
    struct.pack_into("<2H5B", prg, at + 0x540, x << 6 | 0x1B, y << 6, 0x35, 8, 0x4C, 4, 0)
    x, y = MARKER
    struct.pack_into("<2H2B", prg, at + 0x580, x << 6 | objects.MARKER, y << 6, MARKED, 0)
    prg[objects.TYPE_ATTRIBUTES + objects.MARKER * 4 + 3] = 0x45
    prg[at + 0x700:at + 0x700 + len(GUIDE_PATH)] = GUIDE_PATH
    x, y = PILOT
    struct.pack_into("<3H", prg, at + 0x5C0, x << 6 | 0x10, y << 6 | 4, 0x8000)
    prg[at + 0x5C6:at + 0x5C6 + len(PILOT_SCRIPT)] = PILOT_SCRIPT
    for i, path in enumerate(PILOT_PATHS):
        prg[at + 0x710 + i * 8:at + 0x710 + i * 8 + len(path)] = path
    x, y = GIANT
    struct.pack_into("<3H", prg, at + 0x600, x << 6 | 0x10, y << 6 | 4, 0x8000)
    prg[at + 0x606:at + 0x606 + len(GIANT_SCRIPT)] = GIANT_SCRIPT
    x, y = KEEPER
    struct.pack_into("<3H", prg, at + 0x640, x << 6 | 0x10, y << 6 | 4, 0x8000)
    prg[at + 0x646:at + 0x646 + len(KEEPER_SCRIPT)] = KEEPER_SCRIPT
    x, y = SINGER
    struct.pack_into("<3H", prg, at + 0x680, x << 6 | 0x10, y << 6 | 4, 0x8600)
    prg[at + 0x686:at + 0x686 + len(SINGER_SCRIPT)] = SINGER_SCRIPT
    x, y = SPARKLER
    struct.pack_into("<2H", prg, at + 0x6C0, x << 6 | 0x1B, y << 6)
    prg[at + 0x6C4:at + 0x6C4 + len(SPARKLER_SCRIPT)] = SPARKLER_SCRIPT
    put_ride(prg)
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
    prg[world.NEW_GAME_STATE + 0x1B] = WALL
    for frame in range(8):
        struct.pack_into("<HBB", prg, world.SPRITES + frame * 4, 0x8100, 0, 0x1D)
        struct.pack_into("<HBB", prg, world.SPRITES + 0x600 + frame * 4, 0x8100,
                         SINGER_TILES[frame & 1], 0x1D)
        struct.pack_into("<HBB", prg, world.SPRITES + 0x620 + frame * 4, 0x8100, frame * 8, 0x1D)
    for opened in range(2):  # the gift box
        struct.pack_into("<HBB", prg, world.SPRITES + 0x40 + opened * 4,
                         0x8100, opened * 8, 0x1D)
    for entry, tiles in zip(objects.SPARKS, (SPARK_TILE, STONE_TILES)):
        struct.pack_into("<HBB", prg, world.SPRITES + entry - 0x8000, 0x8100, tiles, 0x1D)
    struct.pack_into("<HBB", prg, world.SPRITES + objects.SOOT - 0x8000, 0x8100, SOOT_TILES, 0x1D)
    prg[world.SPRITES + 0x100:world.SPRITES + 0x110] = bytes(
        (0x10, 0x20, 0x10, 4, 0x18, 0x20, 0x10, 5, 0x10, 0x28, 0x12, 6, 0x18, 0x28, 0x50, 7))
    prg[world.SPRITE_PALETTES:world.SPRITE_PALETTES + 16] = bytes((15, 0x30, 0x16, 0x12) * 4)
    put_characters(prg)
    put_large_character(prg, chr_)
    put_messages(prg, chr_)
    put_music(prg)
    put_title(prg, chr_)
    fights.put(prg)
    fights.put_ship(prg, chr_)
    finale.put(prg)
    return NesRom(bytes(prg), bytes(chr_), 4, True)
