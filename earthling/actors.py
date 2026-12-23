"""Converts map objects into the engine's per-list actor records."""
import struct

from . import objects

SOLID, TALKS = 1, 2
MAX_ACTORS = 40  # engine/actors.c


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


def pack_actors(world, chunk_size):
    """Returns ({list: records}, frame chunks). Only objects that exist in the
    new-game state are included.

    A list is: count, two sprite CHR banks (0 = unused), then 11-byte records
    of x, y, facing, movement, flags, hardware sprites, frame chunk, offset.
    """
    lists, chunks, seen = {}, [bytearray()], {}
    for number, found in enumerate(objects.objects(world)):
        found = [o for o in found if o.visible()]
        if not found:
            continue
        banks = sorted({o.chr_bank for o in found if o.chr_bank})
        if len(banks) > 2 or len(found) > MAX_ACTORS:
            raise ValueError(f"object list {number} exceeds the engine's limits")
        out = bytearray((len(found), *(banks + [0, 0])[:2]))
        for o in found:
            blob = _frames(world.prg, o, banks)
            if blob not in seen:
                if len(chunks[-1]) + len(blob) > chunk_size:
                    chunks.append(bytearray())
                seen[blob] = (len(chunks) - 1, len(chunks[-1]))
                chunks[-1] += blob
            out += struct.pack("<2H5BH", o.x, o.y, o.facing >> 1, o.movement,
                               SOLID * o.solid | TALKS * o.talks, o.sprites,
                               *seen[blob])
        lists[number] = bytes(out)
    return lists, [bytes(c) for c in chunks]
