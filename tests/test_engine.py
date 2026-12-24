"""Runs the built ROM in PyBoy. Needs GBDK-2020 (GBDK_HOME) and pyboy.

Set EARTHLING_ROM to your own dump to walk the real world as well.
"""
import dataclasses
import functools
import os
import random
import struct
import tempfile
import unittest
from pathlib import Path

from earthling import __main__ as cli
from earthling import (backgrounds, battle, convert, ending, gfx, ines, pack, party, text,
                       world)
from tests import fights, finale, fixture

try:
    from pyboy import PyBoy
    LCC = cli.find_lcc(None)
except (ImportError, RuntimeError) as error:
    raise unittest.SkipTest(str(error))

STEPS = {"up": (0, -1), "right": (1, 0), "down": (0, 1), "left": (-1, 0)}
# Two keys at once. For each: the collision bits that stop it in the target, in the cell
# beside the player, in the one above or below, and in the player's own.
DIAGONALS = {"up right": (0x14, 8, 2, 1), "down right": (0x18, 4, 1, 2),
             "down left": (0x11, 2, 8, 4), "up left": (0x12, 1, 4, 8)}


MIDDLE = (80, 64)  # where the player's sprites are on screen


def beside(x, y):
    """Screen position of someone this many metatiles from the player."""
    return MIDDLE[0] + x * 16, MIDDLE[1] + y * 16


class Span:
    def __init__(self, low, high):
        self.low, self.high = low, high

    def __contains__(self, value):
        return self.low <= value <= self.high


class Model:
    """Independent reading of the converted data, straight from the assets."""

    def __init__(self, rom):
        self.a = {(k, i): blob for k, i, blob in convert.assets(rom)}
        self.doors = world.World(rom).doors()
        self.story = bytearray(self.a[pack.RULES, 0][135:139])
        self.x, self.y = world.World(rom).start()
        self.sector = self.sector_at(self.x, self.y)

    def sector_at(self, x, y):
        region = self.a.get((pack.REGION, y >> 7)) if 0 <= x < 1024 else None
        at = 0x2000 + (y >> 4 & 7) * 256 + (x >> 4) * 4
        return region and region[at:at + 4]

    def cell(self, x, y):
        area = self.sector[0]
        block = self.a[pack.AREA, 0][area * 33 + 32]
        sector = self.sector_at(x, y)
        if sector and sector[0] == area:
            block = self.a[pack.REGION, y >> 7][(y >> 2 & 31) * 256 + (x >> 2)]
        if block & 0x80:
            block = self.story[block & 3]
        half = block >> 6
        tileset = self.a[pack.TILESET, self.sector[2 + half]]
        at = (block & 63) * 16 + (y & 3) * 4 + (x & 3)
        ident, palette = tileset[at], tileset[0x400 + at]
        half ^= ident >> 7
        tileset = self.a[pack.TILESET, self.sector[2 + half]]
        ident &= 127
        tiles = [t + 64 * half for t in tileset[0x800 + ident * 4:][:4]]
        return tiles, palette, tileset[0xA00 + ident]

    def step(self, key):
        """Returns True when a door was taken."""
        x, y = (at + sum(STEPS[part][i] for part in key.split())
                for i, at in enumerate((self.x, self.y)))
        if key in DIAGONALS:
            cells = (x, y), (x, self.y), (self.x, y), (self.x, self.y)
            if any(self.cell(*at)[2] & bits for at, bits in zip(cells, DIAGONALS[key])):
                return False
        for door in self.doors[self.sector[1]]:
            if door[:2] == (x, y):
                if door[6] is not None and (
                        key in DIAGONALS or door[6] != list(STEPS).index(key)):
                    return False
                self.x, self.y = door[2:4]
                self.sector = self.sector_at(self.x, self.y)
                return True
        t, h = self.cell(x, y)[2], self.cell(self.x, self.y)[2]
        if key in DIAGONALS:
            stop = False
        elif key == "up":
            stop = t & 0x16 or h & 9
        elif key == "down":
            stop = t & 0x19 or h & 6
        else:
            near, far = (0x1C, 3) if key == "right" else (0x13, 12)
            stop = t & 0x30 == 0x10 or t & 0x20 and t & near or h & 0x20 and h & far
        if not stop:
            self.x, self.y = x, y
            new = self.sector_at(x, y)
            if new and new[0] == self.sector[0]:
                self.sector = new
        return False


@functools.cache
def engine():
    with tempfile.TemporaryDirectory() as folder:
        return cli.compile_engine(LCC, Path(folder))


class Machine:
    def __init__(self, rom, folder, actors=False, start=None, sound=False, bag=None,
                 title=False, soft=False, psi=0x80):
        path = Path(folder) / "test.gbc"
        assets = {a[:2]: a[2] for a in convert.assets(rom, soft) if actors or a[0] != pack.ACTORS}
        if not title:  # then the engine starts in the world
            del assets[pack.PICTURE, 2]
        if start:
            assets[pack.START, 0] = struct.pack("<2H", *start) + assets[pack.START, 0][4:]
        if bag or psi != 0x80:
            assets[pack.CHARACTERS, 0] = (
                fixture.character(bag or (), psi=psi) + assets[pack.CHARACTERS, 0][64:])
        path.write_bytes(pack.link(engine(), pack.build((*a, b) for a, b in assets.items())))
        self.path, self.sound = str(path), sound
        self.model = Model(rom)
        if start:
            self.model.x, self.model.y = start
            self.model.sector = self.model.sector_at(*start)
        self.switch_on()

    def switch_on(self, before=None):
        self.gb = PyBoy(self.path, window="null", cgb=True,
                        sound_emulated=self.sound)
        self.gb.set_emulation_speed(0)
        if before:  # runs between the console's own program and the game
            self.gb.hook_register(0, 0x100, before, self.gb)
        self.gb.tick(150, False)

    def press(self, key):
        for part in key.split():
            self.gb.button_press(part)
        self.gb.tick(4, False)
        for part in key.split():
            self.gb.button_release(part)
        took_door = self.model.step(key)
        self.gb.tick(90 if took_door else 30, False)
        return took_door

    def check(self, test):
        """Everything on screen must match the model at the model's position."""
        gb, m = self.gb, self.model
        where = (m.x, m.y)
        test.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]),
                         ((m.x * 16 - 80) & 255, (m.y * 16 - 72) & 255), where)
        for y in range(m.y - 5, m.y + 5):
            for x in range(m.x - 5, m.x + 5):
                tiles, palette, _ = m.cell(x, y)
                at = 0x9800 + (y & 15) * 64 + (x & 15) * 2
                spots = (at, at + 1, at + 32, at + 33)
                test.assertEqual([gb.memory[0, a] for a in spots], tiles, (where, x, y))
                test.assertEqual([gb.memory[1, a] for a in spots], [8 | palette] * 4,
                                 (where, x, y))
        for half in (0, 1):
            bank = m.sector[2 + half]
            page = m.a[pack.CHR, bank >> 2][(bank & 3) * 0x400:][:0x400]
            at = 0x9000 + half * 0x400
            test.assertEqual(bytes(gb.memory[1, at:at + 0x400]), page, where)


class EngineTest(unittest.TestCase):
    def start(self, rom, **options):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        machine = Machine(rom, folder.name, **options)
        self.addCleanup(lambda: machine.gb.stop(save=False))
        return machine

    def test_synthetic_world(self):
        machine = self.start(fixture.build())
        machine.check(self)
        for key in ("down", "down", "down", "down", "right", "right", "up"):
            machine.press(key)
            machine.check(self)
        machine = self.start(fixture.build())
        self.assertEqual([machine.press("right") for _ in range(3)], [False, False, True])
        self.assertEqual((machine.model.x, machine.model.y), fixture.DOOR[2:])
        machine.check(self)
        machine.gb.button("select", 5)  # to the town map and back
        machine.gb.tick(60, False)
        machine.gb.button("b", 5)
        machine.gb.tick(90, False)
        machine.check(self)

    def test_far_east(self):
        """Columns from 512 on, just below a row of sectors that belong to another area."""
        machine = self.start(fixture.build(), start=(700, 130))
        machine.check(self)
        for key in ("right", "down", "left", "left"):
            machine.press(key)
            machine.check(self)

    def test_story(self):
        x, y = fixture.KEEPER
        bag = [fixture.CRUMBS] + [0] * 7 + [fixture.CLUB]  # wears it
        machine = self.start(fixture.build(), actors=True, start=(x, y + 1), bag=bag)
        gb = machine.gb
        machine.check(self)
        self.answer(gb, "right", "up")
        self.assertAt(gb, (x, y + 1))
        self.assertEqual(self.answer(gb, "a")[0], "I count 40.")  # the club's price
        self.answer(gb, "a")
        machine.model.x, machine.model.y = fixture.WARP_TO
        machine.model.story[3] = fixture.OPEN
        machine.check(self)
        self.answer(gb, "start", "a")
        self.assertEqual(self.rows(gb, 1, 3), [text.char(0xFF) + "Crumbs", " Club", ""])
        self.answer(gb, "b", "b", *["left"] * 4)
        self.assertAt(gb, (fixture.WARP_TO[0] - 4, fixture.WARP_TO[1]))
        self.answer(gb, "up")
        self.assertAt(gb, (fixture.WARP_TO[0] - 4, fixture.WARP_TO[1] - 1))  # in the block
        self.answer(gb, "start", "a", "a", "a", "a")
        gb.tick(120, False)
        self.assertAt(gb, fixture.WARP_TO)

    def test_door_sides(self):
        x, y = fixture.DOOR[:2]
        for any_side in (False, True):
            rom = fixture.build()
            if any_side:
                prg = bytearray(rom.prg)
                prg[0x20120] += world.ANY_SIDE - 1  # the type of the only door
                rom = dataclasses.replace(rom, prg=bytes(prg))
            machine = self.start(rom, start=(x, y + 1))
            self.assertEqual(machine.press("up"), any_side)
            machine.check(self)
            self.answer(machine.gb, "up")
            self.assertAt(machine.gb, (machine.model.x, machine.model.y - any_side))

    def test_diagonals(self):
        """Two keys walk at an angle, stop at corners, and open no doors but those for all
        sides. Opposite keys cancel each other, and whatever is held with them."""
        rom = fixture.build()
        machine = self.start(rom)
        chooser, places = random.Random(1), set()
        for _ in range(120):
            machine.press(chooser.choice([*DIAGONALS, *DIAGONALS, *STEPS]))
            machine.check(self)
            places.add((machine.model.x, machine.model.y))
        self.assertGreater(len(places), 15)
        for keys in ("up down", "left right", "up left right", "down up right left"):
            where = machine.gb.memory[0xFF43], machine.gb.memory[0xFF42]
            for key in keys.split():
                machine.gb.button_press(key)
            machine.gb.tick(40, False)
            for key in keys.split():
                machine.gb.button_release(key)
            machine.gb.tick(20, False)
            self.assertEqual((machine.gb.memory[0xFF43], machine.gb.memory[0xFF42]), where)
        x, y = fixture.DOOR[:2]
        for any_side in (False, True):
            if any_side:
                prg = bytearray(rom.prg)
                prg[0x20120] += world.ANY_SIDE - 1  # the type of the only door
                rom = dataclasses.replace(rom, prg=bytes(prg))
            machine = self.start(rom, start=(x - 1, y + 1))
            self.assertEqual(machine.press("up right"), any_side)
            machine.check(self)

    def test_party_and_triggers_at_an_angle(self):
        x, y = fixture.TRIGGER  # inside a wall: only straight steps reach it
        machine = self.start(fixture.build(), actors=True, start=(x - 1, y - 1))
        machine.press("down right")
        machine.gb.tick(90, False)
        self.assertFalse(machine.gb.memory[0xFF40] & 0x20)
        x, y = fixture.JOINER
        machine = self.start(fixture.build(), actors=True, start=(x + 1, y))
        self.answer(machine.gb, "left", "a", "a")  # somebody joins, behind the player
        machine.press("down right")
        self.assertAt(machine.gb, (x + 2, y + 1))
        self.assertIn(beside(-1, -1), self.sprites(machine.gb))
        self.assertIn(beside(0, -1), self.sprites(machine.gb))

    def test_way_back(self):
        x, y, *inside = fixture.DOOR
        rom = fixture.build()
        prg = bytearray(rom.prg)
        prg[0x20126] = 3 << 1  # the door turns the player to the left
        for keys in ("right",), ("b", "right"):  # walking and running
            gb = self.start(dataclasses.replace(rom, prg=bytes(prg)), start=(x - 1, y)).gb
            for key in keys:
                gb.button_press(key)
            gb.tick(150, False)
            self.assertAt(gb, inside)
            for key in keys:
                gb.button_release(key)
            gb.tick(4, False)
            self.answer(gb, "right")
            self.assertAt(gb, (inside[0] + 1, inside[1]))

    def test_black_while_loading(self):
        gb = self.start(fixture.build(), start=(fixture.DOOR[0] - 1, fixture.DOOR[1])).gb
        gb.button("right", 4)
        frames = []
        for _ in range(90):
            gb.tick()
            low, high = zip(*gb.screen.image.convert("RGB").getextrema())
            frames.append("white" if min(low) > 240 else "black" if max(high) < 8 else "")
        self.assertNotIn("white", frames)
        self.assertIn(frames.count("black"), range(1, 20))
        self.assertEqual(frames[-1], "")

    def sprites(self, gb):
        """Screen positions of all 16x16 figures, the player's included."""
        oam = [tuple(gb.memory[0xFE00 + i * 4 + j] for j in range(4)) for i in range(40)]
        shown = [s for s in oam if s[0]]
        return [(s[1] - 8, s[0] - 16) for s in shown[::4]]

    def test_actors(self):
        machine = self.start(fixture.build(), actors=True)
        gb = machine.gb
        middle = MIDDLE
        self.assertIn((middle[0] - 32, middle[1]), self.sprites(gb))  # the statue
        tiles = bytes(gb.memory[1, 0x8000:0x8800])
        chr_ = gfx.nes_to_gb_tiles(fixture.build().chr)
        self.assertEqual(tiles, chr_[fixture.LIST_CHR * 0x400:][:0x800])
        for _ in range(3):  # one free step, then the statue blocks
            gb.button("left", 4)
            gb.tick(40, False)
        self.assertEqual(gb.memory[0xFF43], (99 * 16 - 80) & 255)
        self.assertIn((middle[0] - 16, middle[1]), self.sprites(gb))

        seen = set()
        for _ in range(400):
            gb.tick(8, False)
            figures = self.sprites(gb)
            self.assertEqual(len(figures), len(set(figures)))  # never on the player
            seen.update(figures)
        self.assertGreater(len(seen), 20)  # the wanderer gets around...
        for x, y in seen:  # ...but not through the fence
            self.assertIn((x - 80) / 16 + 99, Span(96, 103))
            self.assertIn((y - 64) / 16 + 200, Span(196, 203))

    def keys(self, gb, *keys):
        for key in keys:
            gb.button(key, 4)
            gb.tick(120, False)

    def answer(self, gb, *keys):
        """Presses keys in turn, then returns the window's text or None."""
        self.keys(gb, *keys)
        return self.window(gb) if gb.memory[0xFF40] & 0x20 else None

    def test_scripts(self):
        gb = self.start(fixture.build(), actors=True).gb
        shut = self.tiles(gb)
        self.assertEqual(self.answer(gb, "a"), ["A box!", "", "", ""])
        self.assertNotEqual(self.tiles(gb), shut)
        self.assertEqual(self.answer(gb, "a"), ["A box!", "It has", "Rope.", ""])
        self.assertEqual(self.answer(gb, "a"), ["A box!", "It has", "Rope.", "Taken."])
        self.assertIsNone(self.answer(gb, "a"))
        self.assertEqual(self.answer(gb, "a"), ["Nothing left.", "", "", ""])
        self.assertIsNone(self.answer(gb, "a"))

        self.assertIsNone(self.answer(gb, "left"))  # next to the statue
        ghost = beside(0, 1)
        page = self.answer(gb, "a")
        self.assertEqual(page[0], "Hi Name!")
        self.assertEqual(page[1][1:], "Yes      No")
        for keys in (("right", "a"), ("b",)):  # B means no
            self.assertEqual(self.answer(gb, *keys)[2], "Oh well.")
            self.assertIsNone(self.answer(gb, "a"))
            self.answer(gb, "a")
        self.assertNotIn(ghost, self.sprites(gb))
        self.assertEqual(self.answer(gb, "a")[2], "I count 250.")
        self.assertIsNone(self.answer(gb, "a"))
        self.assertIn(ghost, self.sprites(gb))

    def test_shop_and_saving(self):
        x, y = fixture.SHOP
        machine = self.start(fixture.build(), actors=True, start=(x, y + 1))
        gb = machine.gb
        cursor = text.char(0xFF)
        self.answer(gb, "up")
        self.assertEqual(self.answer(gb, "a"), [
            cursor + "Rope" + " " * 10 + "120", " Kite" + " " * 11 + "90", "", ""])
        self.assertEqual(self.border(gb), "$200")
        self.assertEqual(self.border(gb, 6), "")  # shown once
        self.assertEqual(self.answer(gb, "down", "a"), ["I count 90.", "", "", ""])
        self.assertIsNone(self.answer(gb, "a"))

        gb.stop(save=True)  # writes the cartridge's memory to a file
        machine.switch_on()
        gb = machine.gb
        self.assertFalse(gb.memory[0xFF40] & 2)  # a menu, not the world
        self.answer(gb, "a")
        self.assertEqual(gb.memory[0xFF43], (x * 16 - 80) & 255)
        self.assertEqual(gb.memory[0xFF42], ((y + 1) * 16 - 72) & 255)
        self.answer(gb, "a")
        self.assertEqual(self.border(gb), "$310")  # 200 - 90 + 200
        self.assertEqual(self.answer(gb, "b")[0], "Oh well.")

        gb.stop(save=True)
        machine.switch_on()
        self.answer(machine.gb, "down", "down", "a")  # new game in the second slot
        self.assertEqual(machine.gb.memory[0xFF42], ((y + 1) * 16 - 72) & 255)
        self.answer(machine.gb, "up", "a")
        self.assertEqual(self.border(machine.gb), "$200")

    def test_bank_and_storage(self):
        x, y = fixture.TELLER
        gb = self.start(fixture.build(), actors=True, start=(x, y + 1)).gb
        cursor = text.char(0xFF)
        self.answer(gb, "up")
        self.assertEqual(self.answer(gb, "a")[1], " $0000")
        self.assertEqual(self.border(gb), "$200")
        amount = self.answer(gb, "right", "up", "right", *["up"] * 5)
        self.assertEqual(amount[1], " $0150")
        self.assertEqual(self.answer(gb, "a")[1], " $0000")  # deposited
        self.assertEqual(self.border(gb), "$50")
        self.assertEqual(self.answer(gb, "right", "up", "right", "down", "down")[1], " $0180")
        self.answer(gb, "down", "down", "down", "down", "down", "down")
        self.assertEqual(self.answer(gb, "a"), [cursor + "Name", "", "", ""])
        self.assertEqual(self.border(gb), "$170")
        self.assertEqual("".join(map(text.char, gb.memory[0, 0x9CE1:0x9CF3])).rstrip(),
                         "I count 120.")  # still readable below the menu
        self.assertEqual(self.answer(gb, "a"), [cursor + "Kite", "", "", ""])  # storage
        self.assertEqual(self.answer(gb, "a"), [cursor + "Kite", "", "", ""])  # bag
        self.assertEqual(self.answer(gb, "a"), ["I count 120.", "I count 90.", "", ""])
        self.assertIsNone(self.answer(gb, "a"))

        self.answer(gb, "a", "a")  # deposit nothing
        self.assertEqual(self.answer(gb, "right", "down")[1], " $0900")
        self.assertEqual(self.answer(gb, "a")[0], "Oh well.")  # only 30 left
        self.assertEqual(self.border(gb), "$370")
        self.assertIsNone(self.answer(gb, "a"))
        self.answer(gb, "a")
        self.assertEqual(self.answer(gb, "b")[0], "Oh well.")

    def test_command_menu(self):
        x, y = fixture.STATUE
        gb = self.start(fixture.build(), actors=True, start=(x + 1, y), bag=(
            fixture.SOUP, fixture.STICK, fixture.CLUB, fixture.WHISTLE, fixture.FEATHER)).gb
        cursor = text.char(0xFF)
        self.answer(gb, "left")
        self.answer(gb, "start")
        self.assertEqual(self.rows(gb, 1, 6), [
            cursor + "Goods", " PSI", " State", " Check", " Setup", " Quick save"])
        self.assertEqual(self.rows(gb, 9, 1), [" Name      15   5"])
        self.answer(gb, "a")
        self.assertEqual(self.rows(gb, 1, 8), [
            cursor + "Soup", " Stick", " Club", " Whistle", " Feather", "", "", ""])
        self.answer(gb, "a")
        self.assertEqual(self.rows(gb, 1, 8), [
            " Soup", "", cursor + "Use", " Eat", " Give", " Drop", " Look", ""])
        self.assertEqual(self.answer(gb, "a")[0], "Tasty.")
        healed = self.answer(gb, "a")
        self.assertEqual(healed[1], "Health is")
        self.assertIn(healed[2], ("up 18.", "up 21."))  # 20, varied by 10%
        self.assertIsNone(self.answer(gb, "a"))

        # The soup is gone, so the stick is first.
        self.assertEqual(self.answer(gb, "start", "a", "a", "a"), ["Wears Stick.", "", "", ""])
        self.answer(gb, "a")
        self.answer(gb, "start", "a")
        self.assertEqual(self.rows(gb, 1, 3), [cursor + "Club", " Whistle", " Feather"])
        self.assertEqual(self.answer(gb, "a", "a")[0], "Wears Club.")
        self.answer(gb, "a")
        self.answer(gb, "start", "a")  # the stick is back
        self.assertEqual(self.rows(gb, 1, 4), [cursor + "Stick", " Whistle", " Feather", ""])
        self.assertEqual(self.answer(gb, "a", "down", "down", "down", "down",
                                     "a")[0], "A stick.")
        self.answer(gb, "a")

        self.answer(gb, "start", "down", "down", "a")
        page = self.rows(gb, 1, 16)
        self.assertEqual(page[0], "Name     Level  1")
        self.assertRegex(page[1], r"^HP +(33|36)/ 40$")
        self.assertEqual(page[3].split(), ["Offense", "20"])  # 11 + 9
        self.assertEqual(page[12], "Equip Club")
        self.answer(gb, "a")
        self.assertEqual(self.rows(gb, 1, 3), ["PSI", " Mend", ""])
        self.answer(gb, "b", "up", "a")
        self.assertEqual(self.rows(gb, 1, 2), [cursor + "Mend" + " " * 11 + "3", ""])
        self.assertEqual(self.answer(gb, "a")[0], "Trying.")
        self.assertRegex(self.answer(gb, "a")[2], r"^up [47]\.$")  # as much as is missing
        self.assertIsNone(self.answer(gb, "a"))

        self.assertEqual(self.answer(gb, "start", "a", "down", "a", "down", "down", "down",
                                     "a")[0], "Keep it.")
        self.answer(gb, "a")
        # The statue answers the whistle; nothing else does.
        self.assertEqual(self.answer(gb, "start", "a", "down", "a", "a")[0], "Hi Name!")
        self.answer(gb, "a")
        self.answer(gb, "up")
        self.assertEqual(self.answer(gb, "start", "a", "down", "a", "a")[0], "Nothing.")
        self.answer(gb, "a")
        self.assertEqual(self.answer(gb, "start", "a", "down", "down", "a", "a")[:2],
                         ["Name waves", "Feather."])
        self.answer(gb, "a")
        x, y = fixture.FEATHER_TO
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]),
                         ((x * 16 - 80) & 255, (y * 16 - 72) & 255))

    def test_checking(self):
        x, y = fixture.STATUE
        gb = self.start(fixture.build(), actors=True, start=(x + 1, y)).gb
        self.answer(gb, "left")
        self.assertEqual(self.answer(gb, "a")[0], "Hi Name!")  # it answers, so no check
        self.assertIsNone(self.answer(gb, "b", "a"))
        menu = "start", "down", "down", "down", "a"
        self.assertEqual(self.answer(gb, *menu)[0], "Oh well.")
        self.answer(gb, "a")
        self.answer(gb, "up")
        self.assertEqual(self.answer(gb, *menu)[0], "All is well.")

    def setup_page(self, gb):
        rows = self.rows(gb, 1, 16)
        self.assertEqual((rows[0], rows[3], rows[6], rows[9], rows[12]),
                         ("Setup", "B button", "SELECT button", "Message speed",
                          "Battle background"))
        return [rows[i].replace(text.char(0xFF), ">").replace(text.char(0x94), "o")
                .replace(text.char(0x95), "*") for i in (4, 7, 10, 13)]

    def test_setup(self):
        gb = self.start(fixture.build(), actors=True).gb
        self.keys(gb, "start", "up", "down", "down", "down", "down", "a")
        self.assertEqual(self.setup_page(gb), [
            " oState oMap >*Run", " oState *Map  oRun", " o1 o2 *3 o4 o5",
            " *Off oStill oMove"])
        self.keys(gb, "left", "left", "left", "a", "down", "a", "right", "right", "right", "a",
                  "down", "right", "a", "down", "a", "right", "up", "right", "right", "a")
        self.assertEqual(self.setup_page(gb), [
            " *State oMap  oRun", " oState oMap  *Run", " o1 o2 o3 o4>*5",
            " oOff oStill *Move"])
        self.assertIsNone(self.answer(gb, "b", "b"))
        self.keys(gb, "b")
        self.assertEqual(self.rows(gb, 1, 2), ["Name     Level  1", "HP         15/ 40"])
        self.assertIsNone(self.answer(gb, "b"))

    def test_message_speed(self):
        def frames(presses, held=None):
            """How long the first message of a battle stays."""
            gb = self.start(fights.with_statue(fixture.build(), fights.BLOBS), actors=True).gb
            self.keys(gb, "start", *["down"] * 4, "a", "down", "down", *presses, "a", "b",
                      "b", "left")
            if held:
                gb.button_press(held)
            gb.button("a", 4)
            count = 0
            for _ in range(900):
                gb.tick(1, False)
                shown = "\n".join(self.rows(gb, 0, 9)) if gb.memory[0xFF40] & 0x20 else ""
                count += "Blob A is here." in shown and "Blob B" not in shown
            return count
        slow = frames(("right", "right"))
        self.assertAlmostEqual(slow - frames(("left", "left")), 64, delta=4)
        # B is for running here, so it may still be held. It prints faster, but skips nothing.
        self.assertGreater(frames(("right", "right"), held="b"), 64)

    def test_running(self):
        """B makes steps twice as fast, and what comes into view is drawn in time."""
        def pixels(gb):
            return gb.screen.ndarray[:, :, :3].copy()

        def walk(machine, *keys):
            """Holds the keys for four steps. Returns when each ends, and the pictures."""
            gb, ends, pictures = machine.gb, [], []
            for key in keys:
                gb.button_press(key)
            before = gb.memory[0xFF43], gb.memory[0xFF42]
            for frame in range(80):
                gb.tick(1, True)
                at = gb.memory[0xFF43], gb.memory[0xFF42]
                if at != before and not at[0] & 15 and not at[1] + 8 & 15:
                    ends.append(frame)
                pictures.append((before, pixels(gb)))  # drawn before the scroll moved on
                before = at
                if len(ends) == 3 and frame == ends[2] + 4:  # during the last step
                    for key in keys:
                        gb.button_release(key)
            gb.tick(30, False)
            return ends, pictures

        for key in ("up", "left", "up left"):
            seen = []
            for keys, frames in (key.split(), 16), ([*key.split(), "b"], 8):
                # Straight on among walls; at an angle there is more room by the track.
                machine = self.start(fixture.build(), start=(290, 307) if " " in key else None)
                ends, pictures = walk(machine, *keys)
                lengths = [b - a for a, b in zip(ends, ends[1:])]
                self.assertEqual(lengths, [frames] * 3)
                for _ in ends:
                    machine.model.step(key)
                machine.check(self)
                seen.append(dict(pictures))
            for at, picture in seen[1].items():
                picture[56:88, 64:96] = seen[0][at][56:88, 64:96]  # the player's legs
                self.assertTrue((picture == seen[0][at]).all(), at)

    def test_running_into_texts(self):
        """B may stay held: A alone goes on in texts, menus and battles."""
        rom = fights.with_statue(fixture.build(), fights.BLOBS)
        gb = self.start(rom, actors=True).gb
        gb.button_press("b")
        self.assertEqual(self.answer(gb, "a", "a", "a"), ["A box!", "It has", "Rope.", "Taken."])
        self.assertIsNone(self.answer(gb, "a"))
        self.assertEqual(self.answer(gb, "start", "down", "down", "down", "a"),
                         ["Nothing left.", "", "", ""])
        self.assertIsNone(self.answer(gb, "a", "left"))
        for _ in range(40):
            gb.button("a", 4)
            gb.tick(40, False)
            if any(line.startswith("I count") for line in self.rows(gb, 0, 9)):
                break
        else:
            self.fail("the battle hangs")
        self.assertIsNone(self.answer(gb, "a"))

    def keyboard(self, gb, word, rows=len(fixture.LETTERS)):
        """Types a word, starting with the cursor on the first letter, and goes back there."""
        def go(way, back, count):
            for _ in range(abs(count)):
                gb.button(way if count > 0 else back, 2)
                gb.tick(5, False)
        x = y = 0
        for letter in word:
            row = next(i for i, r in enumerate(fixture.LETTERS[:rows]) if letter in r)
            go("down", "up", row - y)
            go("right", "left", fixture.LETTERS[row].index(letter) - x)
            x, y = fixture.LETTERS[row].index(letter), row
            gb.button("a", 2)
            gb.tick(5, False)
        go("up", "down", y)
        go("left", "right", x)

    def whole_row(self, gb, y):
        return "".join(map(text.char, gb.memory[0, 0x9C00 + y * 32:0x9C14 + y * 32]))

    def name_everybody(self, gb, *words):
        for i, word in enumerate(words):
            self.assertEqual(tuple(self.whole_row(gb, y)[4:18].rstrip() for y in (1, 2)),
                             fixture.QUESTIONS[i])
            self.keyboard(gb, word)
            self.assertEqual(self.whole_row(gb, 5).strip("? " + text.char(0xDE)
                                                         + text.char(0xDF)), word)
            gb.button("start", 4)
            gb.tick(60, False)

    def test_title(self):
        machine = self.start(fixture.build(), title=True)
        gb = machine.gb
        pictures = machine.model.a

        def shown(number):
            blob = pictures[pack.PICTURE, number]
            for y in range(18):
                at = 0x9800 + y * 32
                self.assertEqual(bytes(gb.memory[0, at:at + 20]), blob[47 + y * 20:][:20])
                self.assertEqual(set(gb.memory[1, at:at + 20]), {8 | 2})
        shown(0)
        gb.tick(330, False)  # goes on by itself
        shown(1)
        self.keys(gb, "a")  # or with a button
        shown(2)
        globes = set()
        for _ in range(80):
            sprites = [bytes(gb.memory[0xFE00 + i * 4:0xFE04 + i * 4]) for i in range(16)]
            self.assertEqual([(s[1] // 8 - 1, s[0] // 8 - 2) for s in sprites],
                             [(5 + i % 4, 6 + i // 4) for i in range(16)])
            globes.add(sprites[0][2])
            gb.tick(1, False)
        self.assertEqual(globes, {128 + 16 * i for i in range(7)})
        self.keys(gb, "start")
        self.assertEqual(self.slots(gb), ["Game 1", "Game 2", "Game 3"])
        self.keys(gb, "a")
        self.assertEqual(self.whole_row(gb, 1)[4:10], "Who is")
        for row, letters in enumerate(fixture.LETTERS):
            self.assertEqual(self.whole_row(gb, 7 + 2 * row)[3:18], letters)

    def test_naming(self):
        machine = self.start(fixture.build(), title=True, actors=True)
        gb = machine.gb
        self.keys(gb, "a", "a", "a", "a")
        # The portraits' and the cursor's tiles
        self.assertEqual(bytes(gb.memory[0, 0x8000:0x8800]),
                         machine.model.a[pack.PLAYER, 0][32:])
        self.keys(gb, "start")  # nothing typed yet
        self.assertEqual(self.whole_row(gb, 2)[4:13], "this one?")
        self.keyboard(gb, fixture.TAKEN[0])
        self.keys(gb, "start")
        self.assertEqual([self.whole_row(gb, y)[3:17].strip() for y in (1, 2, 8, 9)],
                         ["Not", "that.", "It is", "taken."])
        self.keys(gb, "a", *["b"] * 7)
        self.keyboard(gb, "Abcdefgh")  # one too many replaces the last
        self.assertEqual(self.whole_row(gb, 5)[6:13], "Abcdefh")
        self.keys(gb, *["b"] * 7)
        self.name_everybody(gb, "Ann", "Bea", "Cy", "Dan-Dan", "Tomato pie.")
        self.assertEqual([self.whole_row(gb, y).rstrip() for y in (1, 3, 5, 7)],
                         [" " * 9 + n for n in ("Ann", "Bea", "Cy", "Dan-Dan")])
        self.assertEqual([self.whole_row(gb, y).strip() for y in (10, 11)],
                         ["Best soup:", "Tomato pie."])
        self.assertEqual(self.whole_row(gb, 14)[4:9], "Good?")
        self.keys(gb, "b")  # no: from the start, with the answers still there
        self.assertEqual(self.whole_row(gb, 5)[6:13], "Ann????")
        self.keyboard(gb, "e")
        self.keys(gb, *["start"] * 5)
        self.assertEqual(self.whole_row(gb, 1).strip(), "Anne")
        self.keys(gb, "a")
        gb.button_press("a")  # hurries the text
        gb.tick(200, False)
        gb.button_release("a")
        gb.tick(5, False)
        page = [self.whole_row(gb, y).strip() for y in range(18)]
        self.assertEqual([row for row in page if row],
                         ["Once there was a", "test, and it", "passed.", "It was short."])
        self.keys(gb, "a")
        gb.tick(300, False)
        self.assertEqual(self.whole_row(gb, 8).strip(), "The end of it.")
        self.keys(gb, "a")
        machine.check(self)
        self.keys(gb, "a", "a", "a", "a", "left")
        self.assertEqual(self.answer(gb, "a")[0], "Hi Anne!")

    def test_names_are_saved(self):
        x, y = fixture.SHOP
        machine = self.start(fixture.build(), title=True, actors=True, start=(x, y + 1))
        gb = machine.gb
        self.keys(gb, "a", "a", "a", "a")
        # The way back: from the second question to the first, then to the slots.
        self.keyboard(gb, "Al")
        self.keys(gb, "start", *["down"] * 5, "a")
        self.assertEqual(self.whole_row(gb, 5)[6:13], "Al?????")
        self.keys(gb, *["down"] * 5, "a")
        self.assertEqual(self.slots(gb), ["Game 1", "Game 2", "Game 3"])
        self.keys(gb, "down", "a")  # the second
        self.assertEqual(self.whole_row(gb, 5)[6:13], "???????")
        self.name_everybody(gb, "Eve", "Bea", "Cy", "Dan", "Leek")
        self.keys(gb, "a", "start", "up", "a", "down", "a", "a")  # START skips the prologue
        gb.stop(save=True)
        machine.switch_on()
        gb = machine.gb
        self.keys(gb, "a", "a", "a")
        self.assertEqual(self.slots(gb), ["Game 1", "Eve Lvl 1", "Game 3"])
        self.assertEqual([self.whole_row(gb, y)[1:18].rstrip() for y in (1, 5, 6)],
                         [text.char(0xFF) + "Start up", " Continue", " Copy   Erase"])
        self.keys(gb, "down", "a")
        self.assertEqual(gb.memory[0xFF42], ((y + 1) * 16 - 72) & 255)
        self.keys(gb, "start")
        self.assertEqual(self.rows(gb, 9, 1)[0].split()[0], "Eve")
        gb.stop(save=False)
        machine.switch_on()
        self.keys(machine.gb, "a", "a", "a", "a")
        self.assertEqual(self.whole_row(machine.gb, 5)[6:13], "???????")

    def slots(self, gb):
        frame = str.maketrans("", "", "".join(map(text.char, (0xDB, 0xDC, 0xDD))))
        return [" ".join(self.whole_row(gb, y).replace(text.char(0xDC), " ").translate(frame).split())
                for y in (0, 4, 8)]

    def test_three_saved_games(self):
        x, y = fixture.SHOP
        machine = self.start(fixture.build(), title=True, actors=True, start=(x, y + 1))

        def switch(gb):
            gb.stop(save=True)
            machine.switch_on()
            self.keys(machine.gb, "a", "a", "a")
            return machine.gb
        gb = machine.gb
        self.keys(gb, "a", "a", "a")
        for i, name in enumerate(("Eve", "Al", "Bo")):
            self.keys(gb, *["down"] * 2 * i, "a")
            self.name_everybody(gb, name, "Bea", "Cy", "Dan", "Leek")
            self.keys(gb, "a", "start", "up", "a", "down", "a", "a")  # buys and saves
            gb = switch(gb)
        everyone = ["Eve Lvl 1", "Al Lvl 1", "Bo Lvl 1"]
        self.assertEqual(self.slots(gb), everyone)
        for answer in (("a",), ("b",)):  # a copy onto a used one: "no" comes first
            self.keys(gb, "right", "a")
            self.assertEqual(self.whole_row(gb, 14)[5:14], "To which?")
            self.assertEqual(self.whole_row(gb, 5)[1:10], text.char(0xFF) + "Continue")
            self.keys(gb, "down", "a")
            self.assertEqual(self.whole_row(gb, 14)[3:14], "Replace it?")
            self.keys(gb, *answer)
            self.assertEqual(self.slots(gb), everyone)
        for answer in (("a",), ("b",)):  # "no" comes first
            self.keys(gb, "down", "down", "right", "right", "a")
            self.assertEqual(self.whole_row(gb, 14)[3:12], "Erase it?")
            self.keys(gb, *answer)
            self.assertEqual(self.slots(gb), everyone)
            self.keys(gb, "up", "up")
        self.keys(gb, "down", "down", "right", "right", "a", "left", "a")
        self.assertEqual(self.slots(gb), ["Eve Lvl 1", "Game 2", "Bo Lvl 1"])
        self.keys(gb, "down", "down", "right", "a", "b")  # the third one's copy, given up
        self.assertEqual(self.slots(gb), ["Eve Lvl 1", "Game 2", "Bo Lvl 1"])
        self.keys(gb, "right", "a", "down")
        self.assertEqual(self.whole_row(gb, 14)[5:14], "To which?")
        self.assertEqual(self.whole_row(gb, 5)[1:10], text.char(0xFF) + "Start up")
        self.keys(gb, "a")
        gb = switch(gb)
        self.assertEqual(self.slots(gb), ["Eve Lvl 1", "Bo Lvl 1", "Bo Lvl 1"])
        # Playing on and saving changes only that game.
        self.keys(gb, "down", "down", "a")
        self.assertEqual(gb.memory[0xFF42], ((y + 1) * 16 - 72) & 255)
        self.keys(gb, "up", "a")
        self.assertEqual(self.border(gb), "$310")
        self.keys(gb, "down", "a", "a")
        gb = switch(gb)
        for moves, cash in ((("a",), "$310"), (("down", "down", "a"), "$420"),
                            (("down",) * 4 + ("a",), "$310")):
            self.keys(gb, *moves, "up", "a")
            self.assertEqual(self.border(gb), cash)
            gb.stop(save=False)
            machine.switch_on()
            gb = machine.gb
            self.keys(gb, "a", "a", "a")
        self.keys(gb, "right", "a", "a", "left", "a")  # the first one replaces the second
        self.assertEqual(self.slots(switch(gb)), ["Eve Lvl 1", "Eve Lvl 1", "Bo Lvl 1"])

    def test_quick_save(self):
        x, y = fixture.SHOP
        machine = self.start(fixture.build(), title=True, actors=True, start=(x, y + 1))
        up, menu = text.char(0xFF), ("start", *["down"] * 5, "a")

        def switch(gb):
            gb.stop(save=True)
            machine.switch_on()
            self.keys(machine.gb, "a", "a", "a")
            return machine.gb

        def options(gb, slot=0):
            return [self.whole_row(gb, slot * 4 + i)[1:18].rstrip() for i in (1, 2)]
        gb = machine.gb
        self.keys(gb, "a", "a", "a", "a")
        self.name_everybody(gb, "Eve", "Bea", "Cy", "Dan", "Leek")
        self.keys(gb, "a", "start", "left", *menu)
        self.assertEqual(self.rows(gb, 9, 1), ["The game is saved."])
        self.assertIsNone(self.answer(gb, "a"))
        self.answer(gb, "right")
        there = gb.memory[0xFF43], gb.memory[0xFF42]
        # Without another save, Continue goes on from there.
        gb = switch(gb)
        self.assertEqual(self.slots(gb), ["Eve Lvl 1", "Game 2", "Game 3"])
        self.assertEqual(options(gb), [up + "Continue", " Copy   Erase"])
        self.keys(gb, "a")
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), (there[0] - 16 & 255, there[1]))
        self.keys(gb, "right", "up", "a")
        self.assertEqual(self.border(gb), "$200")
        self.keys(gb, "down", "a", "a")  # buys, and the shop saves
        for _ in range(7):  # more often than there are places
            self.keys(gb, *menu, "a", "left", *menu, "a", "right")
        gb = switch(gb)
        self.assertEqual(options(gb), [up + "Continue  Quick", " Copy   Erase"])
        self.keys(gb, "a")
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), there)
        gb = switch(gb)
        self.keys(gb, "right")
        self.assertEqual(options(gb), [" Continue " + up + "Quick", " Copy   Erase"])
        self.keys(gb, "a")
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), (there[0] - 16 & 255, there[1]))
        # Copies have both, and erasing takes both away.
        gb = switch(gb)
        self.keys(gb, "down", "a", "down", "a")
        self.assertEqual(self.slots(gb), ["Eve Lvl 1", "Game 2", "Eve Lvl 1"])
        self.assertEqual(options(gb, 2), [" Continue  Quick", " Copy   Erase"])
        self.keys(gb, "down", "right", "a", "left", "a")
        self.assertEqual(self.slots(gb), ["Game 1", "Game 2", "Eve Lvl 1"])
        gb = switch(gb)
        self.assertEqual(self.slots(gb), ["Game 1", "Game 2", "Eve Lvl 1"])
        self.keys(gb, "down", "down", "right", "a")
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), (there[0] - 16 & 255, there[1]))

    def test_start_after_another_program(self):
        """A flash cartridge's menu leaves all kinds of things behind."""
        machine = self.start(fixture.build(), title=True, actors=True)
        chooser, started = random.Random(1), []

        def leave(gb):
            if started:
                return
            started.append(True)
            for bank in 0, 1:
                gb.memory[bank, 0x8000:0xA000] = chooser.randbytes(0x2000)
            for at in range(0xC000, 0xDF00):
                gb.memory[at] = chooser.randrange(256)
            for register in 0x42, 0x43, 0x45, 0x4A, 0x4B, 0x47, 0x48, 0x49, 0x05, 0x06:
                gb.memory[0xFF00 + register] = chooser.randrange(256)
            gb.memory[0xFF4F] = 1

        def screens(gb):
            pictures = []
            for key in "a", "a", "a", "a", "right", "a":
                self.keys(gb, key)
                gb.tick(1, True)
                pictures.append(gb.screen.image.convert("RGB").tobytes())
            return pictures
        usual = screens(machine.gb)
        machine.gb.stop(save=False)
        machine.switch_on(leave)
        self.assertEqual(screens(machine.gb), usual)
        self.assertTrue(started)

    def test_players_name(self):
        x, y = fixture.CLERK
        gb = self.start(fixture.build(), title=True, actors=True, start=(x, y + 1)).gb
        self.keys(gb, "a", "a", "a", "a")
        self.name_everybody(gb, "Eve", "Bea", "Cy", "Dan", "Leek")
        self.keys(gb, "a", "start", "up", "a")
        self.assertEqual(self.whole_row(gb, 2)[1:19].strip(), "?" * 17)
        self.keyboard(gb, "A.B CDEFGHIJKLMNO", rows=2)
        self.keys(gb, "b", "b", "b")
        self.keyboard(gb, "Z", rows=2)
        self.keys(gb, "start")
        rows = [self.whole_row(gb, y)[1:19].strip() for y in range(18)]
        self.assertEqual(rows[2], "A.B CDEFGHIJKLZ??")  # the box stays
        self.assertEqual(rows[11:15], ["So", "A.B CDEFGHIJKLZ", "eats Leek.", ""])
        self.assertIsNone(self.answer(gb, "a"))

    def test_town_map(self):
        options = dict(actors=True, bag=(fixture.CHART,))
        machine = self.start(fixture.build(), **options)
        gb = machine.gb
        home = beside(0, -3)
        others = set(self.sprites(gb)) - {home}
        for _ in range(500):  # until the wanderer is away from home
            gb.tick(16, False)
            away = set(self.sprites(gb)) - others
            if any(abs(s[0] - home[0]) + abs(s[1] - home[1]) > 32 for s in away):
                break
        self.assertEqual(self.answer(gb, "start", "a", "a", "a")[0], "Unfolded.")
        self.keys(gb, "a")
        blob = machine.model.a[pack.PICTURE, 3]
        for y in range(29):
            at = 0x9800 + y * 32
            self.assertEqual(bytes(gb.memory[0, at:at + 32]), blob[47 + y * 32:][:32])
            self.assertEqual(bytes(gb.memory[1, at:at + 32]),
                             bytes(8 | b for b in blob[47 + (29 + y) * 32:][:32]))

        def marker():
            """Where it is on the map; it blinks."""
            spots = set()
            for _ in range(20):
                gb.tick(1, False)
                spots.add(tuple(gb.memory[0xFE00:0xFE02]))
            self.assertIn((0, 0), spots)
            spots.discard((0, 0))
            return [(x - 8 + gb.memory[0xFF43], y - 16 + gb.memory[0xFF42]) for y, x in spots]
        x, y = fixture.START
        self.assertEqual(marker(), [(x // 4 - 8, y // 4 - 32)])
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), (0, 0))
        for key in ("right", "down"):
            gb.button_press(key)
            gb.tick(100, False)
            gb.button_release(key)
            gb.tick(2, False)
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), (256 - 160, 29 * 8 - 144))
        gb.button("b", 4)
        seen = []
        for _ in range(60):
            gb.tick(1, False)
            seen += set(self.sprites(gb)) - others
        machine.check(self)
        (x, y), = away  # still there, or a step further
        self.assertLessEqual(abs(seen[0][0] - x) + abs(seen[0][1] - y), 16, seen)

        gb = self.start(fixture.build(), start=fixture.INDOORS, **options).gb
        self.keys(gb, "start", "a", "a", "a")
        self.assertEqual(self.answer(gb, "a")[:2], ["Unfolded.", "No use."])
        self.assertIsNone(self.answer(gb, "a"))

    def assertAt(self, gb, place):
        x, y = place
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]),
                         ((x * 16 - 80) & 255, (y * 16 - 72) & 255))

    def test_path(self):
        x, y = fixture.GUIDE
        gb = self.start(fixture.build(), actors=True, start=(x, y + 1)).gb
        self.answer(gb, "up")
        gb.button("a", 4)
        gb.tick(30, False)
        self.assertAt(gb, (x, y + 1))  # held while the guide goes right
        self.assertNotIn(beside(0, -1), self.sprites(gb))
        gb.button("start", 4)  # ignored
        gb.tick(150, False)
        self.assertEqual(self.window(gb)[0], "Oh well.")
        # The guide went 2 right, 3 up and 2 right. The player followed a step
        # behind, from the place below where the guide had been at first.
        self.assertAt(gb, (x + 1, y - 3))
        self.assertIn(beside(3, 0), self.sprites(gb))
        self.assertIsNone(self.answer(gb, "a"))
        self.answer(gb, "up")
        self.assertAt(gb, (x + 1, y - 4))  # free again

    def teleport(self, soft=False):
        """Lets the guide open two places, and chooses the PSI from the menu."""
        x, y = fixture.GUIDE
        gb = self.start(fixture.build(), actors=True, start=(x, y + 1), psi=0xC0, soft=soft).gb
        self.answer(gb, "up", "a", "a", "a")
        self.answer(gb, "start", "down", "a", "down", "a")
        cursor = text.char(0xFF)
        self.assertEqual(self.rows(gb, 1, 3), [cursor + "Lake", " Moon", ""])
        self.answer(gb, "b")  # back to the list
        self.assertEqual(self.rows(gb, 1, 3), [
            cursor + "Mend" + " " * 11 + "3", " Hop" + " " * 12 + "2", ""])
        return gb, (x + 1, y - 3)

    def test_teleport(self):
        gb, _ = self.teleport()
        self.answer(gb, "b", "b", "up", "start", "down", "a", "down", "a")
        self.assertEqual(self.answer(gb, "down", "a")[0], "Trying.")
        gb.button("a", 4)
        lines = [gb.memory[0xFF42] for _ in range(300) if not gb.tick(1, False) or True]
        steps = [(a - b) & 255 for a, b in zip(lines, lines[1:])]
        self.assertEqual(steps[8:40].count(2), 32)
        self.assertIn(16, steps)
        gb.tick(200, False)
        x, y = fixture.PLACES[5][1]
        self.assertAt(gb, (x, y - 23))
        self.assertEqual(self.answer(gb, "start") and self.rows(gb, 9, 1)[0].split()[-1], "3")

    def test_failed_teleport(self):
        soot = fixture.SOOT_TILES + 4 - 128
        for soft in (False, True):
            gb, (x, y) = self.teleport(soft)
            before = self.palettes(gb)
            self.answer(gb, "b", "b", "right", "right")  # the guide is in the way
            x += 2
            self.assertAt(gb, (x, y))
            self.answer(gb, "start", "down", "a", "down", "a", "a")
            gb.button("a", 4)
            other, scrolls = 0, set()
            for _ in range(60):
                gb.tick(1, False)
                other += self.palettes(gb) != before
                scrolls.add(gb.memory[0xFF43])
            self.assertIn(other, (0,) if soft else range(7, 11))
            self.assertEqual(len(scrolls), 1 if soft else 2)
            self.assertIn(soot, self.tiles(gb))
            self.assertAt(gb, (x, y))
            self.answer(gb, "down")
            self.assertNotIn(soot, self.tiles(gb))
            self.assertAt(gb, (x, y))

    def test_party(self):
        x, y = fixture.JOINER
        gb = self.start(fixture.build(), actors=True, start=(x + 1, y)).gb
        self.answer(gb, "left")
        alone = len(self.sprites(gb))
        self.assertEqual(self.answer(gb, "a")[0], "I count 0.")
        self.assertEqual(len(self.sprites(gb)), alone + 2)  # already behind the player
        self.assertIsNone(self.answer(gb, "a"))
        self.assertIn(beside(1, 0), self.sprites(gb))
        self.assertIn(beside(2, 0), self.sprites(gb))
        self.answer(gb, "down")
        self.assertAt(gb, (x + 1, y + 1))
        self.assertIn(beside(0, -1), self.sprites(gb))
        self.assertIn(beside(1, -1), self.sprites(gb))
        self.answer(gb, "down", "up")  # they swap places with those who turn back
        self.assertIn(beside(0, 0), self.sprites(gb))

        self.answer(gb, "up", "left")
        self.assertEqual(self.answer(gb, "a")[0], "Oh well.")
        self.assertEqual(len(self.sprites(gb)), alone + 1)
        self.assertIsNone(self.answer(gb, "a"))

        # Flashes, then goes elsewhere, where the party stands in line.
        self.answer(gb, "up")
        before, seen, shaken = self.palettes(gb), set(), set()
        gb.button("a", 4)
        for _ in range(900):
            gb.tick(1, False)
            shaken.add(gb.memory[0xFF43])
            seen.add(self.palettes(gb))
        self.assertGreater(len(seen), 3)
        self.assertGreater(len(shaken), 1)
        self.assertEqual(self.palettes(gb), before)
        self.assertAt(gb, fixture.WARP_TO)
        self.assertIn(beside(-1, 0), self.sprites(gb))
        # One object there shows two pictures in turn, another one trembles.
        pictures, places = set(), set()
        for _ in range(2000):  # it only does so now and then
            gb.tick(1, False)
            places.update(self.sprites(gb))
            pictures.add(tuple(self.tiles(gb)))
        self.assertEqual(len(pictures), 2)
        middle = beside(-2, 2)
        around = {p for p in places if max(abs(p[0] - middle[0]), abs(p[1] - middle[1])) < 3}
        self.assertEqual(around, {middle, (middle[0], middle[1] - 1),
                                  (middle[0], middle[1] + 1), (middle[0] - 1, middle[1])})

    def palettes(self, gb, count=4):
        index, out = gb.memory[0xFF68], []
        for i in range(count * 8):
            gb.memory[0xFF68] = i
            out.append(gb.memory[0xFF69])
        gb.memory[0xFF68] = index
        return bytes(out)

    def test_flight(self):
        x, y = fixture.FLEER
        gb = self.start(fixture.build(), actors=True, start=(x, y + 2)).gb
        self.answer(gb, "up")
        gb.button("a", 4)
        gb.tick(24, False)
        self.assertAt(gb, (x, y + 1))
        self.assertNotIn(beside(0, -1), self.sprites(gb))
        gb.tick(40, False)
        self.answer(gb, "up", "up", "up")
        self.assertAt(gb, (x, y - 2))

    def test_aeroplane(self):
        x, y = fixture.JOINER
        gb = self.start(fixture.build(), actors=True, start=(x + 1, y)).gb
        copies = []
        rom = gb.memory[0, 0:0x3FFF]  # sprite tiles may only be copied in vblank
        for at in range(0x3FFE):
            if rom[at] == 0xE0 and rom[at + 1] == 0x55:  # ldh (HDMA5), a
                gb.hook_register(0, at, lambda _: copies.append(
                    (gb.memory[0xFF40] & 0x80, gb.memory[0xFF44])), None)
        self.answer(gb, "left", "a", "a", *["down"] * 6, "left")
        x, y = fixture.PILOT
        self.assertAt(gb, (x + 1, y))
        self.assertIn(beside(0, -1), self.sprites(gb))
        alone = len(self.sprites(gb)) - 2
        copies.clear()
        gb.button("a", 4)
        gb.tick(36, False)  # the other two take a step each to get there
        self.assertEqual(self.sprites(gb).count(beside(0, 0)), 3)
        flying = set()
        for _ in range(170):
            gb.tick(1, False)
            flying.update(self.sprites(gb))
        self.assertEqual(copies, [(0x80, copies[0][1])] * 2)
        self.assertGreaterEqual(copies[0][1], 144)
        heights = {y for _, y in flying if y > 100}  # of the aeroplane's first sprite
        self.assertEqual(max(heights) - min(heights), 3 * 16)
        self.assertAt(gb, (x + 1 - 19, y))
        self.assertEqual(self.sprites(gb).count(beside(0, 0)), 3)
        self.answer(gb, "down")
        self.assertAt(gb, (x + 1 - 19, y + 1))

    def test_night(self):
        rom, (x, y) = fixture.build(), fixture.WARPER
        leave = bytes((0x3C, 6, 0x3D))
        self.assertEqual(rom.prg.count(leave), 1)
        rom = dataclasses.replace(rom, prg=rom.prg.replace(leave, bytes((0x3C, 7, 0x3D))))
        for button, night in ((None, 90 + 216), ("b", 90 + 30)):
            gb = self.start(rom, actors=True, start=(x, y + 1)).gb
            self.answer(gb, "up", "start")
            self.assertEqual(self.rows(gb, 9, 1), [" Name      15   5"])
            self.answer(gb, "b")
            gb.button("a", 4)
            dark = longest = 0
            for _ in range(1000):
                gb.tick(1, False)
                self.assertTrue(gb.memory[0xFF40] & 0x80)
                dark = 0 if any(self.palettes(gb)) else dark + 1
                longest = max(dark, longest)
                if button and dark == 90 + 30:
                    gb.button(button, 4)
            self.assertAlmostEqual(longest, night, delta=45)
            self.assertAt(gb, fixture.WARP_TO)
            self.answer(gb, "start")
            self.assertEqual(self.rows(gb, 9, 1), [" Name      40   9"])

    def test_night_in_a_conversation(self):
        """A hotel: the room goes dark for a tune, and the talk goes on in an empty window."""
        rom, (x, y) = fixture.build(), fixture.JOINER
        old = fixture.JOINER_SCRIPT
        self.assertEqual(rom.prg.count(old), 1)
        # What to do if the player is not talking comes at offset 15 of the record.
        hotel = bytes((0x0A, 15, 8, 8, 0, 0x55, 8, 8, 0, 0))
        rom = dataclasses.replace(rom, prg=rom.prg.replace(old, hotel.ljust(len(old), b"\0")))
        for button, night in ((None, 216), ("b", 30)):
            gb = self.start(rom, actors=True, start=(x + 1, y)).gb
            self.answer(gb, "left", "start")
            self.assertEqual(self.rows(gb, 9, 1), [" Name      15   5"])
            self.answer(gb, "b")
            people, colours = self.sprites(gb), self.palettes(gb, 8)
            gb.button("a", 4)
            lit = dark = 0
            for _ in range(900):
                gb.tick(1, False)
                self.assertTrue(gb.memory[0xFF40] & 0x80)
                if any(self.palettes(gb)):
                    lit += not dark
                    if dark:
                        break
                else:
                    dark += 1
                    if button and dark == 30:
                        gb.button(button, 4)
            self.assertGreater(lit, 60)
            self.assertAlmostEqual(dark, night, delta=15)
            gb.tick(120, False)
            self.assertEqual(self.window(gb), ["Oh well.", "", "", ""])
            self.assertEqual(self.palettes(gb, 8), colours)
            self.assertAt(gb, (x + 1, y))  # still at the counter
            self.assertIsNone(self.answer(gb, "a"))
            self.assertEqual(self.sprites(gb), people)
            self.answer(gb, "start")
            self.assertEqual(self.rows(gb, 9, 1), [" Name      40   9"])

    def test_large_member(self):
        x, y = fixture.GIANT
        gb = self.start(fixture.build(), actors=True, start=(x + 1, y)).gb
        self.answer(gb, "left")
        others = len(self.tiles(gb)) - 4
        self.assertIsNone(self.answer(gb, "a", "a"))
        still, walking = fixture.LARGE_TILES
        front = lambda: [gb.memory[0xFE02 + i * 4] for i in range(10)]
        self.assertEqual(front(), list(range(still, still + 10)))  # covers the player
        # One leg, then the other, whose tiles are in places of their own.
        seen = []
        gb.button_press("down")
        for _ in range(17 * 4 + 8):
            gb.tick(1, False)
            if front()[0] == walking and front() not in seen[-1:]:
                seen.append(front())
        gb.button_release("down")
        gb.tick(30, False)
        one = list(range(walking, walking + 10))
        other = one[:6] + [128, 129, 130, 131]
        self.assertGreaterEqual(len(seen), 3)
        self.assertEqual(seen[0::2], [other] * len(seen[0::2]))
        self.assertEqual(seen[1::2], [one] * len(seen[1::2]))
        data = dict((a[:2], a[2]) for a in convert.assets(fixture.build()))[pack.CHR, 0x3F]
        self.assertEqual(bytes(gb.memory[1, 0x8800:0x9000]), data[-0x800:])

        # Event flags: nobody of the party is in the picture, and short quakes.
        while gb.memory[0xFF42] != (y * 16 - 72) & 255:
            self.answer(gb, "up")
        self.assertIsNone(self.answer(gb, "left", "a", "a"))
        self.answer(gb, "right")
        self.assertEqual(len(self.tiles(gb)), others)
        self.answer(gb, "left")
        calm = 0
        while calm < 4:  # not in the middle of a quake
            gb.tick(1, False)
            calm = 0 if gb.memory[0xFF43] & 15 else calm + 1
        before, scroll = self.palettes(gb), gb.memory[0xFF43]
        for key in (None, "left"):  # nothing, then walking into somebody
            shaken, starts, quiet = 0, 0, 9
            for _ in range(16 * 60):
                if key:
                    gb.button_press(key)
                gb.tick(1, False)
                if gb.memory[0xFF43] == scroll:
                    quiet += 1
                    continue
                shaken += 1
                starts += quiet > 2
                quiet = 0
                self.assertNotEqual(self.palettes(gb), before)
            self.assertAlmostEqual(shaken / starts, 5, delta=0.5)  # to and fro 5 times
            self.assertIn(starts, range(3, 30))  # one of four ticks, not every one

    def test_large_member_after_a_battle(self):
        x, y = fixture.GIANT
        rom = fights.dangerous(fixture.build())
        gb = self.start(rom, actors=True, start=(x + 1, y)).gb
        self.answer(gb, "left")
        self.answer(gb, "a", "a")
        tiles = bytes(gb.memory[1, 0x8800:0x9000])
        seen = self.battle(gb, "down")
        self.assertIn("Blob A is here.", seen)
        self.assertNotEqual(bytes(gb.memory[1, 0x8800:0x9000]), tiles)
        for _ in range(20):  # half of the tries succeed
            self.battle(gb, "right", "down", "down", "a")
            if not gb.memory[0xFF40] & 0x20:
                break
        gb.tick(60, False)
        self.assertEqual(bytes(gb.memory[1, 0x8800:0x9000]), tiles)
        self.assertIn(gb.memory[0xFE02], fixture.LARGE_TILES)

    def test_concert(self):
        rom = fixture.build()
        prg = bytearray(rom.prg)  # the player gets 8 pictures of 8 tiles
        struct.pack_into("<H", prg, party.CHARACTERS + 0x1E, 0x8620)
        x, y = fixture.SINGER
        gb = self.start(dataclasses.replace(rom, prg=bytes(prg)), actors=True, start=(x + 1, y)).gb
        self.answer(gb, "left")
        background = gb.memory[0xFF43], gb.memory[0xFF42]
        gb.button("a", 4)
        player = lambda s: s[0] < 120 and s[2] < 0x40 and not s[3] & 8  # not the one below
        listener, log = lambda s: s[3] & 8, []
        for frame in range(5700):
            gb.tick(1, False)
            oam = [gb.memory[0xFE00 + i * 4:0xFE04 + i * 4] for i in range(40)]
            now = [next(s for s in oam if s[0] and of(s)) for of in (player, listener)]
            if not log or now != log[-1][1]:
                log.append((frame, now))
        self.assertEqual((gb.memory[0xFF43], gb.memory[0xFF42]), background)
        (left, top), start = log[0][1][0][1::-1], log[0][0]
        pictures = [(player[2] - 4) // 8 for _, (player, _) in log]
        self.assertEqual(pictures[:3], [6, 4, 0])  # turns twice, then hops
        self.assertEqual(pictures[-1], 6)
        hops = log[3:-1]
        rests = [now for _, now in hops if now[0][2] == 4]
        self.assertEqual(len(rests), 102)
        steps = {(b[0][1] - a[0][1], b[0][0] - a[0][0]) for a, b in zip(rests, rests[1:])}
        self.assertEqual(steps, {(0, 0), (2, 0), (-2, 0), (2, -2), (2, 2), (-2, 2), (0, -2)})
        self.assertEqual(rests[-1][0][:2], [top, left])
        self.assertEqual(min(now[0][0] for now in rests), top - 16)
        # The listeners use their other picture at the same time.
        self.assertEqual({(now[0][2] == 4, now[1][2]) for _, now in hops},
                         {(True, fixture.SINGER_TILES[0] + 4 - 128),
                          (False, fixture.SINGER_TILES[1] + 4 - 128)})
        self.assertAlmostEqual(log[-1][0] - log[1][0], 5352 + 120, delta=30)

    def test_sparks_and_melody(self):
        x, y = fixture.SPARKLER
        rom = fixture.build()
        colors = struct.unpack("<8H", gfx.nes_palettes_to_gbc(range(0x20, 0x28)))
        for soft in (False, True):
            gb = self.start(rom, actors=True, start=(x + 2, y), soft=soft).gb
            self.answer(gb, "left")
            map_tiles, before = bytes(gb.memory[1, 0x9000:0x9800]), self.palettes(gb)
            gb.button("a", 4)
            ways, white = [], 0
            for _ in range(140):
                gb.tick(1, False)
                oam = [gb.memory[0xFE00 + i * 4:0xFE04 + i * 4] for i in range(16)]
                sparks = [s for s in oam[::4] if s[2] == fixture.SPARK_TILE + 4 - 128]
                if sparks:
                    ways.append(sparks[3][1] - sparks[0][1] & 255)
                white += self.palettes(gb) == b"\xff\x7f" * 16
            self.assertEqual(ways[:89], [n * 2 & 255 for n in range(1, 90)])
            self.assertIn(white, (0,) if soft else (1, 2, 3))
            self.assertEqual(self.palettes(gb), before)
            self.assertIn(fixture.STONE_TILES + 4 - 128, self.tiles(gb))

            rows, seen = set(), []
            for _ in range(fixture.MELODY_FRAMES + 100):
                gb.tick(1, False)
                if bytes(gb.memory[1, 0x9000:0x9800]) == map_tiles or not rows and (
                        self.palettes(gb) == before):
                    continue
                rows.add(gb.memory[0xFF42])
                seen.append(int.from_bytes(self.palettes(gb)[2:4], "little"))
            self.assertEqual(len(rows), 1 if soft else 4)
            self.assertEqual(set(seen) & set(colors[1:6]), set(colors[1:6]))
            self.assertAlmostEqual(len(seen), fixture.MELODY_FRAMES, delta=6)
            self.assertEqual(self.window(gb)[0], "Oh well.")
            self.assertIn(fixture.STONE_TILES + 4 - 128, self.tiles(gb))
            self.assertIsNone(self.answer(gb, "a"))
            self.assertEqual(bytes(gb.memory[1, 0x9000:0x9800]), map_tiles)
            self.assertEqual(self.palettes(gb), before)
            self.assertNotIn(fixture.STONE_TILES + 4 - 128, self.tiles(gb))
            self.assertAt(gb, (x + 1, y))

    def test_train(self):
        x, y = fixture.STATION
        gb = self.start(fixture.build(), actors=True, start=(x, y + 1)).gb
        self.answer(gb, "up")
        before = len(self.sprites(gb))
        gb.button("a", 4)
        places = []
        for _ in range(400):
            gb.tick(1, False)
            if gb.memory[0xFF40] & 0x80:
                places.append((gb.memory[0xFF43], gb.memory[0xFF42], len(self.sprites(gb))))
        stretches = [(fixture.RIDE_FROM, (7, 3)), (fixture.RIDE_OVER, (5, 0))]
        for (x, y), (dx, dy) in stretches:
            for i in (0, dx):
                # Two cars of nine sprites, and nobody else.
                self.assertIn(((x + i) * 16 - 80 & 255, (y + dy * (i > 0)) * 16 - 72 & 255, 5),
                              set(places))
        self.assertAt(gb, fixture.RIDE_TO)
        self.assertEqual(len(self.sprites(gb)), before)  # the train is gone
        self.answer(gb, "down")
        self.assertAt(gb, (fixture.RIDE_TO[0], fixture.RIDE_TO[1] + 1))

    def test_tank_and_stairs(self):
        x, y = fixture.TANK
        machine = self.start(fixture.build(), actors=True, start=(x, y + 1))
        gb = machine.gb
        self.answer(gb, "up", "a", "down")
        self.assertAt(gb, (x, y + 1))  # it only drives on the track
        machine.press("up right")
        self.assertAt(gb, (x + 1, y))
        machine.press("down right")
        self.assertAt(gb, (x + 2, y + 1))
        end = fixture.TANK_STOP
        gb.button_press("right")
        gb.tick(8 * (end[0] - x - 2) + 20, False)  # twice as fast as on foot
        gb.button_release("right")
        gb.tick(20, False)
        self.assertAt(gb, end)
        self.answer(gb, "right")
        self.assertAt(gb, end)  # on foot again, which the track is not for

        x, y = fixture.STAIRS_BLOCK[0] * 4, fixture.STAIRS_BLOCK[1] * 4
        gb = self.start(fixture.build(), actors=True, start=(x - 1, y)).gb
        self.answer(gb, "right")
        self.assertAt(gb, (x, y - 1))
        self.answer(gb, *["right"] * 4, *["down"] * 4)
        self.assertAt(gb, (x + 4, y + 3))
        self.answer(gb, "left")
        self.assertAt(gb, (x + 3, y + 4))

    def test_trigger_inside_a_wall(self):
        x, y = fixture.TRIGGER
        gb = self.start(fixture.build(), actors=True, start=(x, y - 1)).gb
        self.assertEqual(self.answer(gb, "down"), ["Oh well.", "", "", ""])
        self.assertIsNone(self.answer(gb, "a"))

    def tiles(self, gb):
        return sorted(gb.memory[0xFE02 + i * 4] for i in range(40)
                      if gb.memory[0xFE00 + i * 4])

    def window(self, gb):
        rows = [bytes(gb.memory[0, 0x9C00 + y * 32:0x9C00 + y * 32 + 20])
                for y in range(6)]
        self.assertEqual({r[0] for r in rows[1:5]}, {0xDE})  # border intact
        self.assertEqual({r[19] for r in rows[1:5]}, {0xDF})
        return ["".join(map(text.char, r[1:19])).rstrip() for r in rows[1:5]]

    def rows(self, gb, first, count):
        return ["".join(map(text.char, gb.memory[0, at + 1:at + 19])).rstrip()
                for at in range(0x9C00 + first * 32, 0x9C00 + (first + count) * 32, 32)]

    def border(self, gb, y=0):
        """Text in the top border of the window's box at row y."""
        row = map(text.char, gb.memory[0, 0x9C01 + y * 32:0x9C13 + y * 32])
        return "".join(c for c in row if c < "\x7f")

    def test_dialogue(self):
        machine = self.start(fixture.build())
        gb = machine.gb
        gb.button("a", 4)
        gb.tick(200, False)
        page = ["Testing the window", "with a long line", "here and here.", ""]
        self.assertTrue(gb.memory[0xFF40] & 0x20)
        self.assertEqual(self.window(gb), page)  # waiting at the page break
        machine.gb.button("a", 4)
        gb.tick(100, False)
        self.assertEqual(self.window(gb), page[:3] + ["Page two."])
        gb.button("a", 4)
        gb.tick(30, False)
        self.assertFalse(gb.memory[0xFF40] & 0x20)
        machine.check(self)
        machine.press("down")
        machine.check(self)

    def battle(self, gb, *keys, ends=(), limit=3000):
        """Presses the keys in the commands' menu. Returns the lines shown after that,
        until the menu is back or the window has gone, or a line starts with ends."""
        for key in keys:
            gb.button(key, 4)
            gb.tick(20, False)
        seen, quiet = [], 0
        for _ in range(limit // 4):
            gb.tick(4, False)
            self.assertTrue(gb.memory[0xFF40] & 0x80)  # a switched-off display is white
            open_ = gb.memory[0xFF40] & 0x20
            quiet = 0 if open_ else quiet + 1
            if quiet > 40:
                return seen
            page = self.rows(gb, 0, 9) if open_ else []
            if any(line[1:] == "Fight    Auto" for line in page):
                return seen
            for line in page[1:]:
                if line.endswith(".") and line not in seen:
                    seen.append(line)
            if any(line.startswith(ends) for line in page if ends):
                return seen
        self.fail(f"the battle hangs: {seen}")

    def test_battle(self):
        rom = fights.with_statue(fixture.build(), fights.BLOBS)
        gb = self.start(rom, actors=True).gb
        self.answer(gb, "left")
        before, world = self.palettes(gb), self.sprites(gb)
        gb.button("a", 4)
        seen = self.battle(gb)
        self.assertIn("Blob A is here.", seen)
        self.assertIn("Blob B is here.", seen)
        self.assertNotIn("Blob C is here.", seen)  # it only waits
        self.assertEqual(self.rows(gb, 1, 1), ["Name     1  15   5"])
        self.assertNotEqual(self.palettes(gb), before)
        drawn = [gb.memory[0, 0x9800 + y * 32 + x] for y in range(10) for x in range(21)]
        self.assertEqual(sum(128 <= tile < 128 + 12 for tile in drawn), 24)

        # The script goes on after the battle.
        count = f"I count {fights.NEXT_LEVEL - 2 * fights.BLOB_EXPERIENCE}."
        seen = []
        for _ in range(8):
            seen += self.battle(gb, "a", "a", ends=count)
            if count in seen:
                break
        for line in ("Name hits.", "Blob A melts.", "Blob B melts.", "Well done.", "Name grows."):
            self.assertIn(line, seen)
        gb.button("a", 4)
        gb.tick(60, False)
        self.assertEqual(self.palettes(gb), before)
        self.assertEqual(len(self.sprites(gb)), len(world))  # one of them wanders

    def test_backgrounds(self):
        rom = fights.with_statue(fixture.build(), fights.BLOBS)
        table, *frames = backgrounds.assets(rom)
        number, colour = struct.unpack_from("<BH", table, fights.BLOBS * backgrounds.GROUP_SIZE)
        for choice in (1, 2):
            gb = self.start(rom, actors=True).gb
            self.keys(gb, "start", *["down"] * 4, "a", "up", "left", "left",
                      *["right"] * choice, "a", "b", "b",
                      "left")
            before = self.palettes(gb)
            gb.button("a", 4)
            self.battle(gb)
            tones = [struct.unpack_from("<4H", self.palettes(gb, 8), i * 8) for i in range(8)]
            self.assertEqual(tones[backgrounds.PATTERN_PALETTE][:2], (0, colour))
            seen = set()
            for _ in range(backgrounds.FRAMES * 3 if choice == 2 else 3):
                gb.tick(1, False)
                tiles = bytes(gb.memory[0, 0x9000:0x9080])
                self.assertIn(tiles, {
                    frames[number // 4][(number % 4 * 32 + i) * 128:][:128] for i in range(32)})
                seen.add(tiles)
            self.assertEqual(len(seen), 32 if choice == 2 else 1)

            count = f"I count {fights.NEXT_LEVEL - 2 * fights.BLOB_EXPERIENCE}."
            seen = []
            for _ in range(8):
                if "Blob B melts." in seen:
                    break
                gb.tick(20, False)  # until the menu listens
                seen = self.battle(gb, "a", "a", ends=count)
            for _ in range(8):
                if count in seen:
                    break
                seen = self.battle(gb, ends=count)
            self.assertIn(count, seen)
            gb.tick(60, False)
            self.assertIsNone(self.answer(gb, "a"))
            self.assertEqual(self.palettes(gb), before)
            tiles = bytes(gb.memory[0, 0x9000:0x9080])
            gb.tick(10, False)
            self.assertEqual(bytes(gb.memory[0, 0x9000:0x9080]), tiles)  # it has ended

    def test_edges_of_enemies(self):
        rom = fights.with_statue(fights.with_wide_blobs(fixture.build()), fights.BLOBS)
        found = backgrounds.edges(rom.chr[fights.CHR_BANK * 0x400:][:0x400],
                                  [bytes(range(i, i + 8)) for i in (0, 8, 16)])
        self.assertIn({1, 2, 3}, [edge.colours for edge in found.values()])
        height, width = 9 * 8, 160
        pictures = []
        for choice in range(3):
            gb = self.start(rom, actors=True).gb
            self.keys(gb, "start", *["down"] * 4, "a", "up", "left", "left",
                      *["right"] * choice, "a", "b", "b", "left")
            gb.button("a", 4)
            self.battle(gb)
            gb.tick(5 * choice + 3, True)
            image = gb.screen.image.convert("RGB")
            pictures.append([[image.getpixel((x, y)) for x in range(width)] for y in range(height)])
        black = 0, 0, 0
        blank = {c for row in pictures[0][:8] for c in row}  # the font's space isn't black
        pictures[0] = [[black if c in blank else c for c in row] for row in pictures[0]]
        enemies = {(x, y) for y in range(height) for x in range(width)
                   if pictures[0][y][x] != black}
        near = {(x + dx, y + dy) for x, y in enemies for dx in (-1, 0, 1) for dy in (-1, 0, 1)}
        outside, todo = set(), [(0, 0)]
        while todo:
            x, y = at = todo.pop()
            if at in outside or at in near or not (0 <= x < width and 0 <= y < height):
                continue
            outside.add(at)
            todo += (x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)
        self.assertGreater(width * height - len(outside | near), 50)  # there are holes
        for rows in pictures[1:]:
            tone = next(c for row in rows[:8] for c in row if c != black)
            for y in range(height):
                for x in range(width):
                    if (x, y) in outside:
                        self.assertIn(rows[y][x], (black, tone))
                    else:
                        self.assertEqual(rows[y][x], pictures[0][y][x], (x, y))
            lit = sum(rows[y][x] == tone for x, y in outside & {
                (x + dx, y + dy) for x, y in near for dx in range(-3, 4) for dy in range(-3, 4)})
            self.assertGreater(lit, 50)  # also close to them

    def test_soft_flash(self):
        x, y = fixture.WARPER
        for soft in (False, True):
            gb = self.start(fixture.build(), actors=True, start=(x, y + 1), soft=soft).gb
            self.answer(gb, "up")
            gb.button("a", 4)
            self.assertAlmostEqual(self.flash(gb, soft, limit=8), 60, delta=8)

    def test_soft_battle(self):
        rom = fights.with_statue(fixture.build(), fights.BLOBS)
        for soft in (False, True):
            gb = self.start(rom, actors=True, soft=soft).gb
            self.answer(gb, "left")
            gb.button("a", 4)
            white = b"\xff\x7f" * 16
            seen = set()
            for _ in range(60):
                gb.tick(1, False)
                seen.add(self.palettes(gb))
            self.assertEqual(white in seen, not soft)
            self.battle(gb)
            for _ in range(2):  # an enemy blinks when hit, then the picture shakes
                gb.button("a", 4)
                gb.tick(20, False)
            self.assertAlmostEqual(self.flash(gb, soft, limit=1), 15, delta=4)
            self.assertAlmostEqual(self.flash(gb, soft, limit=1), 40, delta=6)

    def test_last_battle(self):
        rom = fights.with_statue(fixture.build(), fights.LAST)
        for soft in (False, True):
            machine = self.start(rom, actors=True, soft=soft)
            gb, scene = machine.gb, machine.model.a[pack.BATTLE, 2]
            self.answer(gb, "left")
            people = len(self.sprites(gb))
            gb.button("a", 4)
            gb.tick(150, False)
            rows = [scene[100 + y * 40:][:40] for y in range(14)]

            def shown(at):
                return b"".join(bytes(gb.memory[bank, at:at + 20]) for bank in (0, 1))
            self.assertEqual([shown(0x9C00 + y * 32) for y in range(7)], rows[:7])
            self.assertEqual(set(gb.memory[0, 0x9800:0x9980]), {0})
            self.assertLess(len(self.sprites(gb)), people)  # only the party
            for _ in range(2):
                self.assertAlmostEqual(self.flash(gb, soft, limit=1), 14 if soft else 2, delta=1)
            gb.tick(80, False)
            self.assertEqual(gb.memory[0xFF42], sum(fights.RISE[2::2]) // 4)
            self.assertEqual([shown(0x9980 + y * 32) for y in range(7)], rows[7:])
            gb.tick(240, False)
            self.assertIn("Giant is here.", self.battle(gb))
            self.assertEqual(self.rows(gb, 1, 1), ["Name     1  15   5"])

    def test_ending(self):
        rom = fights.with_statue(fixture.build(), fights.EASY_LAST, first=bytes([0x66]))
        for soft in (False, True):
            machine = self.start(rom, actors=True, soft=soft)
            gb, parts = machine.gb, ending.ending(rom)
            self.answer(gb, "left")
            gb.button("a", 4)
            gb.tick(60, False)
            self.keyboard(gb, "ZOE", rows=2)
            self.keys(gb, "start")
            seen = []
            for _ in range(8):
                seen += self.battle(gb, "a", "a", ends="Well done.", limit=6000)
                if "Well done." in seen:
                    break
            self.assertIn("Well done.", seen)
            self.sinking(gb)
            self.pictures(gb, parts[0], soft)

    def sinking(self, gb):
        """What rose before the battle sinks, shakes, then rushes past."""
        for _ in range(600):
            gb.tick(1, False)
            if gb.memory[0xFF40] & 0x20 and gb.memory[0xFF4A] == 94 and any(self.palettes(gb)):
                break
        gb.button("a", 4)
        self.assertEqual(gb.memory[0xFF42], fights.RISEN * 8)
        seen = []
        for _ in range(500):
            gb.tick(1, False)
            seen.append((gb.memory[0xFF43], gb.memory[0xFF42]))
        down = seen.index((2, 16))
        self.assertEqual({x for x, _ in seen[:down]}, {0})
        self.assertIn((0, 8), seen[down:])
        lines = [y for _, y in seen]
        up = next(i for i in range(down, 500) if lines[i] > lines[i - 1])
        self.assertAlmostEqual(lines[up + 20] - lines[up], 20, delta=1)
        self.assertAlmostEqual(lines[up + 50] - lines[up + 40], 20, delta=2)
        self.assertEqual(lines[-1], (fights.SHIP_ROWS + 12) * 8 & 255)
        self.assertEqual(lines[-2], lines[-1])

    def pictures(self, gb, data, soft):
        def line(y, bank=0):
            return bytes(gb.memory[bank, 0x9800 + y * 32:0x9814 + y * 32])

        def words(y):
            return "".join(map(text.char, line(y))).rstrip(" " + text.char(0))

        def figures():
            """Screen positions; each has two sprites."""
            oam = [bytes(gb.memory[0xFE00 + i * 4:0xFE02 + i * 4]) for i in range(0, 40, 2)]
            return [(x - 8, y - 16) for y, x in oam if y]

        def wait(condition, limit=700):
            for frames in range(limit):
                if condition():
                    return frames
                gb.tick(1, False)
            self.fail("it doesn't go on")

        def page(number):
            at = pages[number] + 4
            return [data[at + y * 20:][:20] for y in range(32)]
        at = [i for i in range(len(data) - 644) if data[i:i + 4] == bytes((0x20, 0x22, 0x24, 0x25))]
        pages = [at[0], at[1], at[2]]
        self.assertEqual(len(at), 3)
        dark = lambda: not any(self.palettes(gb))
        wait(dark)
        wait(lambda: not dark())
        self.assertFalse(gb.memory[0xFF40] & 0x20)
        self.assertEqual([line(y) for y in range(16)], page(0)[:16])
        self.assertEqual([line(y, 1) for y in range(16)], page(0)[16:])
        gb.tick(20, False)
        self.assertEqual(words(16), "Here is Name")
        first = figures()
        self.assertEqual(first, [(32, 89)])
        wait(lambda: figures() != first)  # it starts walking
        gb.tick(20, False)
        self.assertAlmostEqual(figures()[0][0], 32 + 21, delta=1)
        self.assertNotIn("Here", words(16))
        wait(dark)
        gb.tick(3, False)
        self.assertEqual((figures(), words(16)), ([], ""))

        wait(lambda: not dark())
        self.assertIn("By nobody", words(6))
        self.assertEqual(words(8)[1:], "ZOE")
        wait(dark)

        wait(lambda: not dark())
        self.assertEqual(len(figures()), 2)
        wait(lambda: len(figures()) == 3)
        seen = []
        while len(figures()) == 3:
            seen.append(figures()[2])
            gb.tick(1, False)
        self.assertGreater(seen[-1][0], 70)
        wait(dark)

        wait(lambda: not dark())
        gb.tick(900, False)
        self.assertEqual(words(16), "Bye.")
        self.assertEqual([line(y) for y in range(16)], page(2)[:16])

    def flash(self, gb, soft, limit):
        """Waits for the first colour to change and come back. Checks that it only
        goes in steps of at most limit if soft. Returns the number of frames."""
        def colour():
            value = int.from_bytes(self.palettes(gb)[:2], "little")
            return [value >> shift & 31 for shift in (0, 5, 10)]

        first = last = colour()
        frames, largest, still = 0, 0, 0
        for _ in range(900):
            gb.tick(1, False)
            now = colour()
            largest = max(largest, *(abs(a - b) for a, b in zip(now, last)))
            last = now
            frames += now != first or frames > 0
            still = still + 1 if now == first else 0
            if frames and still == 12:
                break
        self.assertTrue(frames)
        self.assertEqual(largest <= limit, soft, largest)
        return frames - still

    def test_defeat(self):
        for first in (b"", b"\x3E\x00\x87"):  # also after a path that holds the player
            rom = fights.with_statue(fixture.build(), fights.ONE_GIANT, first)
            gb = self.start(rom, actors=True).gb
            self.answer(gb, "left")
            gb.button("a", 4)
            gb.tick(9 * 16 if first else 0, False)
            self.battle(gb)
            seen = self.battle(gb, "a", "a")
            self.assertIn("Giant hits.", seen)
            self.assertIn("Too bad.", seen)
            gb.tick(60, False)
            x, y = fights.DEFEAT
            self.assertAt(gb, (x, y - 1))  # a step ahead of where it sends the party

    def test_random_battles(self):
        machine = self.start(fights.dangerous(fixture.build()))
        gb = machine.gb
        gb.button("right", 4)
        self.assertIn("Blob A is here.", self.battle(gb))
        for _ in range(20):  # half of the tries succeed
            seen = self.battle(gb, "right", "down", "down", "a")
            if not gb.memory[0xFF40] & 0x20:
                break
        self.assertIn("Name leaves.", seen)
        machine.model.step("right")
        gb.tick(60, False)
        machine.check(self)  # everything is back

    def test_music(self):
        machine = self.start(fixture.build(), sound=True)
        gb = machine.gb
        frames = []  # NR12, NR32, NR42 and NR43 after each frame

        def listen(count):
            del frames[:]
            for _ in range(count):
                gb.tick(1, False)
                frames.append([gb.memory[a] for a in (0xFF12, 0xFF1C, 0xFF21, 0xFF22)])

        def check_first_song():
            pulse = [f[0] >> 4 for f in frames]
            start = pulse.index(8, 1) - 1
            level = fixture.ENVELOPE + (5,) * 11 + (0,) * 17
            self.assertEqual(pulse[start + 1:start + 33], list(level), frames)
            self.assertEqual(pulse[start + 33:start + 65], list(level))
            # The triangle: 15 frames of 16, then 8 of 8, then a rest.
            on = [f[1] >> 5 & 3 for f in frames][start:start + 32]
            self.assertEqual(on, [1] * 15 + [0] + [1] * 8 + [0] * 8)
            # Drums: a sample and a plain hit, twice.
            drums = [tuple(f[2:]) for f in frames][start:start + 32]
            kick = [(0xF8, 0x6F), (0xA8, 0x57)]
            self.assertEqual(drums[:2] + drums[16:18], kick * 2)
            self.assertEqual(drums[8:16], [(0xC8, 0x17)] * 8)

        listen(100)
        check_first_song()
        self.assertEqual(gb.memory[0xFF11] >> 6, 2)  # duty
        gb.button("a", 4)  # a message
        gb.tick(200, False)  # typed, with a sound for its letters
        listen(100)
        self.assertTrue(gb.memory[0xFF40] & 0x20)
        check_first_song()
        gb.button("a", 4)
        gb.tick(100, False)
        gb.button("a", 4)
        gb.tick(40, False)
        gb.button("select", 5)  # the town map
        gb.tick(60, False)
        listen(100)
        check_first_song()
        gb.button("b", 5)
        gb.tick(90, False)

        for _ in range(3):  # through the door, to the other song
            machine.press("right")
        machine.check(self)
        self.assertEqual(gb.memory[0xFF12] >> 4, 0)
        self.assertEqual(gb.memory[0xFF17] >> 4, 7)  # its only note lasts 128 frames
        rises, samples, last = 0, 0, 1
        for _ in range(10):
            gb.tick(1, False)
            for value in gb.sound.ndarray[:, 0]:
                rises += value > 0 and not last
                last = value
                samples += 1
        self.assertAlmostEqual(rises * 48000 / samples, 440, delta=8)
        gb.tick(60, False)
        self.assertEqual(gb.memory[0xFF17] >> 4, 0)  # the song has ended
        machine.check(self)

    def test_learned_melodies(self):
        rom = fixture.build()
        prg, statue = bytearray(rom.prg), 0x20140
        script = bytes((0x0A, 12, 0x10, 0xF7, 0x10, 0xF5, 0x5A, 1, 0))  # 1 and 3, then song 1
        prg[statue + 6:statue + 6 + len(script)] = script
        gb = self.start(dataclasses.replace(rom, prg=bytes(prg)), actors=True, sound=True).gb
        self.answer(gb, "left")
        gb.button("a", 4)
        on = ""
        for _ in range(140):
            gb.tick(1, False)
            on += "-#"[gb.memory[0xFF1C] >> 5 & 3 > 0]
        missing = "#" * 8 + "-" * 8
        self.assertIn("-" + ("####" + missing) * 2 + missing * 4 + "-" * 8, on)

    def heard(self, gb, frames=60, key=None):
        """The effects of the next frames: numbers on pulse 1 and on noise, in turn.

        fixture.py's effects are as loud as their number. Only they use duty 3 and noise
        that fast."""
        out, before = [], [0, 0]
        for i in range(frames):
            if key and i < 5:
                (gb.button_press if i < 4 else gb.button_release)(key)
            gb.tick(1, False)
            now = [gb.memory[0xFF12] >> 4 if gb.memory[0xFF11] >> 6 == 3 else 0,
                   gb.memory[0xFF21] >> 4 if gb.memory[0xFF22] < 16 else 0]
            for kind, (number, last) in enumerate(zip(now, before)):
                name = "pn"[kind] + str(number)
                if number and number != last and name not in out[-1:]:
                    out.append(name)
            before = now
        return out

    def test_window_sounds(self):
        gb = self.start(fixture.build(), actors=True, sound=True).gb
        self.assertEqual(self.heard(gb, 120), [])
        press, move, letter, open_, receive = "p5", "p13", "p14", "p10", "p6"
        self.assertEqual(self.heard(gb, 90, "a"), [press, letter, open_])  # a gift
        self.assertEqual(self.heard(gb, 120, "a"), [press, letter])
        self.assertEqual(self.heard(gb, 120, "a"), [press, letter, receive])
        self.assertEqual(self.heard(gb, 60, "a"), [])  # closes it
        self.answer(gb, "left")
        self.assertEqual(self.heard(gb, 150, "a"), [press, letter])
        self.assertEqual(self.heard(gb, 30, "left"), [])  # is there already
        self.assertEqual(self.heard(gb, 30, "right"), [move])
        self.assertEqual(self.heard(gb, 100, "a"), [press, letter])
        self.answer(gb, "a")

        self.assertEqual(self.heard(gb, 60, "start"), [press])
        self.assertEqual(self.heard(gb, 30, "up"), [])
        self.assertEqual(self.heard(gb, 30, "down"), [move])
        self.assertEqual(self.heard(gb, 60, "b"), [press])

    def test_equip_and_heal_sounds(self):
        gb = self.start(fixture.build(), actors=True, sound=True, bag=(fixture.SOUP,)).gb
        self.answer(gb, "start", "a", "a")
        self.assertEqual(self.heard(gb, 90, "a"), ["p5", "p14", "p7"])
        self.assertEqual(self.heard(gb, 150, "a"), ["p5", "p14"])

    def test_script_sounds(self):
        # Healing, which a button's sound doesn't cut short but the cursor's does.
        for second, expected in ((5, ["p7"]), (13, ["p7", "p13"])):
            rom = fixture.build()
            prg, statue = bytearray(rom.prg), 0x20140
            script = bytes((0x0A, 0, 0x5C, 7, 0x04, 2, 0x5C, second, 0x04, 20, 0x5B, 4,
                            0x04, 20, 0x08, 7, 0, 0))
            prg[statue + 6:statue + 6 + len(script)] = script
            gb = self.start(dataclasses.replace(rom, prg=bytes(prg)), actors=True, sound=True).gb
            self.answer(gb, "left")
            self.assertEqual(self.heard(gb, 120, "a"), ["p5", *expected, "n4", "p14"])

    def test_battle_sounds(self):
        rom = fights.with_statue(fixture.build(), fights.BLOBS)
        gb = self.start(rom, actors=True, sound=True).gb
        self.answer(gb, "left")
        gb.button("a", 4)
        self.battle(gb)
        self.assertEqual(self.heard(gb, 30, "right"), ["p13"])
        self.assertEqual(self.heard(gb, 30, "left"), ["p13"])
        gb.button("a", 4)
        gb.tick(20, False)
        heard = self.heard(gb, 500, "a")
        attack, hit, struck = (("np"[kind] + str(number)) for kind, number in (
            fights.CUES[cue] for cue in (fights.ATTACK, fights.HIT, fights.STRUCK)))
        self.assertIn(attack, heard)
        after = heard[heard.index(attack):]
        self.assertIn("p2", after)  # the script's own, on both pulse channels
        self.assertIn(hit, after)
        self.assertIn(struck, heard)

    @unittest.skipUnless(os.environ.get("EARTHLING_ROM"), "EARTHLING_ROM not set")
    def test_real_world_random_walk(self):
        rom = ines.parse(Path(os.environ["EARTHLING_ROM"]).read_bytes())
        world.check_supported(rom)
        machine = self.start(fights.peaceful(rom))
        chooser = random.Random(int(os.environ.get("EARTHLING_SEED", "1")))
        key, doors, diagonal, places = "left", 0, 0, set()
        machine.check(self)
        for _ in range(400):
            if chooser.random() < 0.3:
                key = chooser.choice([*STEPS, *DIAGONALS])
            before = machine.model.x, machine.model.y
            doors += machine.press(key)
            diagonal += key in DIAGONALS and before != (machine.model.x, machine.model.y)
            places.add((machine.model.x, machine.model.y))
            machine.check(self)
        print(f"\nwalked {len(places)} distinct cells, {doors} doors, {diagonal} steps at an angle")


if __name__ == "__main__":
    unittest.main()
