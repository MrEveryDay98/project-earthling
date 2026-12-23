"""Moving battle backgrounds, an option the source game doesn't have.

The patterns and motions follow "GB Battle Backgrounds" by MrEveryDay98, which draws
them for GB Studio and bends them with the scroll registers. Here the enemies are on
the background layer too, so each frame of the motion is drawn in advance instead, as
the pixels of a few tiles that repeat all over the screen. The look is the source's:
thin lines on black, in one of the darkest colours it has.
"""
import math
import struct
from typing import NamedTuple

from . import battle, fights, gfx

WIDTH, HEIGHT = 16, 32  # pixels that repeat; also what a motion must fit into
FRAMES = 32  # then it starts again
FRAME_SIZE = WIDTH * HEIGHT // 4
PER_ASSET = 4  # backgrounds in a bank

WAVE, INTERLACED = 1, 2
TONES = 0x1, 0x3, 0x5, 0x7, 0x9, 0xB, 0xC  # darkest colours, by hue


class Layer(NamedTuple):
    pattern: str
    period: int  # 8 or 16
    size: int
    x: int = 0
    y: int = 0


class Motion(NamedTuple):
    """Pixels, and rounds per loop."""
    style: int = 0
    x: int = 0
    rounds: int = 1
    y: int = 0
    drift: tuple = (0, 0)  # per loop


def _mask(name, x, y, period, size):
    """Whether the pattern has a pixel here."""
    lx, ly, half = x % period, y % period, period // 2
    cx, cy = lx - (period - 1) / 2, ly - (period - 1) / 2
    if name == "stripes":
        return (lx + ly) % period < size
    if name == "checkers":
        return (x // half + y // half) % 2 == 0
    if name == "dots":
        return cx * cx + cy * cy < (size * 0.6 + 0.5) ** 2
    if name == "diamonds":
        return size * 0.75 - 1.5 < abs(cx) + abs(cy) < size * 0.75 + 0.5
    if name == "rings":
        return int(math.hypot(cx, cy) / (size / 2 + 0.5)) % 2 == 0
    if name == "zigzag":
        return (ly + abs(lx - half)) % period < size
    if name == "waves":
        return (ly + math.floor(math.sin(2 * math.pi * lx / period) * period / 4 + 0.5)) % period < size
    if name == "bricks":
        return y % half < size or (x + y // half % 2 * half) % period < size
    if name == "grid":
        return lx < size or ly < size
    if name == "crosses":
        arm, width = period / 3, size / 2 + 0.25
        return abs(cx) < width and abs(cy) < arm or abs(cy) < width and abs(cx) < arm
    if name == "scales":
        distance = math.hypot((x + y // half % 2 * half) % period - (period - 1) / 2,
                              y % half - (half - 1))
        return half - size < distance <= half
    raise ValueError(name)


GENTLE = Motion(WAVE, 4)
BACKGROUNDS = [
    ([Layer("diamonds", 16, 8)], Motion(WAVE, 3, drift=(0, 16))),
    ([Layer("waves", 16, 3), Layer("waves", 16, 2, y=8)], Motion(drift=(16, 0), y=3)),
    ([Layer("dots", 16, 5), Layer("dots", 16, 3, 8, 8)], Motion(WAVE, 4)),
    ([Layer("stripes", 16, 5)], GENTLE),
    ([Layer("scales", 16, 2)], Motion(y=3, drift=(0, 16))),
    ([Layer("grid", 16, 1)], Motion(WAVE, 5, y=3)),
    ([Layer("zigzag", 16, 3), Layer("zigzag", 16, 1, y=8)], Motion(drift=(0, -16), y=2)),
    ([Layer("crosses", 16, 3)], Motion(WAVE, 5, drift=(16, 16))),
    ([Layer("bricks", 16, 1)], Motion(y=5)),
    # For the strongest
    ([Layer("rings", 16, 4)], Motion(WAVE, 6, y=5)),
    ([Layer("stripes", 16, 6)], Motion(INTERLACED, 8)),
    ([Layer("checkers", 16, 0)], Motion(WAVE, 8, y=6, drift=(0, 16))),
]
COMMON = 9

# As in engine/background.c
PATTERN_PALETTE, DIALOGUE_PALETTE = 5, 6
MAX_PALETTES = 5
GROUP_SIZE = 10


def picture(number, frame):
    """Rows of pixels. All have one colour, as an enemy's tiles have no room for two."""
    layers, motion = BACKGROUNDS[number]
    along = frame / FRAMES
    rows = []
    for y in range(HEIGHT):
        angle = 2 * math.pi * (y / HEIGHT + motion.rounds * along)
        dx, dy = motion.x * math.sin(angle), motion.y * math.sin(angle)
        if motion.style == INTERLACED and y & 1:
            dx = -dx
        # Rounded down after adding a half, as round() would go to even numbers.
        dx = math.floor(dx + motion.drift[0] * along + 0.5)
        dy = math.floor(dy + motion.drift[1] * along + 0.5)
        rows.append([int(any(_mask(layer.pattern, x + dx + layer.x, y + dy + layer.y,
                                   layer.period, layer.size) for layer in layers))
                     for x in range(WIDTH)])
    return rows


def tiles(rows):
    """Game Boy tiles, row by row."""
    out = bytearray()
    for top in range(0, len(rows), 8):
        for left in range(0, len(rows[0]), 8):
            for row in rows[top:top + 8]:
                for bit in 1, 2:
                    out.append(sum(((c & bit) != 0) << 7 - i
                                   for i, c in enumerate(row[left:left + 8])))
    return bytes(out)


class Edge(NamedTuple):
    """A tile of an enemy at which the background shows."""
    mask: tuple  # where it does, a byte for each row
    colours: frozenset  # that the enemy has there


def edges(chr_bank, shape):
    """{tile number: Edge}. Enemies keep an outline of a black pixel, and the black that
    they enclose."""
    pixels = {}
    for row, numbers in enumerate(shape):
        for column, number in enumerate(numbers):
            tile = chr_bank[(number & 63) * 16:][:16]
            for i in range(64):
                x, y = i & 7, i >> 3
                pixels[column * 8 + x, row * 8 + y] = (
                    tile[y] >> 7 - x & 1 | (tile[y + 8] >> 7 - x & 1) << 1)
    near = {(x + dx, y + dy) for (x, y), colour in pixels.items() if colour
            for dx in (-1, 0, 1) for dy in (-1, 0, 1)}
    # From all sides inwards
    todo = [at for at in pixels
            if any(n not in pixels for n in ((at[0] + 1, at[1]), (at[0] - 1, at[1]),
                                             (at[0], at[1] + 1), (at[0], at[1] - 1)))]
    outside = set()
    while todo:
        x, y = at = todo.pop()
        if at in outside or at in near or at not in pixels:
            continue
        outside.add(at)
        todo += (x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)
    out = {}
    for row, numbers in enumerate(shape):
        for column, number in enumerate(numbers):
            cell = [(column * 8 + i % 8, row * 8 + i // 8) for i in range(64)]
            mask = [sum((cell[y * 8 + x] in outside) << 7 - x for x in range(8)) for y in range(8)]
            if number & 63 in out:  # used twice
                mask = [a & b for a, b in zip(mask, out[number & 63].mask)]
            out[number & 63] = Edge(tuple(mask), frozenset(pixels[at] for at in cell) - {0})
    return {number: edge for number, edge in out.items() if any(edge.mask)}


def _size(edge):
    return sum(bin(row).count("1") for row in edge.mask)


def _spare(edge):
    return {1, 2, 3} - edge.colours


def _palettes(members, found):
    """Which palettes a battle needs besides the enemies' own: those with one colour, not
    used in some tiles, replaced by the background's. [(where, palette, colour)], those
    that help most first."""
    own = {m.palette for m in members}
    free = [i for i in range(8) if i not in own | {PATTERN_PALETTE, DIALOGUE_PALETTE}]
    left = [(m.palette, _spare(edge), _size(edge))
            for m, tiles in zip(members, found) for edge in tiles.values() if edge.colours]
    out = []
    while len(out) < min(len(free), MAX_PALETTES):
        gains = {}
        for palette, spare, size in left:
            for colour in spare:
                gains[palette, colour] = gains.get((palette, colour), 0) + size
        if not gains:
            break
        palette, colour = best = max(sorted(gains), key=gains.get)
        out.append((free[len(out)], *best))
        left = [k for k in left if k[0] != palette or colour not in k[1]]
    return out


def _choice(group, enemies, palettes):
    """The background of a battle and the hue of its lines."""
    members = [enemies[m.enemy] for m in group.members if m]
    if not members:
        return 0, TONES[0]
    first = next(m.enemy for m in group.members if m)
    if group.kind or group.song not in (2, 3):
        number = COMMON + first % (len(BACKGROUNDS) - COMMON)
    else:
        number = first % COMMON
    # A hue the enemies don't have, so that they stand out
    used = {palettes[m.palette * 4 + i] & 15 for m in members for i in (1, 2, 3)}

    def distance(hue):
        return min([min((hue - u) % 12, (u - hue) % 12) for u in used if 0 < u < 13] or [6])
    best = max(min(distance(hue), 3) for hue in TONES)
    fitting = [hue for hue in TONES if min(distance(hue), 3) == best]
    return number, fitting[first % len(fitting)]


def _black(rom, columns, raised, enemies, found, extra):
    """Where an enemy that needs all three colours can't have the background around it.

    There a sprite has the enemy, and the engine shows 40, but only 10 in a line. The
    tiles with the least background give way. [(place, cell)]
    """
    lines, count = {}, 1

    def add(y, n=1):
        for line in range(y, y + 8):
            lines[line] = lines.get(line, 0) + n
    drawn, wanted = {}, []
    order = sorted((i for i in range(4) if enemies[i]), key=lambda i: (not raised[i], i))
    for i in order:
        enemy, edges_ = enemies[i], found[i]
        rows = battle.shape(rom.prg, enemy.shape)[1]
        top = -raised[i] - len(rows)
        for sprite in battle.overlay(rom.prg, enemy.overlay) if enemy.overlay else ():
            add(top * 8 + sprite[1])
            count += 1
        for cell, number in enumerate(n & 63 for row in rows for n in row):
            at = columns[i] + cell % len(rows[0]), top + cell // len(rows[0])
            edge = edges_.get(number)
            if edge and min(edge.mask) == 255:
                continue
            if at in drawn:
                add(at[1] * 8)
                count += 1
                continue
            drawn[at] = i
            if edge and edge.colours and not any(
                    palette == enemy.palette and colour in _spare(edge) for _, palette, colour in extra):
                wanted.append((-_size(edge), i, cell, at[1] * 8))
    # The arrow is above an enemy or its upper row.
    arrows = {(-raised[i] - len(battle.shape(rom.prg, enemies[i].shape)[1])) * 8 - 3 for i in order}
    out = []
    for _, i, cell, y in sorted(wanted):
        most = 9 if any(y - 8 < arrow < y + 8 for arrow in arrows) else 10
        if count < 40 and all(lines.get(line, 0) < most for line in range(y, y + 8)):
            add(y)
            count += 1
        else:
            out.append((i, cell))
    return out


def assets(rom):
    """What engine/background.c needs to know, then the frames of PER_ASSET backgrounds
    each.

    The first has 10 bytes per battle: number and colour of the background, where to put
    which palettes, see _palettes(), and the offset of a list with a count from _black().
    Then offsets of the enemies' edges: 64 bits for tiles that are only background, and
    the others as number, spare colours (a bit each, or 1 if there is nothing of the
    enemy) and mask.
    """
    enemies = battle.enemies(rom.prg)
    groups = battle.groups(rom.prg)
    offsets, blobs, start = {}, bytearray(), len(groups) * GROUP_SIZE + 2 * len(enemies)
    table = bytearray()
    found = {(e.chr_bank, e.shape): edges(rom.chr[e.chr_bank * 0x400:][:0x400],
                                          battle.shape(rom.prg, e.shape)[1]) for e in enemies}
    for group in groups:
        number, hue = _choice(group, enemies, battle.palettes(rom.prg, group.palettes))
        members = [enemies[m.enemy] for m in group.members if m]
        extra = _palettes(members, [found[m.chr_bank, m.shape] for m in members])
        black = _black(rom, *fights.layout(rom.prg, group, enemies),
                       [m and enemies[m.enemy] for m in group.members],
                       [m and found[enemies[m.enemy].chr_bank, enemies[m.enemy].shape]
                        for m in group.members], extra)
        table += struct.pack("<BH5sH", number, gfx.rgb555(*gfx.nes_rgb(hue)), bytes(
            where << 4 | palette << 2 | colour for where, palette, colour in extra),
            start + len(blobs) if black else 0)
        if black:
            blobs.append(len(black))
            blobs += bytes(b for pair in black for b in pair)
    for look, tiles_ in found.items():
        offsets[look] = start + len(blobs)
        empty = {n for n, edge in tiles_.items() if min(edge.mask) == 255}
        rest = [(n, edge) for n, edge in tiles_.items() if n not in empty]
        blobs += bytes(sum((i * 8 + bit in empty) << bit for bit in range(8)) for i in range(8))
        blobs.append(len(rest))
        for number, edge in rest:
            blobs += bytes((number, sum(1 << c for c in _spare(edge)) if edge.colours else 1,
                            *edge.mask))
    table += struct.pack(f"<{len(enemies)}H", *(offsets[e.chr_bank, e.shape] for e in enemies))
    yield bytes(table + blobs)
    for first in range(0, len(BACKGROUNDS), PER_ASSET):
        yield b"".join(tiles(picture(number, frame))
                       for number in range(first, first + PER_ASSET) for frame in range(FRAMES))
