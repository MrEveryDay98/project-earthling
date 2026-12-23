"""Character records and the rules of the command menu. Notes: docs/menu-format.md."""
import struct

from .world import NEW_GAME_STATE, u16

CHARACTERS, COUNT, RECORD = 0x31E40, 7, 64
SPREAD = 0x3F37D  # how many percent an amount varies, for 128 random numbers
HOOK = 0x26803    # where one item takes the party, packed like the saved position
HERBS = NEW_GAME_STATE + 0x1F  # uses of the item that holds many
AREAS = NEW_GAME_STATE + 0x1C  # encounters of two areas, see battle-format.md
DEFEAT = 0x3D96F  # where the party wakes up, usually and in one story battle


def characters(prg):
    return prg[CHARACTERS:][:COUNT * RECORD]


def rules(prg):
    """Spread, destination (x, y, facing, song), herbs, areas, two more destinations."""
    def place(at):
        x, y = u16(prg, at), u16(prg, at + 2)
        return struct.pack("<2H2B", (x >> 6) + 8, (y >> 6) + 7, (y & 7) >> 1, x & 63)

    return (prg[SPREAD:][:128] + place(HOOK) + prg[HERBS:][:1] + prg[AREAS:][:2]
            + place(DEFEAT) + place(DEFEAT + 4))
