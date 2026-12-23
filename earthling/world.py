"""Decodes the source game's world data. Format notes: docs/rom-format.md."""
import struct

from . import gfx
from .ines import RomError

# SHA-1 of PRG+CHR for every dump whose offsets below have been verified.
SUPPORTED = {
    "8e9bd7f4d3999c973c1f2c28a995311267586c87":
        "EarthBound Beginnings (USA, Europe) (Virtual Console)",
}

BANK = 0x2000
REGIONS = range(1, 8)  # 128-metatile-high strips; strip 0 holds text instead
TILESETS = 32
OBJECT_BANKS = (0x10, 0x11, 0x12)
DOOR_TYPES = (1, 3, 4)
COLLISION = 0x28000
AREAS = 0x29000
SPRITES = 0x2A000
NEW_GAME_STATE = 0x31E00  # 64 bytes copied to RAM when a new game starts
GROWTH = 0x1DC0  # 8 bytes per character; the first sets the pace of levelling
SPRITE_PALETTES = 0x3CF9C
SPRITE_CHR = 0x60 * 0x400


def u16(data, at):
    return data[at] | data[at + 1] << 8


def check_supported(rom):
    if rom.sha1 not in SUPPORTED:
        raise RomError(f"unsupported dump (SHA-1 {rom.sha1}); supported: "
                       + ", ".join(SUPPORTED.values()))
    return SUPPORTED[rom.sha1]


class World:
    def __init__(self, rom):
        self.prg, self.chr = rom.prg, rom.chr
        self.state = self.prg[NEW_GAME_STATE:NEW_GAME_STATE + 64]

    def _resolve(self, value):
        """Values with bit 7 set are looked up in the save state.

        They change with story progress; only the new-game value is used so far.
        """
        return self.state[value & 63] if value & 0x80 else value

    def region(self, index):
        """8192 block numbers (256x32), then 512 sectors (64x8) of 4 bytes."""
        blocks = self.prg[index * 2 * BANK:][:BANK]
        sectors = self.prg[(index * 2 + 1) * BANK + 0x1800:][:0x800]
        return (bytes(self._resolve(b) & 0x7F for b in blocks)
                + bytes(b & 63 for b in sectors))

    def tileset(self, index):
        """64 blocks x 16 metatiles, their palettes, tiles, then collision."""
        base = (index >> 1 | 1) * BANK
        slot = index & 3
        blocks = self.prg[base + slot * 0x400:][:0x400]
        palettes = self.prg[base + 0x1000 + slot * 0x400:][:0x400]
        tiles = self.prg[base + 0x1000 + slot * 0x200:][:0x200]
        collision = self.prg[COLLISION + index * 0x80:][:0x80]
        return (blocks + bytes(p >> 6 for p in palettes)
                + bytes(t & 63 for t in tiles) + collision)

    def area(self, index):
        """Four background palettes, then the block drawn outside the area."""
        colors = bytearray(self.prg[AREAS + index * 16:][:16])
        # Two colour slots are reused for metadata and patched at load time.
        fill = colors[14]
        colors[12], colors[14] = 0x0F, 0x30
        return (gfx.nes_palettes_to_gbc(self._resolve(c) & 63 for c in colors)
                + bytes([self._resolve(fill) & 0x7F]))

    def object_lists(self):
        for bank in OBJECT_BANKS:
            data = self.prg[bank * BANK:][:BANK]
            for i in range((u16(data, 0) - 0x8000) // 2):
                at = u16(data, i * 2) - 0x8000
                records = []
                while pointer := u16(data, at):
                    records.append(data[pointer - 0x8000:])
                    at += 2
                yield records

    def doors(self):
        """Per object list: [(x, y, to_x, to_y, to_facing, song)].

        Positions are in metatiles; song 0 keeps the current one."""
        result = []
        for records in self.object_lists():
            doors = []
            for r in records:
                if r[0] & 63 in DOOR_TYPES:
                    x, y, to_x, to_y = struct.unpack_from("<4H", r)
                    doors.append((x >> 6, y >> 6, to_x >> 6, to_y >> 6,
                                  (to_y & 7) >> 1, to_x & 63))
            result.append(doors)
        return result

    def start(self):
        # The saved position is the camera; the player stands at its centre.
        return ((u16(self.state, 4) >> 6) + 8, (u16(self.state, 6) >> 6) + 7)

    def first_levels(self):
        """Experience to reach level 2, for characters 0-7."""
        # The game computes (level + 1)^2 * (level + 2) * growth / 256.
        return [2 * 2 * 3 * self.prg[GROWTH + i * 8] >> 8 for i in range(8)]

    def first_song(self):
        return u16(self.state, 4) & 63

    def player(self):
        """4 sprite palettes, 8 frames (up, right, down, left; 2 each) of four
        (dx, dy, tile, attributes) sprites, then 128 tiles."""
        out = bytearray(
            gfx.nes_palettes_to_gbc(self.prg[SPRITE_PALETTES:][:16]))
        for frame in range(8):
            pointer, first_tile, palettes = struct.unpack_from(
                "<HBB", self.prg, SPRITES + frame * 4)
            for i in range(4):
                dx, dy, flags, tile = self.prg[
                    SPRITES + pointer - 0x8000 + i * 4:][:4]
                palette = palettes >> (flags & 3) * 2 & 3
                if flags & 0x10:
                    tile += first_tile
                out += bytes(((dx - 0x10) & 255, (dy - 0x20) & 255, tile & 127,
                              (flags & 0xC0) >> 1 | palette))
        return bytes(out) + gfx.nes_to_gb_tiles(self.chr[SPRITE_CHR:][:0x800])
