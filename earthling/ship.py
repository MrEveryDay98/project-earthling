"""The scenes before and after the last battle, see docs/battle-format.md."""
import struct

from . import gfx

CODE = 0x28000            # bank 0x14 at $8000
FADE = CODE + 0x177A      # operand: the colour the world fades to
FIRST = CODE + 0x177F     # operand: the first line on screen / 16
FIRST_AFTER = CODE + 0x17A4
SCRIPTS = CODE + 0x19C2   # one before the battle, three after it
FLASHES = CODE + 0x1A05   # colours 1-3
PALETTES = CODE + 0x1A0D
SCRIPTS_SIZE = 56
NAMES = 0x15000           # in CHR: name tables below each other
TILES = 0x50 * 0x400

# In tiles
WIDTH = 32
COLUMNS, LEFT = 20, 6     # what this screen shows of the width
SKY_ROWS = 20             # above the ground, on the source's screen
GROUND_ROWS = 7
LAST = 120                # rows of the picture
DISC_ROWS = 6             # too wide for the screen, so they get narrower
NARROWER = 20             # pixels on either side
DISC_EDGES = 48, 112      # where to look for them


def _cell(chr_, x, y):
    """Tile number and palette."""
    table = chr_[NAMES + y // 30 * 0x400:][:0x400]
    y %= 30
    return (table[y * WIDTH + x],
            table[0x3C0 + y // 4 * 8 + x // 4] >> ((y & 2) * 2 + (x & 2)) & 3)


def _narrow(lines):
    """Leaves out columns that look like their neighbours."""
    def spare(first, last):
        same = [x for x in range(first, last) if all(line[x] == line[x + 1] for line in lines)]
        if len(same) < NARROWER:
            raise ValueError("the ship can't get narrower")
        return {same[i * len(same) // NARROWER] for i in range(NARROWER)}
    first, last = DISC_EDGES
    out = spare(first, last) | spare(WIDTH * 8 - last, WIDTH * 8 - first)
    edge = [(0, 0)] * NARROWER
    return [edge + [p for x, p in enumerate(line) if x not in out] + edge for line in lines]


def _disc(chr_, first):
    """Tiles and rows of (number, palette)."""
    lines = []
    for y in range(first, first + DISC_ROWS):
        cells = [_cell(chr_, x, y) for x in range(WIDTH)]
        for row in range(8):
            line = []
            for number, palette in cells:
                low, high = (chr_[TILES + number * 16 + row + plane] for plane in (0, 8))
                for bit in range(7, -1, -1):
                    pixel = low >> bit & 1 | (high >> bit & 1) << 1
                    # Only the first colour differs between the palettes.
                    line.append((pixel, palette if pixel == 1 else 0))
            lines.append(line)
    lines, tiles, rows = _narrow(lines), [], []
    for y in range(0, len(lines), 8):
        rows.append([])
        for x in range(LEFT * 8, (LEFT + COLUMNS) * 8, 8):
            part = [line[x:x + 8] for line in lines[y:y + 8]]
            palettes = [palette for line in part for pixel, palette in line if pixel == 1]
            tile = gfx.encode_gb_tile([[pixel for pixel, _ in line] for line in part])
            if tile not in tiles:
                tiles.append(tile)
            rows[-1].append((tiles.index(tile), max(palettes, key=palettes.count, default=0)))
    return tiles, rows


def _rows(cells, bank):
    return b"".join(bytes(tile for tile, _ in row) + bytes(palette | bank for _, palette in row)
                    for row in cells)


def scene(rom):
    """scene_t in engine/ship.c, the rows of the ground and those of the ship (tiles, then
    attributes), and the tiles of the first ones."""
    prg, chr_ = rom.prg, rom.chr
    end = SCRIPTS
    for _ in range(4):
        while prg[end]:
            end += 2
        end += 1
    scripts = prg[SCRIPTS:end]
    if len(scripts) > SCRIPTS_SIZE:
        raise ValueError("the ship's scripts are too long")
    first = prg[FIRST] * 2 + SKY_ROWS
    tiles, disc = _disc(chr_, first)

    def cells(start, stop):
        return [[_cell(chr_, x, y) for x in range(LEFT, LEFT + COLUMNS)]
                for y in range(start, stop)]
    return b"".join((
        gfx.nes_palettes_to_gbc([prg[FADE], *prg[FLASHES + 1:FLASHES + 4]]),
        gfx.nes_palettes_to_gbc(prg[PALETTES:PALETTES + 16]),
        struct.pack(f"4B{SCRIPTS_SIZE}s", len(tiles), _cell(chr_, 0, first - 1)[0],
                    LAST - first, (prg[FIRST_AFTER] - prg[FIRST]) * 2, scripts),
        _rows(cells(0, GROUND_ROWS), 8), _rows(disc, 0),
        _rows(cells(first + DISC_ROWS, LAST), 8), *tiles))
