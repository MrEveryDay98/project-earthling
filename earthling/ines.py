"""iNES / NES 2.0 container parsing."""
import hashlib
from dataclasses import dataclass


class RomError(ValueError):
    pass


@dataclass(frozen=True)
class NesRom:
    prg: bytes
    chr: bytes
    mapper: int
    nes2: bool

    @property
    def sha1(self):
        """Hash of PRG+CHR only, so differing headers don't matter."""
        return hashlib.sha1(self.prg + self.chr).hexdigest()


def _size(lsb, msb, unit):
    if msb == 0xF:  # NES 2.0 exponent-multiplier form
        return (1 << (lsb >> 2)) * ((lsb & 3) * 2 + 1)
    return ((msb << 8) | lsb) * unit


def parse(data):
    if len(data) < 16 or data[:4] != b"NES\x1a":
        raise RomError("not an iNES file (missing NES header)")
    nes2 = data[7] & 0x0C == 0x08
    mapper = data[6] >> 4
    # Old dumping tools wrote text over bytes 7-15; byte 7 is junk in that case.
    if nes2 or not any(data[12:16]):
        mapper |= data[7] & 0xF0
    prg_msb = chr_msb = 0
    if nes2:
        mapper |= (data[8] & 0x0F) << 8
        prg_msb, chr_msb = data[9] & 0x0F, data[9] >> 4
    prg_size = _size(data[4], prg_msb, 0x4000)
    chr_size = _size(data[5], chr_msb, 0x2000)
    start = 16 + (512 if data[6] & 4 else 0)
    if len(data) < start + prg_size + chr_size:
        raise RomError(
            f"file is truncated: header promises {start + prg_size + chr_size} "
            f"bytes, found {len(data)}")
    prg = data[start:start + prg_size]
    chr_ = data[start + prg_size:start + prg_size + chr_size]
    return NesRom(prg, chr_, mapper, nes2)


def check_supported(rom):
    """Reject ROMs that cannot be the game: it uses MMC3 with CHR-ROM."""
    if rom.mapper != 4:
        raise RomError(f"expected mapper 4 (MMC3), found mapper {rom.mapper}")
    if not rom.chr or len(rom.chr) % 0x1000:
        raise RomError("expected CHR-ROM in whole 4 KiB pages")
