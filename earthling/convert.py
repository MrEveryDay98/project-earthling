"""Turns a parsed ROM into the asset list consumed by the engine."""
import struct

from . import actors, dialogue, gfx, pack
from .text import Text
from .world import REGIONS, TILESETS, World


def encode_doors(doors):
    out = bytearray([len(doors)])
    for x, y, to_x, to_y, facing in doors:
        out += struct.pack("<4HB", x, y, to_x, to_y, facing)
    return bytes(out)


def assets(rom):
    world = World(rom)
    tiles = gfx.nes_to_gb_tiles(rom.chr)
    for page in range(len(tiles) // 0x1000):
        yield pack.CHR, page, tiles[page * 0x1000:(page + 1) * 0x1000]
    used = set()
    for index in REGIONS:
        region = world.region(index)
        used.update(region[0x2000::4])
        yield pack.REGION, index, region
    for index in range(TILESETS):
        yield pack.TILESET, index, world.tileset(index)
    for index in sorted(used):
        yield pack.AREA, index, world.area(index)
    for index, doors in enumerate(world.doors()):
        if doors:
            yield pack.DOORS, index, encode_doors(doors)
    yield pack.PLAYER, 0, world.player()
    yield pack.START, 0, struct.pack("<2H", *world.start())
    lists, chunks = actors.pack_actors(world, pack.BANK)
    for number, records in lists.items():
        yield pack.ACTORS, number, records
    for number, chunk in enumerate(chunks):
        yield pack.FRAMES, number, chunk
    index, chunks = dialogue.pack_script(Text(rom), pack.BANK)
    yield pack.TEXT_INDEX, 0, index
    for number, chunk in enumerate(chunks):
        yield pack.TEXT, number, chunk
