"""Pictures and texts from before the game starts, and the town map.

Format notes: docs/title-format.md.
"""
import struct
import textwrap

from . import gfx, text
from .world import SPRITES, u16

# What to add to a CPU address to get the PRG offset
_INTRO = 0x20000            # bank 0x14 at $8000
_NAMING = 0x33800 - 0x6000  # copied to RAM at $6000
_MAP = 0x1C000              # bank 0x13 at $A000
_SCREENS = 0x17800 - 0x6C00  # in CHR, copied to RAM at $6C00

CHR_BANK = 0x400

# Opening: text blocks (they place tiles), palettes, CHR banks of tiles 0-255.
CREDITS = _INTRO + 0x9EC4, _INTRO + 0x9EEA
TITLE = _INTRO + 0x9F18
CREDITS_PALETTES, TITLE_PALETTES = _INTRO + 0x9E6F, _INTRO + 0x9E8F
CREDITS_BANKS, TITLE_BANKS = _INTRO + 0x9E63, _INTRO + 0x9E69
TITLE_SONG = _INTRO + 0x9D8A
GLOBE = 0x2B6B0         # 7 frame entries of 4x4 tiles
GLOBE_FRAMES = 7
GLOBE_AT = 11, 10       # where it stands in the title, in tiles

# Town map
MAP_BANKS, MAP_PALETTES = _MAP + 0xA8E3, _MAP + 0xA8E9
MAP_NAMES = 0x5B        # CHR bank with a name table instead of tiles
MAP_FIRST_ROW, MAP_ROWS = 1, 29  # rows on screen; the rest are cut off
MARKER_TILE = 0x5F      # in the second of MAP_BANKS

# Naming screen
QUESTIONS = _NAMING + 0x62CA  # 6 bytes each: picture, text, where the answer goes
LETTERS = _NAMING + 0x6470    # 4 rows of 15 and a zero
TABOO = _NAMING + 0x63F8      # names in use, ended by 1; the list by 0
REFUSAL, REASON = _NAMING + 0x637F, _NAMING + 0x6398
# In CHR, each with the control code that follows it
FOOD_LABEL, FOOD_LABEL_END = _SCREENS + 0x6CAB, 0x21
OK_LABEL, OK_LABEL_END = _SCREENS + 0x6CCC, 0x25
PROLOGUE = _NAMING + 0x64D0, _NAMING + 0x667D

WIDTH, HEIGHT = 20, 18
SPRITE_TILES = 128  # the engine's sprites reach only the second half
LINE_WIDTH, PAGE_ROWS = 18, 16
PRODUCER, AUTHOR, LOGO, TOWN_MAP = range(4)  # picture numbers


def place(prg, at):
    """Runs a text block that draws with tiles. Returns {(column, row): tile}."""
    x = left = y = 0
    out = {}
    for token in text.decode(prg, at, prg[text.CONTROL:][:0x40]):
        if isinstance(token, str):
            run = token
        elif token[0] == text.REPEAT:
            run = token[1] * token[2]
        else:
            if token[0] == text.MOVE:
                left, y = token[1:]
            elif token[0] == text.LINE:
                y += 1
            x = left
            continue
        for character in run:
            out[x, y] = text.tile(character)
            x += 1
    return out


def picture(rom, tiles, attributes, banks, palettes, sprites=(), sprite_at=(0, 0), song=0):
    """Layout: see engine/picture.h.

    tiles: rows of tile numbers, None = empty. attributes: rows of palette numbers.
    banks: the CHR bank for each quarter of the tile numbers.
    sprites: offsets into CHR, for tiles only sprites use.
    """
    numbers = {bytes(16): 0}
    cells = bytearray()
    for row in tiles:
        for tile in row:
            pixels = bytes(16)
            if tile is not None:
                pixels = rom.chr[banks[tile >> 6] * CHR_BANK + (tile & 63) * 16:][:16]
            cells.append(numbers.setdefault(pixels, len(numbers)))
    first = max(len(numbers), SPRITE_TILES)
    data = b"".join(numbers).ljust(first * 16, b"\0") + b"".join(
        rom.chr[at:at + 16] for at in sprites)
    if len(data) > 256 * 16:
        raise ValueError("a picture needs too many tiles")
    return (bytes((len(tiles[0]), len(tiles), len(data) // 16 & 255, first, *sprite_at, song))
            + gfx.nes_palettes_to_gbc(palettes) + bytes(cells)
            + b"".join(map(bytes, attributes)) + gfx.nes_to_gb_tiles(data))


def _banks(prg, at):
    return prg[at + 2:at + 6]  # the first two hold sprites


def _opening(rom, block, move, banks, palettes, **options):
    """A picture of the screen's size. move turns a block's row into (x offset, row)."""
    rows = [[None] * WIDTH for _ in range(HEIGHT)]
    for (x, y), tile in place(rom.prg, block).items():
        dx, y = move(y)
        if 0 <= x + dx < WIDTH:
            rows[y][x + dx] = tile
    # Palette 2 everywhere, as in the source game, and one for the sprites.
    colors = rom.prg[palettes:][:16] + rom.prg[palettes + 16:][:4]
    return picture(rom, rows, [[2] * WIDTH] * HEIGHT, _banks(rom.prg, banks), colors, **options)


def _globe(rom):
    base = rom.prg[TITLE_BANKS] * CHR_BANK
    for frame in range(GLOBE_FRAMES):
        layout, first = struct.unpack_from("<HB", rom.prg, GLOBE + frame * 4)
        for i in range(16):
            tile = rom.prg[SPRITES + layout - 0x8000 + i * 4 + 3]
            yield base + (first + tile) * 16


def _town_map(rom):
    prg, names = rom.prg, rom.chr[MAP_NAMES * CHR_BANK:][:CHR_BANK]
    rows = range(MAP_FIRST_ROW, MAP_FIRST_ROW + MAP_ROWS)
    attributes = [[names[0x3C0 + (y >> 2) * 8 + (x >> 2)] >> ((y & 2) * 2 + (x & 2)) & 3
                   for x in range(32)] for y in rows]
    return picture(rom, [names[y * 32:][:32] for y in rows], attributes, _banks(prg, MAP_BANKS)[:3]
                   + bytes((MAP_NAMES,)), prg[MAP_PALETTES:][:20],
                   sprites=[prg[MAP_BANKS + 1] * CHR_BANK + MARKER_TILE * 16])


def pictures(rom):
    """[picture], by number."""
    def logo(row):
        return -6, row - 4 if row < 16 else row - 8
    x, y = GLOBE_AT
    dx, y = logo(y)
    return [
        _opening(rom, CREDITS[0], lambda y: (-12, y - 4), CREDITS_BANKS, CREDITS_PALETTES,
                 song=rom.prg[TITLE_SONG]),
        _opening(rom, CREDITS[1], lambda y: (-2, y - 4), CREDITS_BANKS, CREDITS_PALETTES),
        _opening(rom, TITLE, logo, TITLE_BANKS, TITLE_PALETTES,
                 sprites=_globe(rom), sprite_at=(x + dx, y)),
        _town_map(rom)]


def _lines(prg, at):
    lines = [""]
    for token in text.decode(prg, at, prg[text.CONTROL:][:0x40]):
        if isinstance(token, str):
            lines[-1] += token
        elif token[0] == text.LINE:
            lines.append("")
    return lines


def _tiles(line):
    return bytes(map(text.tile, line))


def _label(chr_, at, end):
    return chr_[at:chr_.index(end, at)].rstrip(b"\xa0")


def _paragraphs(lines):
    paragraph = []
    for line in lines:
        if line.strip():
            paragraph.append(line)
        elif paragraph and not paragraph[-1][-1].isalpha():
            yield " ".join(paragraph)
            paragraph = []
        # A gap within a sentence is only spacing.
    if paragraph:
        yield " ".join(paragraph)


def prologue(prg):
    """Two texts as pages of lines, re-wrapped for the screen."""
    texts = []
    for block in PROLOGUE:
        pages = [[]]
        for paragraph in _paragraphs(_lines(prg, block)):
            lines = textwrap.wrap(paragraph, LINE_WIDTH, break_on_hyphens=False)
            if pages[-1] and len(pages[-1]) + 1 + len(lines) > PAGE_ROWS:
                pages.append([])
            pages[-1] += [""] * bool(pages[-1]) + lines
        texts.append([[""] * ((PAGE_ROWS - len(page)) // 2) + page for page in pages])
    return texts


def _portrait(prg, at):
    """Four sprites (dx, dy, tile, attributes) of a character looking down."""
    layout, first, palettes = struct.unpack_from("<HBB", prg, SPRITES + at - 0x8000)
    out = bytearray()
    for i in range(4):
        dx, dy, flags, tile = prg[SPRITES + layout - 0x8000 + i * 4:][:4]
        if flags & 0x10:
            tile += first
        out += bytes(((dx - 0x10) & 255, (dy - 0x20) & 255, tile & 127,
                      (flags & 0xC0) >> 1 | palettes >> (flags & 3) * 2 & 3))
    return bytes(out)


def names(rom):
    """Texts of the naming screen. Layout: names_t in engine/title.c."""
    prg = rom.prg
    questions, portraits = b"", b""
    for i in range(5):
        portrait, question = struct.unpack_from("<2H", prg, QUESTIONS + i * 6)
        questions += b"".join(struct.pack("16s", _tiles(line))
                              for line in _lines(prg, _NAMING + question))
        if portrait:
            portraits += _portrait(prg, portrait)
    blob = (questions + b"".join(struct.pack("16s", _tiles(line)) for line in _lines(prg, REFUSAL))
            + struct.pack("16s16s", _label(rom.chr, FOOD_LABEL, FOOD_LABEL_END),
                          _label(rom.chr, OK_LABEL, OK_LABEL_END))
            + b"".join(prg[LETTERS + row * 16:][:15] for row in range(4)) + portraits)
    texts = (b"\1".join(map(_tiles, _lines(prg, REASON))) + b"\0",
             prg[TABOO:prg.index(b"\1\0", TABOO) + 2],
             b"\2".join(b"\3".join(b"\1".join(map(_tiles, page)) for page in pages)
                        for pages in prologue(prg)) + b"\0")
    at = len(blob) + 2 * len(texts)
    for part in texts:
        blob += struct.pack("<H", at)
        at += len(part)
    return blob + b"".join(texts)
