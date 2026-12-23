"""Decodes the source game's item table: 8 bytes per item in PRG bank 0."""
import struct
from typing import NamedTuple

from .world import u16

# 128 items, then places and other things that shops sell the same way, then 64
# psychic powers from PSI on.
ITEMS, COUNT = 0x1800, 256
PSI = 0xC0
NAME_LENGTH = 15
RECORD = 32  # bytes per item in the engine's table


class Item(NamedTuple):
    name: bytes  # characters, see text.char()
    data: bytes  # flags, equipment, field action, battle action
    price: int


def items(prg):
    out = []
    for number in range(COUNT):
        at = ITEMS + number * 8
        start = u16(prg, at) - 0x8000
        name = prg[start:prg.index(0, start)] if start >= 0 else b""
        if len(name) > NAME_LENGTH:
            raise ValueError(f"item {number} has an overlong name")
        out.append(Item(name, prg[at + 2:at + 6], u16(prg, at + 6)))
    return out


def pack_items(prg):
    """Per item: name, zero-padded to 16 bytes, data, price, 10 unused bytes."""
    return b"".join(struct.pack("<16s4sH10x", *item) for item in items(prg))
