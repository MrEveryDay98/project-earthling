"""Turns a parsed ROM into the asset list consumed by the engine."""
import struct

from . import (actors, backgrounds, dialogue, ending, fights, gfx, items, pack, party, ship, songs,
               sounds, title)
from .music import Music
from .text import Text
from .world import REGIONS, TILESETS, World


AREA_SIZE = 33  # engine/world.c


def encode_doors(doors):
    out = bytearray([len(doors)])
    for *numbers, facing, audible in doors:
        out += struct.pack("<4H3B", *numbers, (4 if facing is None else facing) | audible << 7)
    return bytes(out)


def assets(rom, soft_flashes=False):
    world = World(rom)
    # The large member's tiles go where the source has none, CHR bank 0xFE.
    robot, _ = actors.robot_tiles(rom.prg, rom.chr)
    tiles = gfx.nes_to_gb_tiles(rom.chr[:-len(robot)] + robot)
    for page in range(len(tiles) // 0x1000):
        yield pack.CHR, page, tiles[page * 0x1000:(page + 1) * 0x1000]
    used = set()
    for index in REGIONS:
        region = world.region(index)
        used.update(region[0x2000::4])
        yield pack.REGION, index, region
    for index in range(TILESETS):
        yield pack.TILESET, index, world.tileset(index)
    # One table: the pack's directory is too small for an entry per area.
    yield pack.AREA, 0, b"".join(
        world.area(index) if index in used else bytes(AREA_SIZE)
        for index in range(max(used) + 1))
    for index, doors in enumerate(world.doors()):
        if doors:
            yield pack.DOORS, index, encode_doors(doors)
    yield pack.PLAYER, 0, world.player()
    yield pack.START, 0, struct.pack("<2H9B", *world.start(), *world.first_levels(),
                                     world.first_song())
    lists, chunks = actors.pack_actors(world, pack.BANK)
    yield pack.PLAYER, 1, actors.pack_figures(world, chunks, pack.BANK)
    for number, records in lists.items():
        yield pack.ACTORS, number, records
    for number, chunk in enumerate(chunks):
        yield pack.FRAMES, number, chunk
    for number, chunk in enumerate(actors.pack_scripts(world)):
        yield pack.SCRIPTS, number, chunk
    yield pack.ITEMS, 0, items.pack_items(rom.prg)
    yield pack.CHARACTERS, 0, party.characters(rom.prg)
    yield pack.RULES, 0, (party.rules(rom.prg) + gfx.nes_palettes_to_gbc(range(64))
                             + bytes((soft_flashes,)))
    for number, picture in enumerate(title.pictures(rom)):
        yield pack.PICTURE, number, picture
    yield pack.NAMES, 0, title.names(rom)
    for number, blob in enumerate(fights.assets(rom)):
        yield pack.BATTLE, number, blob
    yield pack.BATTLE, 2, ship.scene(rom)
    for number, blob in enumerate(ending.ending(rom)):
        yield pack.BATTLE, 3 + number, blob
    for number, blob in enumerate(backgrounds.assets(rom)):
        yield pack.BACKGROUNDS, number, blob
    index, chunks = dialogue.pack_script(Text(rom), pack.BANK)
    yield pack.TEXT_INDEX, 0, index
    for number, chunk in enumerate(chunks):
        yield pack.TEXT, number, chunk
    for number, chunk in enumerate(songs.pack_songs(Music(rom))):
        yield pack.MUSIC, number, chunk
    yield pack.SOUNDS, 0, sounds.pack_sounds(sounds.Sounds(rom))
