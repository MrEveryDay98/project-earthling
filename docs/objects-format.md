# Map object format

People, signs, gift boxes and triggers. `earthling/objects.py` decodes them;
doors are decoded by `world.py`. Offsets are into PRG. Applies to the dump
listed in `world.SUPPORTED`.

Each statement is marked by how it was established:

- **[run]** checked in the running game under emulation
- **[code]** read from the disassembly, not separately observed
- **[?]** unverified

## Lists

PRG banks 0x10, 0x11 and 0x12, mapped at 0x8000, hold 26, 17 and 21 lists. Each
bank starts with u16 pointers to its lists; a list is u16 pointers to records,
ended by 0. The list for a place is the low 6 bits of its sector's byte 1.
**[run]**

A list has at most 39 records; the game has 40 slots, and a record's index in
the list is its slot. A script can address another object by that index. **[code]**

Records have no length field. Their extent is the header plus everything
reachable in the script (see Coverage).

## Record

| Offset | Size | Contents |
|---|---|---|
| 0 | u16 | bits 0-5 type, bits 6-15 X in metatiles |
| 2 | u16 | bits 0-2 facing, bits 6-15 Y in metatiles |
| 4 | u16 | types with sprites: frame pointer into bank 0x15 (at 0x8000) |
| 4 or 6 | | script; the start offset comes from the type's attributes |

Facing counts clockwise from up: 0 up, 2 right, 4 down, 6 left. **[run]**

Gift boxes (type 0x20) are always 8 bytes and have no script **[run]**:

| Offset | Contents |
|---|---|
| 6 | bits 0-6 item (0 = empty), bit 7 = bit 8 of the opened-flag number |
| 7 | bits 0-7 of the opened-flag number |

Opened flags are bits at 0x7620 + number / 8, most significant bit first.

## Types

A 4-byte entry per type at 0x3E105: u16 handler address minus 1, sprite count,
attributes. **[run]** for sprite count and the solid and talk bits.

| Attribute bits | Meaning |
|---|---|
| 0-3 | offset of the script in the record **[run]** |
| 4 | drawn in front of other sprites **[code]** |
| 5 | turns to face the player when talked to **[run]**, type 0x10 only |
| 6 | answers talk, check and contact through its script **[run]** |
| 7 | solid **[run]** |

Where present objects share a position, only the one last in the list counts
**[run]**. A solid object blocks the player; the player can walk onto any other **[run]**.
Wanderers are stopped by every object, solid or not **[code]**.

| Type | Drawn | Solid | Handler |
|---|---|---|---|
| 0x10 | yes | yes | stands still |
| 0x11 | yes | yes | 1 tick in 8, steps in a random direction |
| 0x12, 0x22 | yes | yes | 1 tick in 2, steps in a random direction |
| 0x13 | yes | yes | 1 tick in 2, faces a random direction |
| 0x14-0x17 | yes | yes | as 0x10, 0x11, 0x12, 0x13, but conditional |
| 0x18 | no | yes | does nothing |
| 0x19, 0x25 | yes | yes | does nothing |
| 0x1A, 0x23, 0x24 | yes | no | does nothing |
| 0x1B | no | no | does nothing |
| 0x1C-0x1F | as 0x18-0x1B | as 0x18-0x1B | as 0x18-0x1B, but conditional |
| 0x20 | yes | yes | gift box; frame 1 once opened |
| 0x21 | yes | yes | conditional; 1 tick in 16, trembles by a pixel |
| 0x26 | yes | yes | runs off screen two metatiles at a time; not placed on any map |
| 0x27 | yes | yes | conditional; 1 tick in 4 steps, otherwise trembles |
| 0x28 | yes | no | conditional; animated, loads CHR bank 0x74 |
| 0x29, 0x2A | no | no | sets, clears the event flag at offset 4; script at 5 |
| 0x2B | yes | yes | conditional; loads CHR bank 0x72 |
| 0x2C | yes | no | conditional; loads CHR bank 0x74 |
| 0x2D | yes | no | conditional |

A tick is 16 frames, the time of one player step. **[run]** Handlers run only
while the object is on or near the screen. **[code]** Measured over 375 ticks
each, 0x11 stepped 47 times and 0x12 139 times (some tries are blocked). A
wanderer never enters a sector with another object list, solid terrain or
another object, and never leaves the screen by walking. **[code]**

The walking test compared each placed type with the object present and removed,
79 objects in all. It covered every placed type except 0x25, whose only object
could not be approached over free ground. Types 0x16, 0x17, 0x26 and 0x2A are
not placed on any map and are known from code only.

## Conditional objects

A conditional type reads the first instruction of its script every tick:

- `05 flag`: hidden while the flag is set
- `06 flag`: hidden while the flag is clear
- anything else: always present

Every placed object of a conditional type starts with one of the two, and no
object of any other type does. A hidden object is neither drawn nor solid. Event
flags are bits at 0x7600 + flag / 8, most significant bit first; all are clear
in a new game. **[run]**

## Sprites

The frame pointer addresses 4-byte frame entries: u16 layout pointer (bank
0x15), tile offset, palette selector. The layout has 4 bytes per hardware
sprite, `dx, dy, flags, tile`, for as many sprites as the type's sprite count:

- flags bits 0-1 pick a 2-bit field of the palette selector: the sprite palette
- flags bit 4 adds the tile offset to the tile
- flags bits 5-7 are the NES priority, X flip and Y flip bits
- the sprite's top left is at `16X - 24 + dx`, `16Y - 40 + dy` in map pixels

0x10-0x17, 0x22, 0x28, 0x2B and 0x2C have two frames per facing. The offset of a
facing's first frame is the byte at 0x3EBF1 + facing * 8. The second is used
while stepping. Other types only use the first entry (gift boxes: two). **[run]**

The four sprite palettes at 0x3CF9C apply everywhere. **[run]**

Tiles 0-127 are in CHR bank 0x60, the player's. Tiles 128-255 are in the bank
given per object list at 0x3D634 (1 KiB units, 2 KiB used). 0 means "keep the
bank already loaded"; in such lists every object either uses only tiles 0-127
or has a type that loads its own bank. **[run]**

## Script

Instructions are an opcode and operands. Jump targets are one byte, the offset
from the start of the record, and are the last operand. Text operands are u16
text numbers. Lengths are `objects.OPCODE_SIZES`. **T** below is a jump target,
taken when the condition does *not* hold unless noted.

The game runs the whole script for each event; event instructions skip the
parts for other events:

| Opcode | Event |
|---|---|
| 0A T | talk **[run]** |
| 0B T | check **[run]** |
| 0C psi T | PSI used on the object **[code]** |
| 0D item T | item used on the object **[code]** |
| 34 T | **[?]** never raised in the code read so far |
| 35 T | the player walked into it **[run]** |
| 40 T | triggered by another script (3F) or by a script that ended with one pending **[code]** |

The other opcodes are all **[code]**: lengths are confirmed by Coverage, effects
are only as read. "Selected" means the character, item or number a previous
instruction chose.

| Opcode | Bytes | Effect |
|---|---|---|
| 00 | 1 | end |
| 01 T | 2 | jump |
| 02 ptr16 offset | 4 | call: run the script at that record and offset, same bank |
| 03 | 1 | return |
| 04 n | 2 | wait n frames; flashes the palette while some music plays |
| 05, 06 flag | 2 | presence condition; no effect when executed |
| 08 text16 | 3 | show text |
| 09 T | 2 | yes/no question; T on no |
| 0F | 1 | restart the game |
| 10, 11 flag | 2 | set, clear an event flag |
| 12 flag T | 3 | T if the flag is clear |
| 13, 14, 15 n | 2 | decrement, increment, zero counter n (0x7660 + n) |
| 16 n value T | 4 | T if counter n is below the value |
| 17 n value | 3 | store a byte in the save state at 0x7400 + n |
| 18 T | 2 | choose a character; T on cancel |
| 19 n | 2 | select character n |
| 1A n T | 3 | is the selected character n |
| 1B T | 2 | T if no money was earned since the last report |
| 1C T | 2 | enter a number; T on cancel |
| 1D n16 | 3 | select a number |
| 1E n16 T | 4 | T if the number is below n16 |
| 1F | 1 | show cash |
| 20, 21 T | 2 | choose an item from the bag, from storage; T on cancel |
| 22 item x4 T | 6 | shop menu; T on cancel |
| 23, 24 item T | 3 | is the item in the selected bag, in storage; selects it |
| 25 item | 2 | select an item, and its price as the number **[run]** |
| 26 item T | 3 | is it the selected item |
| 27 item T | 3 | does anyone in the party carry it; selects the carrier |
| 28, 29 T | 2 | add, take the number from cash; T on overflow, shortage |
| 2A, 2B T | 2 | the same for the bank account |
| 2C T | 2 | remove the selected item; T if it may not be sold |
| 2D, 2E T | 2 | give, take the selected item; T if full, absent |
| 2F, 30 T | 2 | the same for storage |
| 31 n T | 3 | select the nth item in the bag; T if none |
| 32 n | 2 | multiply the number by n percent |
| 33 n T | 3 | is character n in the party |
| 36 T | 2 | is the player facing the object's recorded facing |
| 37 text16 T1 T2 | 5 | two-way choice; T1 on the second, T2 on cancel |
| 38, 39 T | 2 | does the party, storage hold any item |
| 3A n T | 3 | select the nth party member; T if none |
| 3B type | 2 | turn the object into another type |
| 3C n | 2 | write 0x000E **[?]** |
| 3D x16 y16 | 5 | move the player, packed like a door destination |
| 3E ptr16 | 3 | walk a path, then continue with the next instruction |
| 3F n | 2 | trigger object n of the list |
| 41 | 1 | return to the last save point |
| 42, 43 n T | 3 | character n joins, leaves; T on failure |
| 44 n | 2 | start battle n, then continue |
| 45 | 1 | multiply the number by the able party members |
| 46-4B, 4D | 2, except 4A and 4D: 1 | vehicles and other forced movement **[?]** |
| 4C n | 2 | change the travel state **[?]** |
| 4E | 1 | store the party's saved data **[?]** |
| 4F T | 2 | is the object at its original position |
| 50, 60 T | 2 | T if HP, PP is below the maximum |
| 51, 61 n | 2 | restore n HP, PP |
| 52 mask T | 3 | T if the character has any of these conditions |
| 53, 59 mask | 2 | keep only, add conditions |
| 54 n T | 3 | T if the level is below n |
| 55 | 1 | rest: restore the party |
| 57 | 1 | save: sets the return point and selects experience to next level |
| 58 | 1 | select the cash as the number |
| 5A n | 2 | change the map's music |
| 5B, 5C, 5D n | 2 | play a sound on 0x07F0, 0x07F1, 0x07F3 |
| 62, 63 T | 2 | put aside, recall one item |
| 65 T | 2 | T unless all eight bits at 0x761E are set |
| 56, 5F, 64, 66-6B | 1 | special scenes **[?]** |
| 07, 0E, 5E | 1 | unused: the handler loops forever |

### Paths (3E)

Pairs of `command, ticks`, ended by a byte below 0x10: 0 restores the object's
normal behaviour, other values leave it standing. Command bits: 0-2 direction,
3 keep the facing, 5 visible (clear = not drawn), 7 stay in place. **[code]**
Bit 6 affects the player's following movement **[?]**.

### In the port

`engine/script.c` runs this bytecode as it is. A script ends at the first opcode
it does not support: 3B, 3C, 3E, 41-44, 46-4E, 59, 5F, 62-64 and
66-6B. These differ from the source:

- 50, 52, 54, 60: everybody is at full strength, healthy and at level 1.
- 1F, 51, 53, 55, 61: no visible effect. 5B-5D: silent. 17: ignored.
- 57: gives the experience needed for level 2, as nobody has gained any.
- 0C, 0D: never raised, as there is no menu to use PSI or items from.
- 09, 37: B counts as "no" and "cancel".

One button both talks and checks: the check event follows if talking brought up
no text.

### Items

128 entries of 8 bytes at PRG 0x1800, decoded by `items.py`: u16 name address
(PRG bank 0 at 0x8000, ended by 0, at most 11 characters), flags, three bytes
used in battle and by the item's effect, u16 price. Flag bit 7 marks items that
cannot be sold.

## Coverage

Decoding every header, every script from its start through all jumps and calls,
every path, and every 8-byte door and gift box accounts for all of the three
banks except four gaps of 1-4 bytes and the ends of the banks. Those are filled
with 0xFF, except that 0x25DE6 starts 12 pointers to command, value data that no
object list refers to. Its use is unknown **[?]**.
No two items overlap, so the instruction lengths are right for every opcode the
maps use. Not used by any map, so known from code only: 07, 0E, 24, 34, 5D, 5E
and 6B.

A few failure targets point outside any instruction (offset 0, or past the end
of the record) on instructions that cannot fail there. A decoder must not
follow them blindly.

## Runtime struct

40 slots of 32 bytes at 0x6800, after the four party members at 0x6780. **[run]**
for all but the last three rows.

| Offset | Contents |
|---|---|
| 0 | type; bit 7 = hidden or off screen; 0 = empty |
| 1 | object list |
| 2-3 | record address |
| 4-7 | position, as in the record without the low bits |
| 8 | sprite count; bit 6 = animating |
| 0x0C-0x0D | step direction this tick |
| 0x0E-0x0F | current frame entry |
| 0x14 | type attributes |
| 0x15 | facing |
| 0x16-0x17 | frame pointer |
| 0x11-0x13 | its cell in the object map used for collision **[code]** |
| 0x19-0x1A | path command, ticks left **[code]** |
| 0x1C-0x1F | script resume offset, real type, path address **[code]** |
