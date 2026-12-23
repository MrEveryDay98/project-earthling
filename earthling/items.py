"""Decodes the source game's item table: 8 bytes per item in PRG bank 0."""
import struct
from typing import NamedTuple

from .world import u16

# 128 items, then destinations and other things that shops sell the same way.
ITEMS, COUNT = 0x1800, 184
NAME_LENGTH = 11
RECORD = 16  # bytes per item in the engine's table


class Item(NamedTuple):
    name: bytes  # characters, see text.char()
    flags: int
    price: int


def items(prg):
    out = []
    for number in range(COUNT):
        at = ITEMS + number * 8
        start = u16(prg, at) - 0x8000
        name = prg[start:prg.index(0, start)] if start >= 0 else b""
        if len(name) > NAME_LENGTH:
            raise ValueError(f"item {number} has an overlong name")
        out.append(Item(name, prg[at + 2], u16(prg, at + 6)))
    return out


def pack_items(prg):
    """Per item: name, zero-padded to 12 bytes, flags, unused, price."""
    return b"".join(struct.pack("<12sBxH", *item) for item in items(prg))
