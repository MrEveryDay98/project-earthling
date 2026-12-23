import struct
import unittest

from earthling import actors, convert, dialogue, gfx, ines, items, pack, text, world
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


class DialogueTest(unittest.TestCase):
    def lines(self, *tokens):
        return [("*" if wait else "") + "".join(
            a if isinstance(a, str) else "<>" for a in line)
            for wait, line in dialogue.layout(tokens + ((text.LINE,), (text.END,)))]

    def test_decodes_fixture(self):
        script = text.Text(fixture.build())
        for number, tokens in fixture.MESSAGES.items():
            self.assertEqual(script.message(number), tokens)
        self.assertEqual(script.message(9), [])

    def test_keeps_breaks_that_fit(self):
        self.assertEqual(self.lines(" Short", (text.LINE,), " lines stay."),
                         ["Short", "lines stay."])

    def test_wraps_paragraph_and_keeps_pages(self):
        self.assertEqual(
            self.lines(*fixture.MESSAGES[901][:-2]),
            ["Testing the window", "with a long line", "here and here.", "*Page two."])

    def test_leaves_room_for_the_longest_name(self):
        name = (text.STRING, 0x7478)  # up to 7 characters
        self.assertEqual(self.lines(" 0123456789 ", name), ["0123456789 <>"])
        self.assertEqual(self.lines(" 0123456789A ", name), ["0123456789A", "<>"])

    def test_rejoins_hyphenated_words_and_splits_endless_ones(self):
        self.assertEqual(self.lines(" well-", (text.LINE,), " known to nearly everyone"),
                         ["well-known to", "nearly everyone"])
        self.assertEqual(self.lines(" " + "x" * 40), ["x" * 18, "x" * 18, "x" * 4])

    def test_pack_index(self):
        index, chunks = dialogue.pack_script(text.Text(fixture.build()), 0x4000)
        self.assertEqual(index[6 * 3], 0xFF)  # positioned text is left out
        at = index[5 * 3 + 1] | index[5 * 3 + 2] << 8
        self.assertEqual(chunks[0][at:at + 8],
                         bytes((0xC8, 0xE9, 0xA0, 0x21, 0x78, 0x74, 0xA1, 0)))


class ActorsTest(unittest.TestCase):
    def test_records(self):
        lists, chunks = actors.pack_actors(world.World(fixture.build()), 0x4000)
        self.assertEqual(list(lists), [7])
        self.assertEqual(lists[7][:4], bytes((5, fixture.LIST_CHR, 0, 0)))
        statue, _, ghost, gift = [
            struct.unpack_from("<2H5BH2BHB", lists[7], 4 + i * 16) for i in range(4)]
        solid = actors.SOLID | actors.TALKS
        # x, y, facing, movement, flags, sprites
        self.assertEqual(statue[:6], fixture.STATUE + (2, 0, solid | actors.TURNS, 4))
        self.assertEqual(statue[8:], (1, 0, 0x140, 6))  # slot 0 is a door
        self.assertEqual(ghost[4], solid | actors.HIDE_IF_CLEAR)
        self.assertEqual(ghost[8:10], (3, fixture.GHOST_FLAG))
        self.assertEqual(gift[4], actors.SOLID | actors.GIFT)
        self.assertEqual(gift[10:], (fixture.GIFT_FLAG, fixture.GIFT_ITEM))
        self.assertEqual(statue[6:8], ghost[6:8])  # same frames, stored once

    def test_items(self):
        table = items.pack_items(fixture.build().prg)
        record = table[fixture.GIFT_ITEM * items.RECORD:][:items.RECORD]
        self.assertEqual("".join(map(text.char, record[:4])), fixture.ITEM_NAME)
        self.assertEqual(record[4:], bytes(8) + bytes((0x3F, 0, 120, 0)))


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
