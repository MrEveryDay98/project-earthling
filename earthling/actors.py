"""Converts map objects into the engine's per-list actor records."""
import struct

from . import objects
from .world import BANK, OBJECT_BANKS, SPRITES, u16

SOLID, TALKS, TURNS, GIFT, HIDE_IF_SET, HIDE_IF_CLEAR = 1, 2, 4, 8, 16, 32
MAX_ACTORS = 40  # engine/actors.c
TURNS_TO_PLAYER = 0x10  # the one type that does so when talked to


def _frames(prg, obj, banks):
    """8 frames (up, right, down, left; 2 steps each) of dx, dy, tile, flags.

    Tiles 128-255 move to VRAM bank 1, at 128 * (index of the CHR bank). Things that
    tremble have one picture only, also when they walk; what follows it is another's.
    """
    out = bytearray()
    steps = (0, 0) if obj.movement == objects.TREMBLE_WANDER else (0, 1)
    for facing in range(0, 8, 2):
        for step in steps:
            for dx, dy, tile, flags in objects.frame(prg, obj, facing, step):
                if tile & 128:
                    tile = tile & 127 | banks.index(obj.chr_bank) << 7
                    flags |= 0x08
                out += bytes((dx, dy, tile, flags))
    return bytes(out)


def _figure(prg, entries, sprites, page, moved={}):
    """Frames at these PRG offsets, with tiles 128-255 on a page of VRAM bank 1."""
    out = bytearray()
    for at in entries:
        for dx, dy, tile, flags in objects.picture(prg, at, sprites):
            tile = moved.get(tile, tile)
            if tile & 128:
                tile, flags = tile & 127 | page << 7, flags | 0x08
            out += bytes((dx, dy, tile, flags))
    return bytes(out)


def _frame_entries(prg, record):
    at = SPRITES + u16(prg, record + 0x1E) - 0x8000
    return range(at, at + 32, 4)


def robot_tiles(prg, chr_):
    """The large party member's tiles 128-255, with those of the other leg in
    places that no frame uses, and where these are.

    The source switches between two CHR banks at every step instead.
    """
    record = objects.CHARACTERS + (objects.ROBOT - 1) * objects.CHARACTER_SIZE
    used = {entry[2] for at in _frame_entries(prg, record)
            for entry in objects.picture(prg, at, prg[record + 0x1D] & 15)}
    first, other = (chr_[bank * 0x400:][:0x800] for bank in objects.ROBOT_CHR)
    tiles, moved = bytearray(first), {}
    free = iter(sorted(set(range(128, 256)) - used))
    for tile in sorted(used):
        at = (tile - 128) * 16
        if at >= 0 and first[at:at + 16] != other[at:at + 16]:
            moved[tile] = next(free)
            to = (moved[tile] - 128) * 16
            tiles[to:to + 16] = other[at:at + 16]
    return bytes(tiles), moved


def pack_figures(world, chunks, chunk_size):
    """Adds the party's and the vehicles' frames to the frame chunks.

    Returns a table of frame chunk, hardware sprites and offset, for each of the
    7 characters able and then fainted, the vehicles, opcode 6A, and soot. Characters
    have 8 frames like actors, and the large one 8 more with the other leg;
    vehicles have two for each of 8 facings.
    """
    prg, figures = world.prg, []
    for fainted in (0, objects.FAINTED):
        for number in range(objects.CHARACTER_COUNT):
            record = objects.CHARACTERS + number * objects.CHARACTER_SIZE
            sprites = prg[record + 0x1D] & 15
            entries = [at + fainted for at in _frame_entries(prg, record)]
            blob = _figure(prg, entries, sprites, sprites > 4)
            if sprites > 4:
                blob += _figure(prg, entries, sprites, 1, robot_tiles(prg, world.chr)[1])
            figures.append((sprites, blob))
    for pointer, offsets, animated in objects.VEHICLES:
        entries = [SPRITES + pointer - 0x8000 + offset + step * 4
                   for facing, offset in enumerate(offsets)
                   for step in (0, facing in animated)]
        figures.append((objects.VEHICLE_SPRITES, _figure(
            prg, entries, objects.VEHICLE_SPRITES, 1)))
    figures.append((4, _figure(
        prg, [SPRITES + pointer - 0x8000 for pointer in objects.SPARKS], 4, 0)))
    figures.append((4, _figure(prg, [SPRITES + objects.SOOT - 0x8000], 4, 0)))
    table = bytearray()
    for sprites, blob in figures:
        if len(chunks[-1]) + len(blob) > chunk_size:
            chunks.append(b"")
        table += struct.pack("<2BH", len(chunks) - 1, sprites, len(chunks[-1]))
        chunks[-1] += blob
    return bytes(table)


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
    boxes have their opened-flag and item numbers in the last two, and markers
    the flag that they set in place of the first.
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
