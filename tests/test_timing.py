"""Video memory and colours may only change while a real Game Boy Color lets them. PyBoy
lets them always, so this looks at the display each time the engine is about to."""
import tempfile
import unittest

from earthling import pack
from tests import fights, fixture, test_engine

LCDC, STAT, LINE = 0xFF40, 0xFF41, 0xFF44
# Machine code: ldh (n), a. GBDK's own way to set colours waits, then writes to (c).
DMA, COLOUR = b"\xE0\x55", b"\xE0\x69"
GBDK_COLOUR = bytes.fromhex("F041 E602 20FA 2A E2")
FIRST_BLANK, LINES = 144, 154
DMA_LINES = 5  # for 64 tiles, at either CPU speed
BUSY = 3       # the mode in which the display reads colours and tiles


@unittest.skipUnless(test_engine.PyBoy and test_engine.LCC, "needs pyboy and GBDK")
class TimingTest(unittest.TestCase):
    def watch(self, gb, code):
        """Calls look() before each of these instructions. Returns what it collects."""
        seen = {kind: set() for kind in (DMA, COLOUR, GBDK_COLOUR)}

        def look(kind):
            if gb.memory[LCDC] & 0x80:
                seen[kind].add((gb.memory[LINE], gb.memory[STAT] & 3))
        for bank in (0, *pack.CODE_BANKS[1:]):
            data = code[bank * pack.BANK:(bank + 1) * pack.BANK]
            for kind in seen:
                at = data.find(kind)
                while at >= 0:
                    gb.hook_register(bank, at + len(kind) - (1 if kind == GBDK_COLOUR else 2)
                                     + (pack.BANK if bank else 0), look, kind)
                    at = data.find(kind, at + 1)
        return seen

    def check(self, seen, *kinds):
        for kind in kinds:
            self.assertTrue(seen[kind], kind)
        for line, _ in seen[DMA]:
            self.assertIn(line, range(FIRST_BLANK, LINES - DMA_LINES))
        for kind in (COLOUR, GBDK_COLOUR):
            self.assertNotIn(BUSY, {mode for _, mode in seen[kind]})

    def start(self, rom, **options):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        gb = test_engine.Machine(rom, folder.name, actors=True, **options).gb
        self.addCleanup(lambda: gb.stop(save=False))
        return gb, self.watch(gb, test_engine.engine())

    def play(self, gb, *keys):
        for key in keys:
            gb.button(key, 4)
            gb.tick(120, False)

    def test_world(self):
        gb, seen = self.start(fixture.build())
        self.play(gb, "right", "right", "right")  # through the door
        self.check(seen, DMA, COLOUR, GBDK_COLOUR)
        x, y = fixture.WARPER
        gb, seen = self.start(fixture.build(), start=(x, y + 1))
        self.play(gb, "up", "a")
        gb.tick(900, False)
        self.check(seen, DMA, COLOUR, GBDK_COLOUR)

    def test_title(self):
        gb, seen = self.start(fixture.build(), title=True)
        self.play(gb, "a", "a", "a", "a", "a", "start")
        self.check(seen, GBDK_COLOUR)

    def test_background(self):
        gb, seen = self.start(fights.with_statue(fixture.build(), fights.BLOBS))
        self.play(gb, "start", *["down"] * 4, "a", "up", "right", "right", "a", "b", "b", "left")
        gb.button("a", 4)
        seen[DMA].clear()
        gb.tick(900, False)
        self.assertTrue(gb.memory[0xFF40] & 0x20)
        self.play(gb, "a", "a", "a")
        self.check(seen, DMA, GBDK_COLOUR)

    def test_battle(self):
        gb, seen = self.start(fights.with_statue(fixture.build(), fights.EASY_LAST))
        self.play(gb, "left")
        gb.button("a", 4)
        gb.tick(1000, False)
        self.play(gb, *"a" * 30)
        gb.tick(2500, False)  # what comes after the last battle
        self.check(seen, DMA, COLOUR, GBDK_COLOUR)
