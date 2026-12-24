# Source ROM formats: map, doors, player

Offsets are into PRG (add 16 for the iNES header) for the dump with SHA-1
`8e9bd7f4d3999c973c1f2c28a995311267586c87`. PRG banks are 8 KiB, `*` marks a
field whose unused upper bits belong to another table and must be masked.

## World

The world is 1024x1024 metatiles (16x16 px) and wraps. Coordinates are 16-bit
with 64 units per metatile, so `metatile = value >> 6`; the low 6 bits often
carry unrelated data. Three grids overlay it:

| Grid | Cell size | Location |
|---|---|---|
| Blocks | 4x4 metatiles | bank `(y >> 7) * 2`, offset `(y >> 2 & 31) * 256 + (x >> 2)` |
| Sectors | 16x16 metatiles | bank `(y >> 7) * 2 + 1`, offset `0x1800 + (y >> 4 & 7) * 256 + (x >> 4) * 4` |

`y >> 7 == 0` is unused by the map; that space holds text.

**Block byte:** bit 7: the byte is an index (low 6 bits) into the save state,
which supplies the real value. Two blocks are like that, with 1B and 1E: a way
into a cave and a stretch of railway, both blocked in a new game until a script
stores another block number there. The picture shows it when that place is next
drawn. Bit 6: use the sector's second tileset. Bits 0-5:
block number.

**Sector (4 bytes*, 6 bits each):** area/palette, object list (and with it the
sprite CHR bank), first CHR bank, second CHR bank (1 KiB each). Sectors of another area than the
player's are drawn as the area's fill block.

## Tilesets

CHR bank `c` (0-31) uses PRG bank `(c >> 1) | 1`, slot `s = c & 3`:

| Offset in bank | Content |
|---|---|
| `s * 0x400` | 64 blocks x 16 metatile numbers, row-major |
| `0x1000 + s * 0x400` | same index, bits 6-7*: palette of that metatile |
| `0x1000 + s * 0x200` | 128 metatiles x 4 tiles*, row-major, 6 bits |

Bit 7 of a metatile number selects the sector's *other* tileset. Tiles 0-63 come
from the first CHR bank and 64-127 from the second.

Collision is at `0x28000 + c * 0x80`, one byte per metatile. Bits 0-3 each block
one quadrant, bit 4 blocks the metatile, bit 5 extends quadrant blocking to
sideways movement. See `blocked()` in `engine/world.c` for the exact tests. Bits
6-7 are not decoded.

## Areas

`0x29000 + area * 16`: four NES background palettes. Bytes 12 and 14 are the
fill tileset and fill block instead, replaced by colours `$0F` and `$30` on
load. No area has colours with bit 7 set.

## Objects and doors

Banks `0x10`, `0x11` and `0x12` each start with a table of pointers (CPU
`$8000` base) to object lists: 26 + 17 + 21 = 64. A list is a zero-terminated
array of record pointers. Records start with u16 x, u16 y; the low 6 bits of x
are the type. Types 1, 3 and 4 are doors:

| Offset | Content |
|---|---|
| 0 | x, type |
| 2 | y, required facing |
| 4 | destination x, low 6 bits: song to play on arrival, 0 to keep the current one |
| 6 | destination y, low 3 bits: facing (0 up, 2 right, 4 down, 6 left) |

A door of type 1 or 3 is solid. It opens for a player who walks against it in the
required facing, and does nothing from other sides or for diagonal steps. Type 3 also
makes noise 8. Type 4 lets the player step onto it from any side, at an angle too, and
then takes them away, as if from there. Doors have no lock: the story keeps ways shut
with people and with the two blocks above. The port opens type 4 without the step.

After any warp, a key held for the direction opposite to the new facing does nothing until
it is released or another one is pressed, or stairs would lead back and forth. A second
key, for a diagonal, is enough. **[run]**

## Player and new game

- `0x31E00`: 64-byte save state template. Offset 4: camera x, y; the player
  stands 8 metatiles right of and 7 below it.
- `0x2A000`: sprite frames, 4 bytes each: layout pointer (CPU `$8000` base),
  tile offset, palette selectors (4 x 2 bits). The player uses the first 8:
  up, right, down, left, two steps each. A layout is four sprites of dx, dy,
  flags, tile. Flags: bits 0-1 pick the palette selector, bit 4 adds the tile
  offset, bits 6-7 flip.
- `0x3CF9C`: sprite palettes. Player tiles: CHR banks `0x60-0x61`.

## How this was checked

Tiles, collision and doors were compared with the original game running in an
emulator: every metatile on the first screen, about 1000 random movement
attempts there, and 8 randomly chosen doors. Later also 5 doors, each from the
right side and from others, and both blocks before and after they change.
