import struct
import unittest

from earthling import (actors, convert, dialogue, gfx, ines, items, music, pack, songs,
                       text, world)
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
        self.assertEqual(doors[7], [fixture.DOOR + (2, fixture.DOOR_SONG)])
        self.assertEqual(sum(map(len, doors)), 1)
        self.assertEqual(self.world.start(), fixture.START)
        self.assertEqual(self.world.first_song(), fixture.FIRST_SONG)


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
        self.assertEqual(lists[7][:4], bytes((7, fixture.LIST_CHR, 0, 0)))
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


class SongsTest(unittest.TestCase):
    def setUp(self):
        self.music = music.Music(fixture.build())
        chunks = songs.pack_songs(self.music)
        self.assertEqual([len(c) for c in chunks], [pack.BANK])  # full banks
        self.data = bytes(0x4000) + chunks[0]

    def word(self, at):
        return self.data[at] | self.data[at + 1] << 8

    def streams(self, song):
        first, count = self.data[0x4080:0x4082]
        self.assertEqual((first, count), (1, self.music.count))
        table = self.word(0x4088) + (song - first) * 8
        return [self.word(table + i * 2) for i in range(4)]

    def length(self, op):  # frames, triangle gate
        return tuple(self.data[0x4000 + (op & 63) * 2:][:2])

    def test_pulse(self):
        at = self.streams(fixture.FIRST_SONG)[0]
        self.assertEqual(self.data[at], songs.INSTRUMENT)
        duty, volume = self.data[self.word(at + 1):][:2]
        envelope = self.word(self.word(at + 1) + 2)
        self.assertEqual((duty, volume), (0x80, 0x08))
        self.assertEqual(self.data[envelope:envelope + 6],
                         bytes(v << 4 | 8 for v in fixture.ENVELOPE + (5,)) + b"\0")
        self.assertEqual(self.length(self.data[at + 3])[0], 16)
        self.assertEqual(self.data[at + 4:at + 7],
                         bytes((fixture.A4 // 2, songs.REST, songs.GOTO)))
        self.assertEqual(self.word(at + 7), at)
        # 131072 / (2048 - x) Hz
        value = self.word(0x408A + fixture.A4 // 2 * 2)
        self.assertAlmostEqual(131072 / (2048 - value), 440, delta=1)

    def test_bend(self):
        at = self.word(self.streams(fixture.DOOR_SONG)[1] + 1)
        at = self.word(self.word(at + 4) + fixture.A4 // 2 * 2)
        values = struct.unpack_from("10b", self.data, at)
        for value, offset in zip(values, fixture.BEND):
            self.assertAlmostEqual(value, -1.17 * offset, delta=1)
        self.assertEqual(self.data[at + 10:at + 12], bytes((songs.KEEP, 11)))

    def test_unused_channels_rest(self):
        at = self.streams(1)[0]
        self.assertEqual(self.data[at + 1:at + 3], bytes((songs.REST, songs.GOTO)))
        self.assertEqual(self.word(at + 3), at + 1)

    def test_triangle_gates(self):
        at = self.streams(fixture.FIRST_SONG)[2]
        self.assertEqual(self.length(self.data[at + 3]), (16, 15))
        self.assertEqual(self.data[self.word(at + 6)], songs.HOLD)
        self.assertEqual([songs.gate(n) for n in (1, 2, 65, 72, 96)], [0, 1, 0, 7, 15])

    def test_drums(self):
        # Constant volume 12 until the length counter's 254 / 120 s have passed.
        self.assertEqual(songs.drum((0x1C, 5, 8, 0)), [(127, 0xC8, 0x17), (1, 8, 0x17)])
        # From volume 15 to 0 in 16 / 240 s, cut off after 6 / 120 s.
        fading = songs.drum((0x00, 5, 0x38, 0))
        self.assertEqual([s[:2] for s in fading], [(1, 0xE8), (1, 0xA8), (1, 0x68), (1, 8)])
        # A sample leaves the noise as it is.
        self.assertEqual(songs.drum((0x00, 5, 0x38, 2)), fading)

    def test_samples(self):
        # Up and down in turns of 124 bits: near 100 Hz, over the whole range.
        out = songs.convert_sample(fixture.SAMPLE)
        values = struct.unpack(f"{len(out)}b", out)
        self.assertEqual(len(out) % songs.BLOCK, 0)
        self.assertAlmostEqual(len(fixture.SAMPLE) * 8 * 72 / 1789773,
                               len(out) / songs.RATE, delta=0.004)
        self.assertEqual(max(values), 97)
        self.assertLess(min(values), -80)
        peaks = [i for i in range(1, len(values) - 1)
                 if values[i - 1] <= 0 < values[i]]
        self.assertAlmostEqual((peaks[1] - peaks[0]) / songs.RATE, 256 * 72 / 1789773,
                               delta=0.001)
        self.assertLess(abs(values[len(values) - 3]), 12)  # faded out

    def test_mixing_tables(self):
        table = songs.tables()
        triangle, clip = table[:256], table[256:]
        # Without a drum the bass comes out as the 32 steps in wave RAM.
        self.assertEqual([clip[triangle[i * 8]] for i in range(32)],
                         [*range(15, -1, -1), *range(16)])
        self.assertEqual((clip[127], clip[128]), (15, 0))
        # 440 Hz: the cycle's 65536 parts pass 440 times in 8192 samples.
        self.assertAlmostEqual(songs.bass_step(126), 440 / 8192 * 65536, delta=15)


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
