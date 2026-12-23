"""What the web page (web/) asks of the converter. The words of a RomError are shown to the player."""
import io
import zipfile
import zlib

from . import convert, ines, pack, world

LARGEST = 32 << 20

# After the first asset of a type: the share of the work that is done, and what follows.
STEPS = {
    pack.BATTLE: (0.1, "Converting the battles and the script"),
    pack.TEXT: (0.2, "Converting the music"),
    pack.MUSIC: (0.45, "Converting the sound effects"),
    pack.SOUNDS: (0.97, "Putting the ROM together"),
}


def _unzip(data):
    """The NES files in a zip file."""
    found = []
    try:
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            for entry in archive.infolist():
                if entry.flag_bits & 1:
                    raise ines.RomError("This zip file has a password. Unpack it, then add the ROM.")
                if entry.file_size > LARGEST:
                    continue
                with archive.open(entry) as file:
                    if file.read(4) == b"NES\x1a":
                        found.append(b"NES\x1a" + file.read(LARGEST))
    except (zipfile.BadZipFile, NotImplementedError, EOFError, OSError, zlib.error):
        raise ines.RomError("This zip file can't be read. Unpack it, then add the ROM.") from None
    if not found:
        raise ines.RomError("There is no NES ROM in this zip file.")
    return found


def _check(data):
    try:
        rom = ines.parse(data)
        ines.check_supported(rom)
        world.check_supported(rom)
    except ines.RomError:
        raise ines.RomError("This is an NES ROM, but not the one that is needed: "
                            f"{', '.join(world.SUPPORTED.values())}.") from None
    return data


def identify(data):
    """The game's ROM in a file that the player added, itself a ROM or a zip file."""
    if len(data) > LARGEST:
        raise ines.RomError("This file is too big to be the game.")
    if data[:4] == b"NES\x1a":
        return _check(data)
    if data[:2] == b"PK":
        error = None
        for rom in _unzip(data):
            try:
                return _check(rom)
            except ines.RomError as wrong:
                error = wrong
        raise error
    if data[:6] == b"7z\xbc\xaf\x27\x1c" or data[:4] == b"Rar!":
        raise ines.RomError("Only zip files can be opened here. Unpack this one, then add the ROM.")
    raise ines.RomError("This isn't an NES ROM.")


def make(data, engine, soft_flashes, tell):
    """The Game Boy Color ROM. tell(share done, what is being done) is called on the way."""
    tell(0, "Converting the maps and the people")
    assets, seen = [], set()
    for asset in convert.assets(ines.parse(data), soft_flashes):
        assets.append(asset)
        if asset[0] in STEPS and asset[0] not in seen:
            seen.add(asset[0])
            tell(*STEPS[asset[0]])
    return pack.link(engine, pack.build(assets))
