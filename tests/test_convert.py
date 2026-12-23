import dataclasses
import struct
import unittest

from earthling import (actors, backgrounds, battle, convert, cpu, dialogue, ending, gfx, ines, items, music,
                       objects, pack, party, ship, songs, sounds, text, title, world)
from earthling import fights as fight_assets
from tests import fights, finale, fixture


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

    def test_region(self):
        x, y = fixture.START
        region = self.world.region(y >> 7)
        row = (y >> 2 & 31) * 256 + (x >> 2)
        self.assertEqual(region[row + 256], fixture.WALL)
        self.assertEqual(region[row + 2], 0x9B)  # from the saved state
        rom = fixture.build()
        prg = bytearray(rom.prg)
        prg[(y >> 7) * 0x4000 + row] = 0x9A  # a part no script changes
        with self.assertRaises(ValueError):
            world.World(dataclasses.replace(rom, prg=bytes(prg))).region(y >> 7)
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
        self.assertEqual(doors[7], [fixture.DOOR + (2, fixture.DOOR_SONG, 1, False)])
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
        self.assertEqual(lists[7][:4], bytes((23, fixture.LIST_CHR, 0x74, 0)))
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
        marker = struct.unpack_from("<2H5BH2BHB", lists[7], 4 + 17 * 16)
        self.assertEqual(marker[:6], fixture.MARKER + (0, objects.MARK, actors.TALKS, 0))
        self.assertEqual(marker[9], fixture.MARKED)

    def test_one_picture(self):
        """What trembles and walks has no second picture; others show it half the way."""
        prg = bytearray(fixture.build().prg)
        statue = objects.objects(world.World(fixture.build()))[7][0]
        for facing in range(4):
            prg[statue.frames + facing * 8 + 6] += 4  # the second picture's tiles
        still = statue._replace(movement=objects.TREMBLE_WANDER)
        for thing, same in ((statue, False), (still, True)):
            frames = actors._frames(prg, thing, [fixture.LIST_CHR])
            pictures = [frames[i:i + 16] for i in range(0, 128, 16)]
            for first, second in zip(pictures[0::2], pictures[1::2]):
                self.assertEqual(first == second, same)

    def test_figures(self):
        chunks = [b"x" * 0x3F80]
        table = actors.pack_figures(world.World(fixture.build()), chunks, 0x4000)
        figures = [struct.unpack_from("<2BH", table, i) for i in range(0, len(table), 4)]
        self.assertEqual(len(figures), 2 * objects.CHARACTER_COUNT + len(objects.VEHICLES) + 2)
        self.assertEqual(figures[0], (0, 4, 0x3F80))
        self.assertEqual(figures[1], (1, 4, 0))  # the first chunk is full
        self.assertEqual(chunks[0][-128:-112], bytes((
            0, 0, 4, 1, 8, 0, 5, 1, 0, 8, 6, 1, 8, 8, 7, 0x21)))
        # The large one has every frame twice, with some tiles of the other leg.
        chunk, sprites, at = figures[objects.ROBOT - 1]
        self.assertEqual(sprites, 10)
        still, walking = fixture.LARGE_TILES
        tiles = [chunks[chunk][at + frame * 40:][2:40:4] for frame in (0, 1, 8, 9)]
        self.assertEqual(tiles[0], bytes(still + i for i in range(10)))
        self.assertEqual(tiles[1], bytes(walking + i for i in range(10)))
        self.assertEqual(tiles[2], tiles[0])
        self.assertEqual(tiles[3], tiles[1][:6] + bytes((128, 129, 130, 131)))
        self.assertEqual({f[1] for f in figures[14:19]}, {objects.VEHICLE_SPRITES})
        # Of opcode 6A: a spark, then what appears.
        chunk, sprites, at = figures[19]
        self.assertEqual((sprites, chunks[chunk][at + 2], chunks[chunk][at + 18]),
                         (4, fixture.SPARK_TILE + 4 - 128, fixture.STONE_TILES + 4 - 128))
        chunk, sprites, at = figures[20]
        self.assertEqual((sprites, chunks[chunk][at + 2]), (4, fixture.SOOT_TILES + 4 - 128))

    def test_colors_are_distinct(self):
        # Those that the engine may have to darken: all but the blacks.
        colors = struct.unpack("<64H", gfx.nes_palettes_to_gbc(range(64)))
        bright = [c for c in colors[16:] if c]
        self.assertEqual(len(set(bright)), len(bright))

    def test_large_member_tiles(self):
        rom = fixture.build()
        data = dict((a[:2], a[2]) for a in convert.assets(rom))[pack.CHR, 0x3F][-0x800:]
        first, other = (gfx.nes_to_gb_tiles(rom.chr[bank * 0x400:][:0x800])
                        for bank in objects.ROBOT_CHR)
        moved = (fixture.LARGE_TILES[1] + 6 - 128) * 16
        self.assertEqual(data[:64], other[moved:moved + 64])
        self.assertEqual(data[64:], first[64:])

    def test_items(self):
        table = items.pack_items(fixture.build().prg)
        record = table[fixture.GIFT_ITEM * items.RECORD:][:items.RECORD]
        self.assertEqual("".join(map(text.char, record[:4])), fixture.ITEM_NAME)
        self.assertEqual(record[4:], bytes(12) + bytes((0x3F, 0, 0, 0, 120, 0)) + bytes(10))
        record = table[fixture.MEND * items.RECORD:][:items.RECORD]
        self.assertEqual(record[16:22], bytes((1, 0xFF, 0x27, 0, 0, 3)))

    def test_party(self):
        prg = fixture.build().prg
        self.assertEqual(party.characters(prg), fixture.characters())
        self.assertEqual(party.rules(prg), bytes((fixture.VARIATION,)) * 128 + struct.pack(
            "<2H7B", *fixture.FEATHER_TO, 2, 0, fixture.HERBS, 0, 0, 0, fixture.WALL)
            + struct.pack("<2H2B", *fights.DEFEAT, 0, fights.SONG) * 2)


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

    def test_melodies(self):
        def play(at, melodies):
            while (op := self.data[at]) != songs.END:
                at += 1
                if op == songs.INSTRUMENT:
                    at += 2
                elif op == songs.GOTO:
                    at = self.word(at)
                elif op == songs.UNLESS:
                    at = at + 3 if self.data[at] & melodies else self.word(at + 1)
                elif op >= songs.LENGTH:
                    length = self.length(op)[0]
                else:
                    yield op, length

        at = self.streams(1)[2]
        for melodies in (0, 0x05, 0x80, 0xFF):
            wanted = []
            for n in range(8):
                note = fixture.MELODY_NOTE // 2 + n
                wanted += [(note, 4)] if melodies >> n & 1 else [
                    (fixture.MISSING_NOTE // 2, 8), (songs.REST, 8)]
            self.assertEqual(list(play(at, melodies)), wanted)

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
        # A sample's imitation comes first, but leaves a frame for the noise.
        alone = songs.drum((0x10, 5, 0, 2))
        self.assertEqual(alone[0][1] >> 4, 15)
        self.assertEqual(alone[-1][1], songs.SILENT)
        both = songs.drum((0x00, 5, 0x38, 2))
        self.assertEqual(both, alone[:2] + fading[2:3] + alone[3:])


class CpuTest(unittest.TestCase):
    def run_code(self, code):
        code = bytes.fromhex(code)
        machine = cpu.CPU(lambda at: code[at - 0x8000])
        machine.call(0x8000)
        return machine

    def test_loop_and_indexing(self):
        # ldx #3; loop: txa; asl a; sta $10,x; dex; bne loop; ldy $12; sty $4000; rts
        machine = self.run_code("a203 8a 0a 9510 ca d0f9 a412 8c0040 60")
        self.assertEqual(machine.ram[0x10:0x14], bytes((0, 2, 4, 6)))
        self.assertEqual(machine.writes, [(0x4000, 4)])

    def test_carry_and_overflow(self):
        # sec; lda #$80; sbc #1; sta 0; lda #$FF; adc #1; sta 1; lda #$FF; adc #0; sta 2; rts
        machine = self.run_code("38 a980 e901 8500 a9ff 6901 8501 a9ff 6900 8502 60")
        self.assertEqual(machine.ram[:3], bytes((0x7F, 1, 0)))
        self.assertEqual(self.run_code("18 a97f 6901 60").overflow, 0x80)

    def test_calls_and_pointers(self):
        # jsr sub; lda #2; sta 5; lda #7; ldy #1; sta ($04),y; rts; sub: lda #0; sta 4; rts
        machine = self.run_code("200f80 a902 8505 a907 a001 9104 60 ea a900 8504 60")
        self.assertEqual(machine.ram[0x201], 7)

    def test_refuses_what_it_does_not_know(self):
        with self.assertRaises(ValueError):
            self.run_code("00")
        with self.assertRaises(ValueError):
            self.run_code("4c0080")  # for ever


class SoundsTest(unittest.TestCase):
    """The driver in fixture.py plays each effect for 6 frames, as loud as its number."""

    @classmethod
    def setUpClass(cls):
        cls.data = sounds.pack_sounds(sounds.Sounds(fixture.build()))

    def follow(self, at):
        return at + 1 + int.from_bytes(self.data[at:at + 2], "little") & 0xFFFF

    def effect(self, kind, number):
        """Returns {channel: the steps of each version}."""
        at, out = self.follow((kind << 5 | number) * 2), {}
        while self.data[at] != sounds.END:
            channel, count = self.data[at], self.data[at + 1] + 1
            out[channel] = versions = []
            for i in range(count):
                start = self.follow(at + 2 + i * 2)
                end = start
                while self.data[end]:
                    end += 4
                versions.append(list(struct.iter_unpack(sounds.STEP, self.data[start:end])))
            at += 2 + count * 2
        return out

    def test_pulse(self):
        frequency = songs.frequency(0x18E)
        self.assertEqual(self.effect(sounds.PULSE, 14), {0: [[
            (12, 14 << 4 | 8, frequency & 255, 0x80 | 3 << 3 | frequency >> 8)]]})

    def test_noise(self):
        [[(length, control, _, high)]] = self.effect(sounds.NOISE, 3)[3]
        self.assertEqual((length, control, high), (12, 0x38, 0))

    def test_both_pulses(self):
        self.assertEqual(sorted(self.effect(sounds.BOTH, 2)), [0, 1])

    def test_random_versions(self):
        versions = self.effect(sounds.TRIANGLE, 2)[2]
        self.assertEqual(len(versions), 32)
        self.assertEqual({sum(step[0] for step in v) for v in versions}, {12})
        self.assertGreater(len({v[0][2] for v in versions}), 4)

    def test_missing_effects(self):
        for kind, number in ((sounds.PULSE, 17), (sounds.NOISE, 0), (sounds.TRIANGLE, 5)):
            at = (kind << 5 | number) * 2
            self.assertEqual(self.data[at:at + 2], b"\0\0")

    def test_decay_and_length(self):
        chip = sounds.Chip()
        frames = [chip.frame([(0x4000, 0x00), (0x4002, 0xFE), (0x4003, 0x08)])]
        frames += [chip.frame([]) for _ in range(4)]
        volumes = [quarter[0][0] for frame in frames for quarter in frame]
        self.assertEqual(volumes[1:15], list(range(15, 1, -1)))
        chip = sounds.Chip()
        chip.frame([(0x4000, 0x1F), (0x4002, 0xFE), (0x4003, 0x28)])  # 4 half frames
        heard = [quarter[0][0] for _ in range(2) for quarter in chip.frame([])]
        self.assertEqual(heard, [15] * 4 + [0] * 4)

    def test_sweep(self):
        chip = sounds.Chip()
        chip.frame([(0x4000, 0xBF), (0x4001, 0x81), (0x4002, 0x00), (0x4003, 0x09)])
        periods = {q[0][1] for _ in range(4) for q in chip.frame([])}
        self.assertLessEqual({0x180, 0x240, 0x360}, periods)
        self.assertEqual(chip.frame([])[3][0][0], 0)  # too low to be heard

    def test_low_effects_are_raised(self):
        low = {0: [(15, 2000, 2)] * 8}
        offset = sounds._offset(low)
        self.assertEqual(2000 - offset, sounds._LOWEST)
        self.assertEqual(sounds._offset({0: [(15, 300, 2)] * 7 + [(15, 2000, 2)]}), 0)

    def test_fades_are_joined(self):
        fade = [level for level in range(15, 0, -1) for _ in range(4)]
        steps = sounds.steps(3, [(level, 5, 0) for level in fade])
        self.assertEqual(steps[-1], 0)
        self.assertLess(len(steps), 4 * 4)  # few restarts
        self.assertEqual(sum(steps[:-1:4]), 2 * 15)


class TitleTest(unittest.TestCase):
    def setUp(self):
        self.rom = fixture.build()

    def parts(self, picture):
        """(header, palettes, rows of tiles as pixel data, palette rows, all tiles)"""
        width, height, count, first = picture[:4]
        cells, tiles = picture[47:47 + width * height], picture[47 + 2 * width * height:]
        self.assertEqual(len(tiles), (count or 256) * 16)
        rows = [[tiles[c * 16:c * 16 + 16] for c in cells[y * width:(y + 1) * width]]
                for y in range(height)]
        attributes = picture[47 + width * height:47 + 2 * width * height]
        return picture[:7], picture[7:47], rows, attributes, tiles

    def tile(self, bank, tile):
        return gfx.nes_to_gb_tiles(self.rom.chr[bank * 0x400 + tile * 16:][:16])

    def test_title(self):
        header, palettes, rows, attributes, tiles = self.parts(title.pictures(self.rom)[2])
        self.assertEqual(header, bytes((20, 18, 128 + 7 * 16, 128, 5, 6, 0)))
        self.assertEqual(palettes[:32],
                         gfx.nes_palettes_to_gbc(bytes((0x0F, 0x21, 0x30, 0x16)) * 4))
        used = {(x, y): t for y, row in enumerate(rows) for x, t in enumerate(row) if any(t)}
        logo = [self.tile(0xD8, fixture.LOGO + i - 128) for i in (0, 1)]
        notice = self.tile(0xD9, fixture.NOTICE - 192)
        self.assertEqual(used, {(2, 3): logo[0], (3, 3): logo[1], (2, 4): logo[0], (1, 15): notice})
        self.assertEqual(set(attributes), {2})
        for frame in range(7):  # the globe
            for i in range(16):
                self.assertEqual(tiles[(128 + frame * 16 + i) * 16:][:16],
                                 self.tile(0x42, frame * 4 + (i >> 2 << 4 | i & 3)))

    def test_credits(self):
        first, second = map(self.parts, title.pictures(self.rom)[:2])
        self.assertEqual((first[0][6], second[0][6]), (fixture.TITLE_SONG, 0))
        # The line reaches the edge of the screen; what lies beyond is left out.
        for parts, used in ((first, range(1, 20)), (second, range(17))):
            row = parts[2][8 if parts is first else 7]
            self.assertEqual([x for x, tile in enumerate(row) if any(tile)], list(used))

    def test_town_map(self):
        header, _, rows, attributes, tiles = self.parts(title.pictures(self.rom)[3])
        self.assertEqual(header[:4], bytes((32, 29, 129, 128)))
        for y, x in ((0, 0), (5, 31), (28, 17)):
            number = ((y + 1) * 32 + x) % 7 + y + 1
            self.assertEqual(rows[y][x], self.tile(0x58, number))
        # Each byte of the source covers 4x4 tiles, and its first row is not shown.
        self.assertEqual(attributes[:4] + attributes[32:36], bytes((0, 0, 1, 1, 2, 2, 3, 3)))
        self.assertEqual(tiles[128 * 16:], self.tile(0x78, title.MARKER_TILE))

    def test_names(self):
        blob = title.names(self.rom)

        def line(at, length=16):
            return "".join(map(text.char, blob[at:at + length].rstrip(b"\0")))
        for i, question in enumerate(fixture.QUESTIONS):
            self.assertEqual((line(i * 32), line(i * 32 + 16)), question)
        self.assertEqual([line(at) for at in (160, 176, 192, 208)],
                         ["Not", "that.", "Best soup:", "Good?"])
        self.assertEqual([line(224 + i * 15, 15) for i in range(4)], list(fixture.LETTERS))
        reason, taboo, prologue = struct.unpack_from("<3H", blob, 224 + 60 + 64)
        self.assertEqual(blob[reason:taboo].count(1), 1)
        self.assertEqual(blob[taboo:prologue].split(b"\1"), [
            *(bytes(map(text.tile, name.ljust(7, "?"))) for name in fixture.TAKEN), b"\0"])
        self.assertEqual(blob[prologue:].count(2), 1)  # the scene changes once
        self.assertEqual(blob[-1], 0)

    def test_prologue_is_wrapped_again(self):
        first, second = title.prologue(self.rom.prg)
        self.assertEqual([line for line in first[0] if line],
                         ["Once there was a", "test, and it", "passed.", "It was short."])
        self.assertEqual(first[0][-2], "")  # a new paragraph
        self.assertEqual(second[0][-1], "The end of it.")  # a gap within a sentence


class BattleTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rom = fixture.build()
        cls.prg = cls.rom.prg

    def test_enemies_and_groups(self):
        blob = battle.enemies(self.prg)[fights.BLOB]
        self.assertEqual("".join(map(text.char, blob.name)), fights.BLOB_NAME)
        self.assertEqual((blob.hp, blob.offense, blob.defense, blob.speed), (8, 2, 5, 5))
        self.assertEqual((blob.shape, blob.palette, blob.raised, blob.overlay), (1, 1, 0, 0))
        self.assertEqual((blob.exp, blob.money, blob.item),
                         (fights.BLOB_EXPERIENCE, fights.BLOB_MONEY, 0))
        group = battle.groups(self.prg)[fights.BLOBS]
        self.assertEqual(group.members, (battle.Member(fights.BLOB, 1, False), None,
                                         battle.Member(fights.BLOB, 2, False),
                                         battle.Member(fights.BLOB, 3, True)))
        self.assertEqual((group.kind, group.formation, group.song), (0, 1, fights.SONG))
        self.assertEqual(battle.shape(self.prg, 1), (0, fights.SHAPE))

    def test_actions(self):
        starts = battle.action_starts(self.prg)
        self.assertEqual(list(battle.instructions(self.prg, starts[0x48]).values()), [
            (0x68, fights.RAN), (0x54, None), (0x11, None), (0, None)])
        self.assertEqual(battle.action_targets(self.prg)[:4], [0, battle.OPPONENT, 0, 0])

    def test_encounters(self):
        prg = fights.dangerous(self.rom).prg
        areas = battle.encounters(prg, bytes(64))
        self.assertEqual([i for i, area in enumerate(areas) if area.rate], [7])
        self.assertEqual(areas[7].battles, (fights.BLOBS, 0) * 8)
        self.assertEqual(battle.encounter_rates(prg), (0,) + (255,) * 8)

    def test_formulas(self):
        self.assertEqual(battle.attack_damage(100, 40), 80)
        self.assertEqual(battle.attack_damage(40, 100), 5)
        self.assertEqual(battle.attack_damage(1, 200), 1)
        self.assertEqual(battle.vary(self.prg, 100, 0), 110)  # by the fixture's 10 percent
        self.assertEqual(battle.vary(self.prg, 100, 1), 90)
        self.assertTrue(battle.dodges(100, 100, 26))
        self.assertFalse(battle.dodges(100, 100, 27))
        self.assertFalse(battle.is_critical(100, 100, 26))
        self.assertTrue(battle.is_critical(100, 100, 25))
        growth = battle.growth(self.prg)[1]
        self.assertEqual(battle.experience_needed(growth, 2), fights.NEXT_LEVEL)
        self.assertEqual(battle.stat_gain(fights.GROWTH[1], 0xFF), 4)
        self.assertEqual(battle.points_gain(100, 97, 0xF0), 5)  # slower near the goal
        self.assertEqual(battle.points_gain(100, 120, 0xF0), 1)

    def test_side_by_side(self):
        self.assertEqual(fight_assets.place([4]), ([8], [0], 0))
        columns, raised, scroll = fight_assets.place([4, 4, 5])
        ends = [x + width for x, width in zip(columns, (4, 4, 5))]
        self.assertTrue(all(a < b for a, b in zip(ends, columns[1:])))
        self.assertEqual((raised, scroll), ([0, 0, 0], 4))
        self.assertEqual(fight_assets.place([9, 9, 9]), ([0, 5, 11], [0, 2, 0], 0))

    def test_assets(self):
        data, texts = fight_assets.assets(self.rom)
        blob = data[fights.BLOB * 32:][:32]
        name = blob[24] | blob[25] << 8
        self.assertEqual("".join(map(text.char, data[name:name + 4])), fights.BLOB_NAME)
        group = data[battle.ENEMY_COUNT * 32 + fights.BLOBS * 16:][:16]
        self.assertEqual(group[:2] + group[3:5] + group[6:8] + group[9:11], bytes((
            fights.BLOB, 1, battle.NOBODY, 0, fights.BLOB, 2, fights.BLOB, 0x83)))
        self.assertLess(group[8], group[2])  # the original's order from left to right
        self.assertLess(group[2], group[11])
        self.assertEqual(group[12:15], bytes((0, 1, fights.SONG)))
        at = texts[fights.HURT * 2] | texts[fights.HURT * 2 + 1] << 8
        words = bytes((0x11, *map(text.tile, " loses "), 0x13, text.tile("."), 0))
        self.assertEqual(texts[at:at + len(words)], words)
        self.assertEqual(texts[texts[0] | texts[1] << 8], 0)  # an unused one

    def test_cues(self):
        data = fight_assets.assets(self.rom)[0]
        for cue, (kind, number) in fights.CUES.items():
            at = 8448 + 0x9EE9 - 0x97FB + cue * 4  # DATA_CUES in battle.h
            self.assertEqual(data[at:at + 4], bytes((kind, number, fights.CUE_WAIT, 0)))


class ShipTest(unittest.TestCase):
    def test_scene(self):
        rom = fixture.build()
        blob = ship.scene(rom)
        self.assertEqual(blob[2:8], gfx.nes_palettes_to_gbc((0x16, 0x30, 0x12)))
        tiles, blank = blob[40:42]
        self.assertEqual((tiles, blank), (5, 0))
        self.assertEqual(blob[42:44], bytes((fights.SHIP_ROWS, fights.RISEN)))
        self.assertEqual(blob[44:100].rstrip(b"\0") + b"\0",
                         fights.RISE + fights.SINK + fights.SHAKE + fights.RUSH)
        rows = [blob[100 + y * 40:][:40] for y in range(ship.GROUND_ROWS + fights.SHIP_ROWS)]
        self.assertEqual(len(blob), 100 + 40 * len(rows) + 16 * tiles)
        self.assertEqual(rows[1][:3], bytes(fights.STONE + (6 + 1 + x) % 5 for x in range(3)))
        self.assertEqual(rows[1][20:], b"\x08" * 20)
        self.assertEqual(rows[ship.GROUND_ROWS + 6][:20], bytes(range(6, 26)))
        # 24 tiles wide, but 20 pixels narrower on either side
        left, middle, right = (list(blob[-80:][rows[ship.GROUND_ROWS][x] * 16:][:16])
                               for x in (0, 9, 19))
        self.assertEqual(middle, [255] * 16)
        self.assertEqual((left[:2], right[:2]), ([0x0F, 0x00], [0xF0, 0x00]))
        self.assertEqual(set(rows[ship.GROUND_ROWS][20:]), {0})

    def test_a_ship_too_wide(self):
        rom = fixture.build()
        chr_ = bytearray(rom.chr)
        chr_[ship.NAMES + 0x400:ship.NAMES + 0x420] = bytes(range(32))
        with self.assertRaises(ValueError):
            ship.scene(dataclasses.replace(rom, chr=bytes(chr_)))


class EndingTest(unittest.TestCase):
    SIZES = dict(zip(range(14), (1, 2, 1, 4, 2, 7, 6, 5, 2, 2, 1, 4, 3, 2)))

    def setUp(self):
        self.rom = fixture.build()
        self.assets = ending.ending(self.rom)
        number, *at = struct.unpack_from(ending.HEADER, self.assets[0])
        self.parts = [self.assets[number][a:b] for a, b in zip(at, at[1:] + [None])]
        self.commands, script = [], self.parts[0]
        while script:
            size = self.SIZES[script[0]]
            self.commands.append(script[:size])
            script = script[size:]

    def arguments(self, code):
        return [command[1:] for command in self.commands if command[0] == code]

    def block(self, place, size):
        at = place[1] | place[2] << 8
        return self.assets[place[0]][at:at + size]

    def changed(self, before, after):
        """The ROM with a part of the script replaced."""
        self.assertEqual(finale.script().count(before), 1)
        prg = bytearray(self.rom.prg)
        at = ending.SCRIPT + finale.script().index(before)
        prg[at:at + len(before)] = after
        return dataclasses.replace(self.rom, prg=bytes(prg))

    def test_script(self):
        codes = [command[0] for command in self.commands]
        self.assertEqual(codes[-1], ending.DO_END)
        self.assertEqual(codes.count(ending.DO_HIDE), 3)
        self.assertEqual(self.arguments(ending.DO_SONG), [bytes([finale.SONG])])
        self.assertEqual(self.arguments(ending.DO_REPEAT), [bytes([5])])
        # The source needs longer to draw a picture than words.
        waits = [command[1] for command in self.commands if command[0] == ending.DO_WAIT]
        self.assertEqual(waits[:4], [20, 10 + ending.DRAWING, 60, 100])
        self.assertEqual(waits[4], ending.CLEARING + ending.DRAWING_WORDS)

    def test_pictures(self):
        pages = [self.block(place, 4 + 2 * 320) for place in self.arguments(ending.DO_PAGE)]
        self.assertEqual(pages[0][:4], bytes((0x20, 0x22, 0x24, 0x25)))
        cells, flags = pages[0][4:324], pages[0][324:]
        self.assertEqual((cells[:4], cells[20:24]), (finale.CELLS[:4], finale.CELLS[4:]))
        self.assertEqual(flags[:4], bytes((8, 8, 9, 9)))
        # The large figure is part of the picture, with colours of its own.
        x, y = finale.LARGE_AT
        inside = [cells[(y + i) * 20 + x:][:4] for i in range(3)]
        self.assertGreaterEqual(min(map(min, inside)), ending.FREE_TILE)
        self.assertEqual({f for i in range(3) for f in flags[(y + i) * 20 + x:][:4]}, {12})
        self.assertEqual(cells[y * 20 + x + 4], 0)
        colours = self.parts[2][4 * 8:5 * 8]
        self.assertEqual(colours[:4], gfx.nes_palettes_to_gbc((0x0F, 0x28, 0x0F, 0x0F))[:4])
        self.assertEqual(self.arguments(ending.DO_LOAD)[1][:3], bytes((1, ending.FREE_TILE, 12)))

        # Words are two columns and rows from where the source asks for them.
        cells = pages[1][4:324]
        at = (8 + 2 - ending.TOP) * 20 + 6 + 2 - ending.LEFT
        self.assertEqual(cells[at:at + 9], bytes(map(text.tile, "By nobody")))
        self.assertEqual(self.arguments(ending.DO_NAME), [bytes((1, 8))])

    def test_figures(self):
        places = self.arguments(ending.DO_PLACE)
        self.assertEqual([struct.unpack("<BhB", p[:4]) for p in places],
                         [(0, 32, 89), (0, 32, 89), (1, 88, 89), (2, -88, 128)])
        poses = [self.parts[1][i:i + 25] for i in range(0, len(self.parts[1]), 25)]
        self.assertEqual(poses[places[0][4]][:1], b"\2")  # 16x16 pixels
        moves = self.arguments(ending.DO_MOVE)
        self.assertEqual([m[2:] for m in moves], [b"\1\0", b"\2\0"])
        self.assertNotEqual(poses[moves[0][1]], poses[places[0][4]])

    def test_halves_with_other_colours(self):
        prg = bytearray(self.rom.prg)
        prg[world.SPRITES + finale.POSES - 0x8000 + 3] = 0x10  # one of the lower two
        made = ending.Compiler(dataclasses.replace(self.rom, prg=bytes(prg)))
        count, *sprites = struct.unpack("<B6I", made.poses[0])
        self.assertEqual(count, 3)
        sprites = sorted(struct.pack("<I", sprite)[:4] for sprite in sprites[:count])
        self.assertEqual(sorted((s[0], s[1], s[3] & 7) for s in sprites),
                         [(0, 8, 1), (0, 256 - 12, 0), (8, 0, 0)])  # each ends or starts there

    def test_texts(self):
        texts, page = self.parts[3], self.arguments(ending.DO_TEXT)[0]
        self.assertEqual(page, bytes((2, 0, 0)))
        parts = texts.split(b"\0")
        lines = [line for part in parts[:2] for line in part[1:].split(b"\1")]
        self.assertEqual(lines[0], bytes(map(text.tile, "Here is ")) + b"\2")
        self.assertLessEqual(max(map(len, lines)), 20)
        shown = [part[0] * 2 for part in parts[:2]]
        self.assertAlmostEqual(sum(shown), 160, delta=4)
        self.assertGreater(min(shown), 60)
        self.assertEqual(parts[2][0] * 2, ending.LAST_TEXT)

    def test_what_it_cannot_do(self):
        loop = bytes((ending.REPEAT, 5))
        for before, after in (
                (loop, bytes((0x60, 0))), (loop, bytes((ending.JUMP, 5))),
                (bytes((ending.WAIT, 20, ending.AGAIN)), bytes((ending.REMOVE, 0, ending.AGAIN))),
                (struct.pack("<BH", ending.TEXT, finale.LAST_TEXT),
                 struct.pack("<BH", ending.TEXT, finale.LONG))):
            with self.subTest(before), self.assertRaises(ValueError):
                ending.ending(self.changed(before, after))


class BackgroundTest(unittest.TestCase):
    def test_motion_has_no_seam(self):
        for number in range(len(backgrounds.BACKGROUNDS)):
            pictures = [backgrounds.picture(number, i) for i in range(backgrounds.FRAMES + 1)]
            self.assertEqual(pictures[0], pictures[-1])
            self.assertEqual(len({str(p) for p in pictures[:-1]}), backgrounds.FRAMES, number)
            self.assertIn(1, sum(pictures[0], []))

    def test_tiles(self):
        rows = [[0] * 16 for _ in range(32)]
        rows[8][9] = rows[8][15] = 1
        data = backgrounds.tiles(rows)
        self.assertEqual(len(data), backgrounds.FRAME_SIZE)
        self.assertEqual({i: b for i, b in enumerate(data) if b}, {48: 0x41})

    def test_edges(self):
        # One solid tile with a hole, amid empty ones; the right column is solid too.
        solid = bytes((255, 255, 255, 0xE7, 0xE7, 255, 255, 255))
        chr_bank = bytes(16) + solid + bytes(8) + bytes(16 * 3)
        found = backgrounds.edges(chr_bank, [bytes((0, 2, 0)), bytes((3, 1, 4)), bytes(3)])
        self.assertNotIn(1, found)  # the hole isn't outside
        self.assertEqual(found[2].mask, (255,) * 7 + (0,))  # the outline
        self.assertEqual(found[3].mask, (0xFE,) * 8)
        self.assertEqual(found[0].mask, (0,) + (255,) * 6 + (0x7E,))  # what all three have
        self.assertEqual(found[4].colours, frozenset())

    def test_table(self):
        rom = fixture.build()
        table, *frames = backgrounds.assets(rom)
        for blob in frames:  # the engine expects them at the start of a bank
            self.assertEqual(len(blob), pack.BANK)
        members = [m for m in battle.groups(rom.prg)[fights.BLOBS].members if m]
        own = {battle.enemies(rom.prg)[m.enemy].palette for m in members}
        extra = [b for b in table[fights.BLOBS * backgrounds.GROUP_SIZE + 3:][:5] if b]
        places = [b >> 4 for b in extra]
        self.assertEqual(len(set(places)), len(places))
        self.assertFalse(set(places) & (own | {backgrounds.PATTERN_PALETTE,
                                               backgrounds.DIALOGUE_PALETTE}))
        for b in extra:
            self.assertIn(b >> 2 & 3, own)
            self.assertIn(b & 3, (1, 2, 3))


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

    def test_refuses_more_than_four_megabytes(self):
        engine, room = bytes(pack.PACK_BANK * pack.BANK), 256 - pack.PACK_BANK
        self.assertEqual(len(pack.link(engine, bytes(room * pack.BANK))), 4 << 20)
        with self.assertRaises(ValueError):
            pack.link(engine, bytes((room + 1) * pack.BANK))


if __name__ == "__main__":
    unittest.main()
