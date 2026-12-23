"""Packs what the engine's battles need. Formats: docs/battle-format.md.

Two assets: the data, whose fixed offsets are in engine/battle.h, and the texts.
"""
import struct

from . import battle, dialogue, gfx, text
from .world import GROWTH

COLUMNS = 20  # of the screen
ENEMY_NAMES = 0x18  # where a record points to its name
ENEMY_TEXTS = 1300  # what checking an enemy says
# The action scripts with their tables, then the sound of each cue, in the bank
CODE = 0x17FB, 0x1EE9 + 22 * 4
AREAS = 64

# In the texts
LINE, INDENT, PAUSE = 1, 2, 3
INSERTS = {0x0580: 0x10, 0x0588: 0x11, 0x6D04: 0x12, 0x0592: 0x14, 0x670A: 0x15, 0x7478: 0x15}
ITEM, NUMBER = 0x12, 0x13
SPACE = 0x16
ARROW = text.char(0xFF)


def place(widths):
    """Tile columns, rows moved up, and pixels to scroll, for enemies side by side.

    Wide groups overlap, with every second enemy further back.
    """
    spare, n = COLUMNS - sum(widths), len(widths)
    if spare < 0:
        last = COLUMNS - widths[-1]
        return ([(2 * last * i + n - 2) // (2 * n - 2) for i in range(n)],
                [i % 2 * 2 for i in range(n)], 0)
    gap = spare // (n + 1)
    left = spare - gap * (n - 1)
    columns, at = [], (left + 1) // 2
    for width in widths:
        columns.append(at)
        at += width + gap
    return columns, [0] * n, left % 2 * 4


def layout(prg, group, enemies):
    """Where the port puts a group's members: {member: column} and {member: rows moved up}."""
    columns, raised, _ = _place(prg, group, enemies)
    return columns, raised


def _place(prg, group, enemies):
    ground = battle.positions(prg, group.formation)
    order = sorted((i for i, m in enumerate(group.members) if m), key=lambda i: ground[i])
    columns, raised, scroll = place([
        len(battle.shape(prg, enemies[group.members[i].enemy].shape)[1][0]) for i in order])
    return dict(zip(order, columns)), dict(zip(order, raised)), scroll


def _groups(prg, enemies):
    out = bytearray()
    for group in battle.groups(prg):
        columns, raised, scroll = _place(prg, group, enemies)
        where = {i: x | raised[i] << 5 for i, x in columns.items()}
        for i, member in enumerate(group.members):
            out += (bytes((member.enemy, member.letter | member.waiting << 7, where[i]))
                    if member else bytes((battle.NOBODY, 0, 0)))
        out += bytes((group.kind, group.palettes, group.song, scroll))
    return bytes(out)


def _colours(nes):
    return struct.pack(f"<{len(nes)}H", *(gfx.rgb555(*gfx.nes_rgb(c)) for c in nes))


def _overlay(prg, number):
    """Count, then dx, dy, tile and Game Boy attributes of each sprite."""
    sprites = battle.overlay(prg, number)
    out = bytearray((len(sprites),))
    for dx, dy, tile, flags in sprites:
        if tile > 127:
            raise ValueError(f"overlay {number} uses unexpected tiles")
        out += bytes((dx & 255, dy & 255, tile,
                      flags & 3 | 8 | flags >> 1 & 0x20 | flags >> 1 & 0x40 | flags << 2 & 0x80))
    return bytes(out)


def _data(prg):
    enemies = battle.enemies(prg)
    records = bytearray(prg[battle.ENEMIES:][:len(enemies) * 32])
    code = prg[battle.BATTLE + CODE[0]:battle.BATTLE + CODE[1]]
    shapes, overlays = bytearray(16 * 2), bytearray(17 * 2)
    fixed = [records, _groups(prg, enemies),
             b"".join(_colours(battle.palettes(prg, i)) for i in range(16)), shapes, overlays,
             bytes(battle.encounter_rates(prg)), prg[battle.ENCOUNTER_AREAS:][:AREAS],
             prg[battle.ENCOUNTER_LISTS:][:512], bytes(battle.repel_levels(prg)),
             prg[GROWTH:][:64], code]
    end = sum(map(len, fixed))
    tail = bytearray(b"\0")  # an empty name

    def add(blob):
        tail.extend(blob)
        return end + len(tail) - len(blob)

    for number, enemy in enumerate(enemies):
        struct.pack_into("<H", records, number * 32 + ENEMY_NAMES,
                         add(enemy.name + b"\0") if enemy.name else end)
    for number in range(16):
        rows = battle.shape(prg, number)[1]
        struct.pack_into("<H", shapes, number * 2, add(
            bytes((len(rows), len(rows[0]) if rows else 0)) + b"".join(rows)))
    for number in range(17):
        struct.pack_into("<H", overlays, number * 2, add(_overlay(prg, number)))
    return b"".join(fixed) + bytes(tail)


def encode(tokens):
    """Words for the engine to wrap: it knows how long the names are."""
    out = bytearray()
    for number, (wait, lines) in enumerate(dialogue.paragraphs(tokens, margin=True)):
        words = dialogue.words(lines)
        if number and words:
            out.append(LINE)
        if wait:
            out.append(PAUSE)
        first = lines[0][0] if lines[0] and isinstance(lines[0][0], str) else ""
        margin = len(first) - len(first.lstrip(" "))
        if margin:
            out += bytes((INDENT,)) + bytes((SPACE,)) * (margin - 1)
        for i, word in enumerate(words):
            if i:
                out.append(text.tile(" "))
                if words[i - 1] == [ARROW]:
                    out.append(INDENT)
            for atom in word:
                if isinstance(atom, str):
                    out += bytes(map(text.tile, atom))
                else:
                    out.append(INSERTS.get(atom[1], ITEM if atom[0] == text.STRING else NUMBER))
    return bytes(out) + b"\0"


def _texts(rom):
    script = text.Text(rom)
    numbers = battle.messages(rom.prg) + [ENEMY_TEXTS + i for i in range(battle.ENEMY_COUNT)]
    index, out = bytearray(), bytearray()
    for number in numbers:
        index += struct.pack("<H", len(numbers) * 2 + len(out))
        tokens = script.message(number)
        shown = tokens and not any(t[0] in (text.MOVE, text.REPEAT, text.JUMP) for t in tokens)
        out += encode(tokens) if shown else b"\0"
    return bytes(index + out)


def assets(rom):
    """The two blobs."""
    return _data(rom.prg), _texts(rom)
