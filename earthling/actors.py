"""Converts map objects into the engine's per-list actor records."""
import struct

from . import objects
from .world import BANK, OBJECT_BANKS

SOLID, TALKS, TURNS, GIFT, HIDE_IF_SET, HIDE_IF_CLEAR = 1, 2, 4, 8, 16, 32
MAX_ACTORS = 40  # engine/actors.c
TURNS_TO_PLAYER = 0x10  # the one type that does so when talked to


def _frames(prg, obj, banks):
    """8 frames (up, right, down, left; 2 steps each) of dx, dy, tile, flags.

    Tiles 128-255 move to VRAM bank 1, at 128 * (index of the CHR bank).
    """
    out = bytearray()
    for facing in range(0, 8, 2):
        for step in range(2):
            for dx, dy, tile, flags in objects.frame(prg, obj, facing, step):
                if tile & 128:
                    tile = tile & 127 | banks.index(obj.chr_bank) << 7
                    flags |= 0x08
                out += bytes((dx, dy, tile, flags))
    return bytes(out)


def _flags(obj):
    return (SOLID * obj.solid | TALKS * obj.talks
            | TURNS * (obj.type == TURNS_TO_PLAYER)
            | GIFT * (obj.type == objects.GIFT)
            | HIDE_IF_SET * (obj.hide_op == objects.HIDE_IF_SET)
            | HIDE_IF_CLEAR * (obj.hide_op == objects.HIDE_IF_CLEAR))


def pack_actors(world, chunk_size):
    """Returns ({list: records}, frame chunks).

    A list is: count, two sprite CHR banks (0 = unused), script chunk, then
    16-byte records of x, y, facing, movement, flags, hardware sprites, frame
    chunk and offset, slot, event flag that decides presence, offset of the
    source record in the script chunk, and script start relative to that. Gift
    boxes have their opened-flag and item numbers in the last two.
    """
    lists, chunks, seen = {}, [bytearray()], {}
    for number, found in enumerate(objects.objects(world)):
        if not found:
            continue
        banks = sorted({o.chr_bank for o in found if o.chr_bank})
        if len(banks) > 2 or len(found) > MAX_ACTORS:
            raise ValueError(f"object list {number} exceeds the engine's limits")
        script_chunk = OBJECT_BANKS.index(found[0].base // BANK)
        out = bytearray((len(found), *(banks + [0, 0])[:2], script_chunk))
        for o in found:
            blob = _frames(world.prg, o, banks)
            if blob not in seen:
                if len(chunks[-1]) + len(blob) > chunk_size:
                    chunks.append(bytearray())
                seen[blob] = (len(chunks) - 1, len(chunks[-1]))
                chunks[-1] += blob
            script = ((o.gift_flag, o.item) if o.type == objects.GIFT
                      else (o.base % BANK, o.script - o.base))
            out += struct.pack("<2H5BH2BHB", o.x, o.y, o.facing >> 1, o.movement,
                               _flags(o), o.sprites, *seen[blob], o.slot,
                               o.hide_flag, *script)
        lists[number] = bytes(out)
    return lists, [bytes(c) for c in chunks]


def pack_scripts(world):
    """The object banks whole: scripts call into each other within a bank."""
    return [world.prg[bank * BANK:(bank + 1) * BANK] for bank in OBJECT_BANKS]
