"""Asset pack: ROM banks appended to the compiled engine.

Bank PACK_BANK starts with "ELPK", version, entry count, then 8-byte entries:
type, id, bank (LE16), address (LE16), length (LE16). Blobs never cross a bank.
Keep in sync with engine/pack.h.
"""
import struct

BANK = 0x4000
PACK_BANK = 16
CODE_BANKS = 0, 2, 4, 6, 8, 10, 12  # "#pragma bank" in the engine
VERSION = 1
MAX_ENTRIES = 255

ALIGN = 16  # required by the GBC's VRAM DMA

(CHR, REGION, TILESET, AREA, DOORS, PLAYER, START, TEXT_INDEX,
 TEXT, ACTORS, FRAMES, SCRIPTS, ITEMS, MUSIC, CHARACTERS, RULES,
 PICTURE, NAMES) = range(1, 19)
BATTLE = 19
BACKGROUNDS = 20
SOUNDS = 32


def build(assets):
    """assets: iterable of (type, id, bytes). Returns whole banks."""
    assets = list(assets)
    if len(assets) > MAX_ENTRIES:
        raise ValueError(f"too many assets ({len(assets)})")
    if len({a[:2] for a in assets}) != len(assets):
        raise ValueError("duplicate asset type/id")
    directory = bytearray(b"ELPK" + bytes([VERSION, len(assets)]))
    banks = [bytearray(-(-(6 + 8 * len(assets)) // ALIGN) * ALIGN)]
    for kind, ident, blob in assets:
        if not 0 < len(blob) <= BANK:
            raise ValueError(f"asset {kind}/{ident} has bad size {len(blob)}")
        for index, bank in enumerate(banks):
            if len(bank) + len(blob) <= BANK:
                break
        else:
            index, bank = len(banks), bytearray()
            banks.append(bank)
        directory += struct.pack("<BBHHH", kind, ident, PACK_BANK + index,
                                 0x4000 + len(bank), len(blob))
        bank += blob
        bank += bytes(-len(bank) % ALIGN)
    banks[0][:len(directory)] = directory
    return b"".join(bytes(b).ljust(BANK, b"\xff") for b in banks)


def link(engine, pack):
    """Append a pack to the engine image and repair the cartridge header."""
    if len(engine) != PACK_BANK * BANK:
        raise ValueError(f"engine must be exactly {PACK_BANK} banks")
    # Every other bank stays empty, so that code overflowing into it shows.
    for bank in CODE_BANKS:
        if len(set(engine[(bank + 1) * BANK:(bank + 2) * BANK])) != 1:
            raise ValueError(f"engine code overflowed bank {bank}")
    rom = bytearray(engine + pack)
    size, code = 0x8000, 0
    while size < len(rom):
        size, code = size * 2, code + 1
    # MBC5 allows 8 MiB, but banks from 256 on need a ninth bit that hardly any game used:
    # an EZ-Flash Junior showed the wrong ones.
    if code > 7:
        raise ValueError("ROM exceeds 4 MiB, which not every flash cartridge can show")
    rom = rom.ljust(size, b"\xff")
    rom[0x148] = code
    check = 0
    for b in rom[0x134:0x14D]:
        check = (check - b - 1) & 0xFF
    rom[0x14D] = check
    rom[0x14E:0x150] = b"\0\0"
    rom[0x14E:0x150] = (sum(rom) & 0xFFFF).to_bytes(2, "big")
    return bytes(rom)
