"""Invented battles in the source game's layout, for the synthetic ROM."""
import dataclasses
import struct

from earthling import battle, party, ship, text, world

ACTOR, TARGET = (text.STRING, 0x0580), (text.STRING, 0x0588)
AMOUNT = (text.NUMBER, 0x0590, 2, 0)
TEXTS = 600  # text number of battle message 0
APPEARS, HITS, WON, LOST, HURT, FELL, RAN, LEVEL, GAIN = (
    0x03, 0x04, 0x0D, 0x0E, 0x0C, 0x10, 0x43, 0x82, 0x86)
END = (text.LINE,), (text.END,)
MESSAGES = {TEXTS + number: [*tokens, *END] for number, tokens in {
    APPEARS: [ACTOR, " is here."], HITS: [ACTOR, " hits."], WON: ["Well done."],
    LOST: ["Too bad."], HURT: [TARGET, (text.LINE,), " loses ", AMOUNT, "."],
    FELL: [TARGET, " falls."], RAN: [ACTOR, " leaves."], LEVEL: [ACTOR, " grows."],
    GAIN: ["Fight ", AMOUNT, "."], 0x79: [TARGET, " melts."]}.items()}

BLOB, GIANT, COWARD = 1, 2, 3  # enemies
BLOBS, ONE_GIANT, LAST, EASY_LAST = range(1, 5)  # battles
BLOB_NAME, GIANT_NAME, COWARD_NAME = "Blob", "Giant", "Coward"
BLOB_EXPERIENCE, BLOB_MONEY, CHR_BANK, SONG = 2, 25, 5, 3
SHAPE = [bytes(range(row * 4, row * 4 + 4)) for row in range(3)]
GROWTH = 100, 6  # experience of level 1: 12 * 100 / 256; gain in fight
NEXT_LEVEL = 36 * 100 // 256
DEFEAT = (330, 420)
# Sound cues of the engine and one of the script below
ATTACK, HIT, HEAVY, STRUCK, FAINT = 1, 2, 3, 16, 21
CUES = {ATTACK: (1, 11), HIT: (0, 3), HEAVY: (3, 2), STRUCK: (1, 12), FAINT: (2, 3)}
CUE_WAIT = 8
SLOT = battle.ACTIONS + 0x115 - battle.BATTLE + 0x8000  # room for scripts
SCRIPTS = {
    0x01: bytes((0x51, 0x66, 0, 0x68, HITS, 0x69, HEAVY, 0x17, 0x60, 0, 0x40, 0x06, 0)),
    0x48: bytes((0x68, RAN, 0x54, 0x11, 0)),
    0x5E: bytes((0x68, APPEARS, 0)),
}


def put(prg):
    def name(at, value):
        prg[at:at + len(value)] = bytes(map(text.tile, value))
        return 0x8000 + at

    def enemy(number, name_at, hp, offense, speed, experience=0, money=0, action=1):
        struct.pack_into("<3B4H5B8B3H2B", prg, battle.ENEMIES + number * 32, 0, 0, 0,
                         hp | 1 << 12 | 1 << 10, 0, offense, 5, 1, speed, 1, 1, 1,
                         *[action] * 8, name_at, experience, money, 0, CHR_BANK)

    enemy(BLOB, name(0xC00, BLOB_NAME), 8, 2, 5, BLOB_EXPERIENCE, BLOB_MONEY)
    enemy(GIANT, name(0xC10, GIANT_NAME), 900, 900, 200)
    enemy(COWARD, name(0xC20, COWARD_NAME), 900, 1, 200, action=0x48)  # leaves
    nobody = battle.NOBODY, 0
    for number in range(battle.GROUP_COUNT):
        members = {BLOBS: ((BLOB, 1), nobody, (BLOB, 2), (BLOB, 0x83)),
                   ONE_GIANT: (nobody, (GIANT, 0), nobody, nobody),
                   LAST: (nobody, (GIANT, 0), nobody, nobody),
                   EASY_LAST: (nobody, (COWARD, 0), nobody, nobody)}.get(number, (nobody,) * 4)
        kind = 5 if number in (LAST, EASY_LAST) else 0
        at = battle.GROUPS + number * 10
        prg[at:at + 10] = bytes((*sum(members, ()), kind << 5 | 1, SONG << 4 | 1))
    prg[battle.POSITIONS + 4:battle.POSITIONS + 8] = bytes((20, 12, 4, 26))
    prg[battle.PALETTES + 32:battle.PALETTES + 64] = bytes((0x0F, 0x30, 0x16, 0x12)) * 8

    shape = battle.SHAPES + 0x20
    for i in range(16):
        struct.pack_into("<H", prg, battle.SHAPES + i * 2,
                         shape - battle.BATTLE + 0x8000 + (3 if i == 1 else 0))
    prg[shape + 3:shape + 6] = bytes((len(SHAPE), len(SHAPE[0]), 0))
    prg[shape + 6:shape + 6 + 12] = b"".join(SHAPE)
    for i in range(1, 17):
        struct.pack_into("<H", prg, battle.OVERLAYS + i * 3 + 1, 0x8000)

    at = SLOT + 1  # a script that only ends is before the others
    for action in range(battle.ACTION_COUNT):
        script = SCRIPTS.get(action, b"")
        struct.pack_into("<H", prg, battle.ACTIONS + action * 2, at if script else SLOT)
        prg[battle.BATTLE + at - 0x8000:battle.BATTLE + at - 0x8000 + len(script)] = script
        at += len(script)
    cues = battle.ACTIONS + 0x9EE9 - 0x97FB
    for cue in range(22):
        prg[cues + cue * 4:cues + cue * 4 + 4] = bytes((*CUES.get(cue, (1, 1)), CUE_WAIT, 0))
    prg[battle.ACTION_TARGETS] = battle.OPPONENT << 4  # of action 1
    for number in range(battle.MESSAGE_COUNT):
        used = TEXTS + number in MESSAGES
        struct.pack_into("<H", prg, battle.MESSAGES + number * 2, used and TEXTS + number)
    prg[world.GROWTH + 8:world.GROWTH + 16] = bytes((GROWTH[0], 0, 0, GROWTH[1], 0, 0, 0, 0))
    prg[battle.ENCOUNTER_RATES + 1:battle.ENCOUNTER_RATES + 9] = b"\xff" * 8
    prg[battle.ENCOUNTER_LISTS + 16:battle.ENCOUNTER_LISTS + 32] = bytes((BLOBS, 0)) * 8
    for i in range(2):
        struct.pack_into("<2H", prg, party.DEFEAT + i * 4, (DEFEAT[0] - 8) << 6 | SONG,
                         (DEFEAT[1] - 7) << 6)


# What rises before the last battle: frames and what happens. 56 lines in all.
RISE = bytes((8, 0, 128, 0x80, 32, 0x82, 32, 0x81, 32, 0x80, 0))
# After it: down again by 40 lines while it shakes, shaking on, then all the way up
SINK = bytes((8, 0, 128, 0xC0, 32, 0xC4, 0))
SHAKE = bytes((16, 0x04, 0))
RUSH = bytes((32, 0xA0, 32, 0xA0, 200, 0xA0, 0))
SHIP_ROWS = 90
RISEN = 6
RISE_FIRST = 5  # * 16 is the first line on screen
FULL, EDGE, STONE = 1, 2, 3  # tiles


def put_ship(prg, chr_):
    prg[ship.FADE], prg[ship.FIRST] = 0x28, RISE_FIRST
    prg[ship.FIRST_AFTER] = RISE_FIRST + RISEN // 2
    scripts = RISE + SINK + SHAKE + RUSH
    prg[ship.SCRIPTS:ship.SCRIPTS + len(scripts)] = scripts
    prg[ship.FLASHES:ship.FLASHES + 4] = bytes((0x0F, 0x16, 0x30, 0x12))
    prg[ship.PALETTES:ship.PALETTES + 16] = bytes((0x0F, 0x12, 0x30, 0x10)) * 4
    for tile, pattern in enumerate((bytes(16), b"\xff" * 16, b"\xff" * 8 + bytes(8))):
        chr_[ship.TILES + tile * 16:ship.TILES + tile * 16 + 16] = pattern
    names = bytearray(4 * 0x400)
    for y in range(ship.GROUND_ROWS):
        names[y * 32:y * 32 + 32] = bytes(STONE + (x + y) % 5 for x in range(32))
    for y in range(7):  # a wide thing, then something below it
        row = bytes((0,) * 4 + (EDGE,) + (FULL,) * 22 + (EDGE,) + (0,) * 4)
        names[0x400 + y * 32:0x420 + y * 32] = row if y < 6 else bytes(range(32))
    chr_[ship.NAMES:ship.NAMES + len(names)] = names


def dangerous(rom):
    """The ROM with battles at nearly every step in object list 7."""
    prg = bytearray(rom.prg)
    prg[battle.ENCOUNTER_AREAS + 7] = 1 << 3 | 1
    return dataclasses.replace(rom, prg=bytes(prg))


def peaceful(rom):
    """The ROM without random battles."""
    prg = bytearray(rom.prg)
    prg[battle.ENCOUNTER_RATES:battle.ENCOUNTER_RATES + 9] = bytes(9)
    return dataclasses.replace(rom, prg=bytes(prg))


def with_statue(rom, number, first=b""):
    """The ROM with a statue that starts a battle, then states a number. It can do
    something else first."""
    prg, statue = bytearray(rom.prg), 0x20140
    script = bytes((0x0A, 14 + len(first), *first, 0x44, number, 0x57, 0x08, 7, 0, 0x00))
    prg[statue + 6:statue + 6 + len(script)] = script
    return dataclasses.replace(rom, prg=bytes(prg))


def with_wide_blobs(rom):
    """Blobs so wide that three overlap: ovals of 64x24 pixels with a black hole. The left
    half has two colours and the right one all three."""
    prg, chr_ = bytearray(rom.prg), bytearray(rom.chr)
    shape = battle.SHAPES + 0x23
    prg[shape:shape + 3 + 24] = bytes((3, 8, 0, *range(24)))
    for tile in range(24):
        for row in range(8):
            planes = [0, 0]
            for column in range(8):
                x, y = tile % 8 * 8 + column - 31.5, tile // 8 * 8 + row - 11.5
                distance = (x / 26) ** 2 + (y / 9.5) ** 2
                if 0.2 < distance < 1:
                    colour = 1 + (x + y) % 3 if x > 0 else 1 + (x + y) % 2
                    for bit in 0, 1:
                        planes[bit] |= (int(colour) >> bit & 1) << 7 - column
            at = CHR_BANK * 0x400 + tile * 16 + row
            chr_[at], chr_[at + 8] = planes
    return dataclasses.replace(rom, prg=bytes(prg), chr=bytes(chr_))
