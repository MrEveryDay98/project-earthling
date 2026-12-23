"""The pictures after the last battle, see docs/ending-format.md.

The source shows them with a small script language. This turns the script into one for
engine/ending.c: loops stay, but pictures, figures and texts are put together here.
"""
import struct

from . import dialogue, gfx, objects, text
from .world import u16

BANK = 0x34000 - 0xA000   # bank 0x1A at $A000
SCRIPT = BANK + 0xA2D3
SPRITE_COLORS = BANK + 0xA2C3
FRAMES = 0x2A000 - 0x8000 # bank 0x15 at $8000
NAME_TABLE = 0x2000
PLAYER = 0x7420           # address of the player's own name
NAMES = 0x7478            # of the first character's, 64 bytes apart

# The source's commands and their sizes. TILES and PALETTES have a block of data behind.
(END, WAIT, KEYS, CLEAR, BANKS, TILES, PALETTES, COLORS, JUMP, PLACE, MOVE, SONG,
 SPRITE_BANK, ALL_BANKS, REPEAT, AGAIN, REMOVE, TEXT, WORD, SHOW) = range(20)
SIZES = {END: 1, WAIT: 2, CLEAR: 1, BANKS: 5, TILES: 5, PALETTES: 5, COLORS: 17, PLACE: 7,
         MOVE: 6, SONG: 2, SPRITE_BANK: 2, ALL_BANKS: 7, REPEAT: 2, AGAIN: 3, REMOVE: 2,
         TEXT: 3, WORD: 5, SHOW: 1}

# The engine's
(DO_END, DO_WAIT, DO_HIDE, DO_PAGE, DO_SHOW, DO_LOAD, DO_PLACE, DO_MOVE, DO_REMOVE,
 DO_REPEAT, DO_AGAIN, DO_TEXT, DO_NAME, DO_SONG) = range(14)

COLUMNS, ROWS = 20, 16    # of a picture
LEFT, TOP = 8, 4          # its place in the name table
RIGHT_BY, DOWN_BY = -32, 9 # from the source's sprite positions to those on this screen
OUTSIDE = 0x80            # with the number of sprites: 256 pixels further left
WORD_BY = 2               # columns and rows from where the source asks for a word
CAST_Y = 128              # just below the picture
CAST_X = 0xC8             # of a single figure
TEXT_LINES = 2            # below the picture
LAST_TEXT = 200           # frames for a part of the last text
TURN = 10                 # characters that would take as long as finding the next part
PAIRS = 128               # room for sprite tiles, two at a time
FREE_TILE = 0x80          # the first one that pictures don't use: letters in the source
FREE_PALETTE, TEXT_PALETTE = 4, 6
MAX_SPRITES = 6           # of a figure
LARGE = 9                 # in the source; what has more becomes part of the picture

# Frames the source takes for some commands, besides those that wait
CLEARING, DRAWING, DRAWING_WORDS = 31, 29, 5
WHITE, GREY, BLACK = 0x30, 0x00, 0x0F
ASSET_SIZE = 0x4000
HEADER = "<B4H"


def commands(prg):
    """Yields (offset, bytes) until the end."""
    at = SCRIPT
    while True:
        code = prg[at]
        if code not in SIZES:
            raise ValueError(f"unknown command {code:#x} in the ending")
        size = SIZES[code]
        if code in (TILES, PALETTES):
            size += prg[at + 3] * prg[at + 4]
        yield at, prg[at:at + size]
        if code == END:
            return
        at += size


def _tile(chr_, banks, number):
    """8 rows of 8 colour numbers."""
    data = chr_[banks[number >> 6] * 0x400 + (number & 63) * 16:][:16]
    return [[data[y] >> x & 1 | (data[y + 8] >> x & 1) << 1 for x in range(7, -1, -1)]
            for y in range(8)]


def _put(items, item):
    """Its number in the list, where it goes if it is new."""
    if item not in items:
        items.append(item)
    return items.index(item)


def _wrap(words):
    """As few lines as possible, and those as even as possible."""
    best = [(0, 0, [])]
    for end in range(1, len(words) + 1):
        ways = []
        for start in range(end):
            line = [atom for word in words[start:end] for atom in [" ", *word]][1:]
            free = COLUMNS - dialogue.width(line)
            if free >= 0:
                count, uneven, lines = best[start]
                ways.append((count + 1, uneven + free * free, lines + [line]))
        if not ways:
            raise ValueError("a word in the ending is too long")
        best.append(min(ways, key=lambda way: way[:2]))
    return best[-1][2]


class Store:
    """Blocks of data in as few assets as possible."""
    def __init__(self):
        self.assets = [bytearray(struct.calcsize(HEADER))]

    def put(self, block):
        """The asset's number and u16 offset, as bytes."""
        for number, asset in enumerate(self.assets):
            at = asset.find(block)
            if at < 0 and len(asset) + len(block) <= ASSET_SIZE:
                at = len(asset)
                asset += block
            if at >= 0:
                return struct.pack("<BH", number, at)
        self.assets.append(bytearray(block))
        return struct.pack("<BH", len(self.assets) - 1, 0)


class Compiler:
    def __init__(self, rom):
        self.prg, self.chr = rom.prg, rom.chr
        self.text = text.Text(rom)
        self.colours, self.poses = [], []
        self.store, self.texts = Store(), bytearray()
        self.script = []          # a command per item, as some are only known later
        self.letters = [0, 0]     # CHR banks
        self.times = 1            # by a loop
        self._hide()
        for at, data in commands(self.prg):
            self._command(at, data)

    def _emit(self, code, *arguments):
        self.script.append(bytes([code, *(a & 255 for a in arguments)]))

    def _wait(self, frames):
        for left in range(frames, 0, -255):
            self._emit(DO_WAIT, min(left, 255))

    def _hide(self):
        self.table = bytearray(0x400)
        self.placed, self.group = {}, []
        self.visible, self.waited = False, 0
        self.words, self.name, self.message = False, None, None
        self.kept = 0
        self._new_figures()

    # Pictures

    def _page(self):
        """ending_page_t in engine/ending.c, tiles of its own and all background colours."""
        colours = [list(self.background[p * 4:][:4]) for p in range(FREE_PALETTE)]
        over = self._large()
        cells, flags, own = bytearray(), bytearray(), []
        for y in range(TOP, TOP + ROWS):
            for x in range(LEFT, LEFT + COLUMNS):
                tile = self.table[y * 32 + x]
                palette = (self.table[0x3C0 + y // 4 * 8 + x // 4]
                           >> ((y & 2) * 2 + (x & 2)) & 3)
                if (x - LEFT, y - TOP) in over:
                    rows = [[colours[palette][below] if above is None else above for above, below in zip(*pair)]
                            for pair in zip(over[x - LEFT, y - TOP],
                                            _tile(self.chr, self.banks, tile))]
                    used = {colour for row in rows for colour in row}
                    for palette, have in enumerate(colours):
                        if used <= set(have):
                            break
                    else:
                        if len(used) > 4 or len(colours) == TEXT_PALETTE:
                            raise ValueError("too many colours in a picture of the ending")
                        palette = len(colours)
                        colours.append((sorted(used) + [BLACK] * 3)[:4])
                    tile = FREE_TILE + _put(own, gfx.encode_gb_tile(
                        [[colours[palette].index(c) for c in row] for row in rows]))
                cells.append(tile)
                flags.append(palette | 0x08)
        return bytes(self.banks) + bytes(cells + flags), b"".join(own), colours

    def _large(self):
        """Colours, or None, by cell, for figures that are too large for sprites."""
        out = {}
        for x, y, number, sprites in self.placed.values():
            if sprites <= LARGE:
                continue
            for dx, dy, rows, palette in self._sprites(number, sprites):
                have = self.prg[SPRITE_COLORS + palette * 4:][:4]
                # They stand a line lower than the picture's cells.
                cell = (x + dx) // 8, (y + dy - 1) // 8
                out[cell] = [[have[p] if p else None for p in row] for row in rows]
        return out

    def _show(self):
        if not self.visible:
            page, own, colours = self._page()
            self._emit(DO_PAGE, *self.store.put(page))
            if own:
                self._emit(DO_LOAD, 1, FREE_TILE, len(own) // 16, *self.store.put(own))
            if self.name:
                self._emit(DO_NAME, *self.name)
            self._wait(self.waited + (DRAWING_WORDS if self.words else DRAWING))
            self.time = 0
            self.text_at = len(self.script)
            self.script.append(b"")
        else:  # only the colours change
            colours = [self.background[p * 4:][:4] for p in range(FREE_PALETTE)]
            self._show_text()
            self._emit(DO_TEXT, 0, 0, 0)
            self._load_figures()
            self.kept = len(self.pairs)
            self._new_figures()
        colours += [[BLACK] * 4] * (TEXT_PALETTE - len(colours))
        colours += [(BLACK, GREY, WHITE, WHITE), (BLACK,) * 4]
        colours = b"".join(map(bytes, colours)) + self.prg[SPRITE_COLORS:][:16] + bytes([BLACK]) * 16
        self._emit(DO_SHOW, _put(self.colours, colours))
        self.visible = True

    # Figures

    def _new_figures(self):
        self.pairs = []
        self.load_at = len(self.script)
        self.script += [b"", b""]

    def _load_figures(self):
        """The source switches between CHR banks instead."""
        for bank in range(2):
            first = max(self.kept, bank * 64)
            part = self.pairs[first - self.kept:][:max(0, (bank + 1) * 64 - first)]
            if part:
                self.script[self.load_at + bank] = bytes(
                    (DO_LOAD, bank, first % 64 * 2, len(part) * 2)) + self.store.put(b"".join(part))

    def _sprites(self, number, sprites):
        """Yields x, y, rows of colour numbers, palette."""
        for dx, dy, tile, flags in objects.picture(self.prg, FRAMES + number, sprites):
            rows = _tile(self.chr, self.sprite_banks, tile)
            if flags & 0x20:
                rows = [row[::-1] for row in rows]
            if flags & 0x40:
                rows = rows[::-1]
            yield (dx ^ 128) - 128, (dy ^ 128) - 128, rows, flags & 3

    def _pose(self, number, sprites):
        """Puts sprites together to some twice as high, one for each palette. A line of the
        screen has room for ten, so those of a column shouldn't overlap."""
        columns = {}
        for dx, dy, rows, palette in self._sprites(number, sprites):
            columns.setdefault((dx, palette), {}).update(
                (dy + i, row) for i, row in enumerate(rows) if any(row))
        top = min(line for rows in columns.values() for line in rows) & ~7
        out = bytearray()
        for (dx, palette), rows in sorted(columns.items()):
            first, last = min(rows), max(rows)
            others = [line for (x, p), lines in columns.items()
                      if x == dx and p != palette for line in lines] or rows
            if first <= min(others):  # if there are others, what is empty goes above
                first = top if last >= max(others) else last - (last - first) // 16 * 16 - 15
            for dy in range(first, last + 1, 16):
                part = [rows.get(dy + i, [0] * 8) for i in range(16)]
                if any(map(any, part)):
                    tile, flags = self._pair(part)
                    out += bytes((dx & 255, dy & 255, tile, flags | palette))
        if len(out) > MAX_SPRITES * 4:
            raise ValueError("a figure in the ending is too large")
        return _put(self.poses, bytes([len(out) // 4]) + bytes(out).ljust(MAX_SPRITES * 4, b"\0"))

    def _pair(self, rows):
        """(tile, flags) of two tiles below each other."""
        data = gfx.encode_gb_tile(rows)
        mirrored = gfx.encode_gb_tile([row[::-1] for row in rows])
        flags = 0x20 if data not in self.pairs and mirrored in self.pairs else 0
        number = self.kept + _put(self.pairs, mirrored if flags else data)
        if number >= PAIRS:
            raise ValueError("too many figures in the ending")
        return number % 64 * 2, flags | number // 64 << 3

    def _place(self, number, sprites, x, y, pose):
        outside, sprites = sprites & OUTSIDE, sprites & 127
        self.placed[number] = [x + RIGHT_BY, y + DOWN_BY, pose, sprites]
        if sprites > LARGE:
            return
        if outside:
            self.group.append((number, x, y))
            x, y = x - 256, CAST_Y - DOWN_BY
        self.script.append(struct.pack("<2BhBB", DO_PLACE, number, x + RIGHT_BY, y + DOWN_BY,
                                       self._pose(pose, sprites)))

    def _one_row(self):
        """There is no room for a second row of the cast."""
        if len({y for _, _, y in self.group}) > 1:
            for i, (number, x, _) in enumerate(self.group):
                at = next(at for at in range(len(self.script) - 1, 0, -1)
                          if self.script[at][:2] == bytes((DO_PLACE, number)))
                x = CAST_X - 8 * (len(self.group) - 1) + 16 * i - 256 + RIGHT_BY
                self.script[at] = (self.script[at][:2] + struct.pack("<h", x)
                                   + self.script[at][4:])
        self.group = []

    # Texts

    def _parts(self, message):
        """Bytes for the engine, wrapped anew: a 1 ends lines, a 0 parts."""
        lines = [[]]
        for token in self.text.message(message):
            if token[0] == text.LINE:
                lines.append([])
            elif token[0] != text.END:
                lines[-1].append(token)
        out = [b"".join(bytes(map(text.tile, atom)) if isinstance(atom, str)
                        else bytes([2 + (atom[1] - NAMES >> 6)]) for atom in line)
               for line in _wrap(dialogue.words(lines))]
        return [b"\1".join(out[i:i + TEXT_LINES]) + b"\0" for i in range(0, len(out), TEXT_LINES)]

    def _show_text(self, last=False):
        """Its parts share the time in which the source shows all of it, by length."""
        if self.message is None:
            return
        parts = self._parts(self.message)
        self.script[self.text_at] = struct.pack("<2BH", DO_TEXT, len(parts), len(self.texts))
        lengths = [len(part) + TURN for part in parts]
        for part, length in zip(parts, lengths):
            frames = LAST_TEXT if last else self.time * length // sum(lengths)
            self.texts.append(frames // 2)
            self.texts += part
        self.message = None

    # The script

    def _command(self, at, data):
        code = data[0]
        if code == WAIT:
            if self.visible:
                self._wait(data[1])
                self.time += data[1] * self.times
            else:
                self.waited += data[1]
        elif code in (CLEAR, END):
            self._show_text(code == END)
            self._load_figures()
            self._emit(DO_HIDE if code == CLEAR else DO_END)
            self._hide()
            self.waited = CLEARING
        elif code in (BANKS, ALL_BANKS):
            if code == ALL_BANKS:
                self.letters = data[1:3]
            self.banks = *data[-4:-2], *self.letters
            self.sprite_banks = [bank + i for bank in data[-2:] for i in range(2)]
        elif code == SPRITE_BANK:
            self.sprite_banks[2:] = data[1], data[1] + 1
        elif code in (TILES, PALETTES):
            to, width = u16(data, 1) - NAME_TABLE, data[3]
            for i in range(5, len(data), width):
                self.table[to:to + width] = data[i:i + width]
                to += 32 if code == TILES else 8
        elif code == WORD:
            self.words = True
            for token in self.text.message(u16(data, 1)):
                if isinstance(token, str):
                    to = (data[4] + WORD_BY) * 32 + data[3] + WORD_BY
                    self.table[to:to + len(token)] = bytes(map(text.tile, token))
                elif token == (text.STRING, PLAYER):
                    self.name = data[3] + WORD_BY - LEFT, data[4] + WORD_BY - TOP
        elif code == TEXT:
            self.message = u16(data, 1)
        elif code in (COLORS, SHOW):
            if code == COLORS:
                self.background = data[1:]
            self._show()
        elif code == PLACE:
            self._place(*data[1:5], u16(data, 5))
        elif code == MOVE:
            figure = self.placed[data[1]]
            figure[2] = figure[2] + u16(data, 2) & 0xFFFF
            self._emit(DO_MOVE, data[1], self._pose(*figure[2:]), *data[4:])
        elif code == REMOVE:
            del self.placed[data[1]]
            self._emit(DO_REMOVE, data[1])
            if len(self.placed) == 2:  # those in the room, not the cast
                self._load_figures()
                self._new_figures()
        elif code == SONG:
            self._wait(self.waited)
            self._emit(DO_SONG, data[1])
            self.waited = 0
        elif code == REPEAT:
            self._one_row()
            self.loop, self.times = (at + 2, self._poses_now()), data[1]
            self._emit(DO_REPEAT, data[1])
        elif code == AGAIN:
            if self.loop != (u16(data, 1) + BANK, self._poses_now()):
                raise ValueError("a loop in the ending can't be repeated")
            self._emit(DO_AGAIN)
            self.times = 1
        else:
            raise ValueError(f"unexpected command {code:#x} in the ending")

    def _poses_now(self):
        return {number: figure[2] for number, figure in self.placed.items()}


def ending(rom):
    """Assets for engine/ending.c. The first starts with HEADER: the number of the one
    with the script, and where in there its parts are."""
    made = Compiler(rom)
    parts = [b"".join(made.script), b"".join(made.poses),
             gfx.nes_palettes_to_gbc(b"".join(made.colours)), bytes(made.texts)]
    number, at = struct.unpack("<BH", made.store.put(b"".join(parts)))
    offsets = [at + sum(map(len, parts[:i])) for i in range(len(parts))]
    struct.pack_into(HEADER, made.store.assets[0], 0, number, *offsets)
    return list(map(bytes, made.store.assets))
