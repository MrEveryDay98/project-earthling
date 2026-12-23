import io
import unittest
import zipfile
from unittest import mock

from earthling import convert, ines, pack, page, world
from tests import fixture


def nes(rom):
    return (b"NES\x1a" + bytes((len(rom.prg) // 0x4000, len(rom.chr) // 0x2000, 0x40)).ljust(12, b"\0")
            + rom.prg + rom.chr)


def zipped(**files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            archive.writestr(name, data)
    return out.getvalue()


class PageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = fixture.build()
        cls.rom = nes(cls.source)
        cls.other = cls.rom[:-1] + bytes((cls.rom[-1] ^ 1,))

    def setUp(self):
        self.enterContext(mock.patch.dict(world.SUPPORTED, {self.source.sha1: "the fixture"}, clear=True))

    def refused(self, data, words):
        with self.assertRaisesRegex(ines.RomError, words):
            page.identify(data)

    def test_finds_the_game(self):
        self.assertEqual(page.identify(self.rom), self.rom)
        self.assertEqual(page.identify(zipped(readme=b"hello", other=self.other, game=self.rom)), self.rom)

    def test_says_what_is_wrong(self):
        self.refused(self.other, "not the one that is needed: the fixture")
        self.refused(self.rom[:-1], "not the one that is needed")
        self.refused(zipped(game=self.other), "not the one that is needed")
        self.refused(zipped(readme=b"hello"), "no NES ROM in this zip")
        self.refused(zipped(game=self.rom)[:-30], "can't be read")
        self.refused(b"7z\xbc\xaf\x27\x1c", "Only zip files")
        self.refused(b"", "isn't an NES ROM")
        self.refused(bytes(page.LARGEST + 1), "too big")
        locked = bytearray(zipped(game=self.rom))
        locked[locked.rfind(b"PK\1\2") + 8] |= 1
        self.refused(bytes(locked), "password")

    def test_builds_what_the_command_builds(self):
        engine = bytes(pack.PACK_BANK * pack.BANK)
        for soft in False, True:
            told = []
            rom = page.make(self.rom, engine, soft, lambda *told_: told.append(told_))
            self.assertEqual(rom, pack.link(engine, pack.build(convert.assets(self.source, soft))))
            self.assertEqual([share for share, _ in told], sorted(share for share, _ in told))
            self.assertEqual(len(told), 1 + len(page.STEPS))


if __name__ == "__main__":
    unittest.main()
