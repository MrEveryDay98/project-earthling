"""Re-wraps the script for the Game Boy Color's narrower dialogue window."""
import struct

from . import text

WIDTH = 18  # columns inside the window's border
BULLET = text.char(0xC0)

# Longest value each inserted string can have, by NES address.
_NAME, _ITEM, _LONG = 7, 11, 17
_STRING_WIDTHS = {0x6D04: _ITEM, 0x6D24: _ITEM, 0x0590: _ITEM,
                  0x7689: _ITEM, 0x7420: _LONG}
_NUMBER_WIDTHS = {1: 3, 2: 5, 3: 8}  # digits, by size in bytes

# Output control bytes, the same as the source game's.
_BYTES = {text.END: 0x00, text.LINE: 0x01, text.PAUSE: 0x03}


def width(atoms):
    total = 0
    for atom in atoms:
        if isinstance(atom, str):
            total += len(atom)
        elif atom[0] == text.STRING:
            total += _STRING_WIDTHS.get(atom[1], _NAME)
        elif atom[0] == text.NUMBER:
            total += max(atom[3], _NUMBER_WIDTHS[atom[2]])
    return total


def paragraphs(tokens, margin=False):
    """Yields (waits_for_button, lines). A bullet, wait or blank line starts one.

    The first column only ever holds the bullet or a space: it goes unless margin.
    """
    lines, line = [], []
    for token in tokens:
        if token[0] in (text.LINE, text.END, text.STOP):
            lines.append(line)
            line = []
        else:
            line.append(token)
    if not lines[-1]:
        lines.pop()  # every message ends with a line break
    paragraph, wait = [], False
    for line in lines:
        pause = bool(line) and line[0] == (text.PAUSE,)
        line = line[pause:]
        bullet = bool(line) and line[0][:1] == BULLET
        if paragraph and (pause or bullet or not line or not paragraph[-1]):
            yield wait, paragraph
            paragraph, wait = [], False
        if not margin and line and isinstance(line[0], str) and line[0][0] in (BULLET, " "):
            line = [line[0][1:]] + line[1:] if len(line[0]) > 1 else line[1:]
        wait |= pause
        paragraph.append(line)
    if paragraph:
        yield wait, paragraph


def words(lines):
    """Splits lines into words, each a list of text and inserts."""
    out, word = [], []
    for line in lines:
        for atom in line:
            if not isinstance(atom, str):
                word.append(atom)
                continue
            for i, piece in enumerate(atom.split(" ")):
                if i and word:
                    out.append(word)
                    word = []
                if piece:
                    word.append(piece)
        # A word hyphenated at the line's end continues on the next line.
        if word and not (isinstance(word[-1], str) and len(word[-1]) > 1
                         and word[-1][-1] == "-" and word[-1][-2] != "-"):
            out.append(word)
            word = []
    return out + [word] if word else out


def _wrap(lines):
    """Leaves a paragraph alone if it fits; otherwise re-flows all of it."""
    if all(width(line) <= WIDTH for line in lines):
        return lines
    out = [[]]
    for word in words(lines):
        while width(word) > WIDTH:  # only a hyphenated or unbroken run
            word, rest = _split(word)
            if out[-1]:
                out.append([])
            out[-1] += word
            word = rest
        if out[-1] and width(out[-1]) + 1 + width(word) > WIDTH:
            out.append([])
        out[-1] += ([" "] if out[-1] else []) + word
    return out


def _split(word):
    """Splits an overlong word at the last point that fits."""
    head, used = [], 0
    for i, atom in enumerate(word):
        size = width([atom])
        if used + size > WIDTH:
            if isinstance(atom, str) and used < WIDTH:
                cut = WIDTH - used
                return head + [atom[:cut]], [atom[cut:]] + word[i + 1:]
            return head, word[i:]
        head.append(atom)
        used += size
    return head, []


def layout(tokens):
    """[(waits_for_button, line)] with every line at most WIDTH wide."""
    out = []
    for wait, lines in paragraphs(tokens):
        for i, line in enumerate(_wrap(lines)):
            out.append((wait and i == 0, line))
    return out


def encode(tokens):
    """Bytes for the engine: tile numbers and the source's control bytes."""
    out = bytearray()
    for number, (wait, line) in enumerate(layout(tokens)):
        if number:
            out.append(_BYTES[text.LINE])
        if wait:
            out.append(_BYTES[text.PAUSE])
        for atom in line:
            if isinstance(atom, str):
                out += bytes(map(text.tile, atom))
            elif atom[0] == text.STRING:
                out += struct.pack("<BH", 0x21, atom[1])
            elif atom[0] == text.NUMBER:
                out += struct.pack("<BHBB", 0x23, *atom[1:])
    return bytes(out) + bytes([_BYTES[text.END]])


def pack_script(script, chunk_size):
    """Returns (index, chunks). The index has 3 bytes per message: chunk number
    and offset, or 0xFF if there is no message to show in the window."""
    index, chunks, seen = bytearray(), [bytearray()], {}
    for number in range(len(script)):
        tokens = script.message(number)
        # Absolutely positioned screens (credits) need a layout of their own.
        if not tokens or any(t[0] in (text.MOVE, text.REPEAT, text.JUMP)
                             for t in tokens):
            index += b"\xff\0\0"
            continue
        blob = encode(tokens)
        if blob not in seen:
            if len(chunks[-1]) + len(blob) > chunk_size:
                chunks.append(bytearray())
            seen[blob] = (len(chunks) - 1, len(chunks[-1]))
            chunks[-1] += blob
        index += struct.pack("<BH", *seen[blob])
    return bytes(index), [bytes(c) for c in chunks]
