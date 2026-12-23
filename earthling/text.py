"""Decodes the source game's script. Format notes: docs/text-format.md."""
from .world import u16

COUNT = 2000
POINTERS = 0x30000   # PRG: 3-byte little-endian offsets into the script
SCRIPT = 0x20000     # CHR
SCRIPT_SIZE = 0x20000
CONTROL = 0x3C22C    # PRG: what each byte below 0x40 means
FONT = 0x1F000       # CHR: 16-byte 2bpp glyph of character byte b at b * 16
COLUMNS, ROWS = 22, 4  # dialogue window

# Control codes, after translation through the table at CONTROL.
END, LINE, STOP, PAUSE, MOVE, STRING, REPEAT, NUMBER, JUMP, NOP = range(10)

# Characters 0xA0-0xBF. The rest are ASCII with bit 7 set, or symbols without
# a text equivalent, which decode to U+E000 + byte.
_PUNCTUATION = " !?\u2025$\u00b7\"'():;,-./0123456789"


def char(byte):
    """Character byte (also its tile number) -> str of length 1."""
    if 0xA0 <= byte < 0xA0 + len(_PUNCTUATION):
        return _PUNCTUATION[byte - 0xA0]
    letter = chr(byte & 0x7F)
    if byte & 0x80 and letter.isalpha():
        return letter
    return chr(0xE000 + byte)


def tile(character):
    """Inverse of char()."""
    if character in _PUNCTUATION:
        return 0xA0 + _PUNCTUATION.index(character)
    code = ord(character)
    return code - 0xE000 if code >= 0xE000 else code | 0x80


class Text:
    def __init__(self, rom):
        self.prg = rom.prg
        self.script = rom.chr[SCRIPT:][:SCRIPT_SIZE]
        self.control = self.prg[CONTROL:][:0x40]

    def __len__(self):
        return COUNT

    def pointer(self, index):
        """Offset into the script, or None if the message is unused."""
        if not 0 <= index < COUNT:
            raise IndexError(index)
        at = POINTERS + index * 3
        offset = u16(self.prg, at) | self.prg[at + 2] << 16
        return offset if offset or index == 0 else None

    def message(self, index):
        """Runs of text as str, and (code, *arguments) tuples for the rest:

        (END,) (STOP,)                  end of message; always the last token
        (LINE,)                         next line
        (PAUSE,)                        wait for a button; only starts a line
        (MOVE, column, row)             move the cursor
        (STRING, address)               insert the string at a CPU address
        (REPEAT, character, count)
        (NUMBER, address, size, width)  insert a little-endian number,
                                        right-aligned if width is not 0
        (JUMP, address)                 continue at a CPU address
        """
        at = self.pointer(index)
        return [] if at is None else decode(self.script, at, self.control)


def decode(data, at, control):
    tokens, run = [], ""
    while True:
        byte = data[at]
        at += 1
        code = control[byte] if byte < 0x40 else byte
        if code > NOP:
            if byte < 0x40:
                raise ValueError(f"kana byte {byte:#x} at {at - 1:#x}")
            run += char(byte)
            continue
        if run:
            tokens.append(run)
            run = ""
        if code in (MOVE, REPEAT):
            first, second = data[at], data[at + 1]
            tokens.append((code, char(first) if code == REPEAT else first,
                           second))
            at += 2
        elif code in (STRING, JUMP):
            tokens.append((code, u16(data, at)))
            at += 2
        elif code == NUMBER:
            tokens.append((code, u16(data, at), data[at + 2], data[at + 3]))
            at += 4
        else:
            tokens.append((code,))
        if code in (END, STOP, JUMP):
            return tokens
