import struct
import unittest

from earthling import convert, gfx, ines, pack, world
from tests import fixture


class InesTest(unittest.TestCase):
    def header(self, *tail):
        return b"NES\x1a" + bytes(tail).ljust(12, b"\0")

    def test_parses_sizes_and_mapper(self):
        rom = ines.parse(self.header(2, 1, 0x40) + bytes(0x8000) + b"\1" * 0x2000)
        self.assertEqual((len(rom.prg), len(rom.chr), rom.mapper), (0x8000, 0x2000, 4))
        self.assertEqual(rom.chr[0], 1)

    def test_skips_trainer(self):
        rom = ines.parse(self.header(1, 1, 0x44) + b"\7" * 512 + bytes(0x6000))
        self.assertEqual(rom.prg[0], 0)

    def test_rejects_bad_files(self):
        for data in (b"", b"PK\3\4" + bytes(40), self.header(2, 1, 0x40) + bytes(100)):
            with self.assertRaises(ines.RomError):
                ines.parse(data)

    def test_rejects_other_games(self):
        with self.assertRaises(ines.RomError):
            ines.check_supported(ines.parse(self.header(1, 1, 0x10) + bytes(0x6000)))
        with self.assertRaises(ines.RomError):
            world.check_supported(fixture.build())


class GfxTest(unittest.TestCase):
    def test_interleaves_planes(self):
        self.assertEqual(gfx.nes_to_gb_tiles(bytes(range(16))),
                         bytes((0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15)))

    def test_hues(self):
        for color, strongest in ((0x16, 0), (0x1A, 1), (0x12, 2)):
            rgb = gfx.nes_rgb(color)
            self.assertEqual(rgb.index(max(rgb)), strongest)
        self.assertEqual(gfx.nes_rgb(0x0F), (0, 0, 0))
        self.assertEqual(gfx.nes_rgb(0x30), (255, 255, 255))


class WorldTest(unittest.TestCase):
    def setUp(self):
        self.world = world.World(fixture.build())

    def test_region_masks_and_resolves(self):
        x, y = fixture.START
        region = self.world.region(y >> 7)
        row = (y >> 2 & 31) * 256 + (x >> 2)
        self.assertEqual(region[row + 256], fixture.WALL)
        self.assertEqual(region[row + 2], fixture.WALL)  # from the saved state
        sector = 0x2000 + (y >> 4 & 7) * 256 + (x >> 4) * 4
        self.assertEqual(region[sector:sector + 4],
                         bytes((fixture.AREA_A, 7, fixture.CHR_A, fixture.CHR_B)))

    def test_area_strips_metadata_colours(self):
        area = self.world.area(1)
        self.assertEqual(len(area), 33)
        self.assertEqual(area[32], fixture.FILL)
        self.assertEqual(area[24:26], area[0:2])  # black, not the metadata

    def test_doors_and_start(self):
        doors = self.world.doors()
        self.assertEqual(len(doors), 64)
        self.assertEqual(doors[7], [fixture.DOOR + (2,)])
        self.assertEqual(sum(map(len, doors)), 1)
        self.assertEqual(self.world.start(), fixture.START)


class PackTest(unittest.TestCase):
    def test_entries_are_aligned_and_inside_banks(self):
        assets = list(convert.assets(fixture.build()))
        data = pack.build(assets)
        self.assertEqual(data[:6], b"ELPK" + bytes((pack.VERSION, len(assets))))
        for i, (kind, ident, blob) in enumerate(assets):
            k, n, bank, at, size = struct.unpack_from("<BBHHH", data, 6 + i * 8)
            self.assertEqual((k, n, at % pack.ALIGN), (kind, ident, 0))
            self.assertLessEqual(at + size, 0x8000)
            offset = (bank - pack.PACK_BANK) * pack.BANK + at - 0x4000
            self.assertEqual(data[offset:offset + size], blob)

    def test_refuses_code_outside_bank_zero(self):
        engine = bytearray(pack.PACK_BANK * pack.BANK)
        pack.link(bytes(engine), b"")
        engine[0x5000] = 1
        with self.assertRaises(ValueError):
            pack.link(bytes(engine), b"")


if __name__ == "__main__":
    unittest.main()
