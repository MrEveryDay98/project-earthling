# Source ROM formats: text

For the dump named in [rom-format.md](rom-format.md). PRG offsets exclude the
iNES header, CHR offsets count from the start of CHR, and `$` marks CPU
addresses. Decoder: `earthling/text.py`.

## Script

| What | Where |
|---|---|
| Pointer table | PRG `0x30000`, 2000 entries of 3 bytes (bank `0x18`, `$8000`) |
| Script | CHR `0x20000`-`0x33652` |

Message `id` is at CHR `0x20000 + u24(PRG, 0x30000 + id * 3)`. Unused IDs hold
0, which is also the valid address of message 0; 1375 IDs are used. Several IDs
can share an address. No message crosses an 8 KiB boundary; the gaps are `0xFF`.

## Characters

A byte of `0x40` or more is drawn as that background tile. During dialogue tiles
`0x80`-`0xFF` come from CHR banks `0x7E` and `0x7F` (1 KiB each), so the glyph of
byte `b` is the 2bpp tile at CHR `0x1F000 + b * 16`.

- `0xC1`-`0xDA`, `0xE1`-`0xFA`: ASCII letters with bit 7 set.
- `0xB0`-`0xB9`: digits.
- `0xA0`-`0xAF`: space `! ? .. $ · " ' ( ) : ; , - . /`. This differs from
  ASCII, for example `0xA2` is the question mark.
- `0xC0`: bullet that opens a paragraph. The other lines start with a space.
- `0x97`-`0x9F`: nine tiles that form one picture, used in one message.
- `0xBA`: raised "00" of prices. `0xBB`-`0xBF`: Greek letters. `0xDB`-`0xDF`,
  `0xFB`-`0xFE`: window borders. `0xE0`, `0xFF`: arrows.
- `0x41`-`0x5A`, `0x61`-`0x7A`: bold letters. Not used in the script; battles
  append one to an enemy's name to tell duplicates apart.

## Control codes

Bytes below `0x40` go through a table at PRG `0x3C22C` (`$C22C`). The remaining
entries are kana, which the script never uses.

| Byte | Table value | Arguments | Meaning |
|---|---|---|---|
| `00` | 0 | | End of message |
| `01` | 1 | | Next line |
| `02` | 2 | | End of a battle message, see below |
| `03` | 3 | | At the start of a line: wait for a button |
| `20` | 4 | column, row | Move the cursor (absolute tile position) |
| `21` | 5 | u16 address | Insert the string at a CPU address; it can nest |
| `22` | 6 | character, count | Repeat a character |
| `23` | 7 | u16 address, size, width | Insert a little-endian number |
| `04` | 8 | u16 address | Continue at a CPU address (RAM strings only) |
| `05` | 9 | | Nothing (not used) |

A number's width 0 means "as many digits as needed", which is all the script
uses; otherwise it is right-aligned in that many columns. Size 0 inserts a
fixed-width string instead (not used).

`02` always follows `01 03`. The battle reader stops there. The dialogue reader
would run on into the next message, but the 22 messages that contain it are all
in the battle range.

### Addresses used by the script

| Address | Content |
|---|---|
| `$7478` + 64 n | Name of party record n (records at `$7440`, name at +`0x38`) |
| `$7420` | The player's own name, up to 16 characters |
| `$7689` | Favourite food |
| `$670A` | Name of the first party member |
| `$6D00`, `$6D20` | Names of the target and the user of an item |
| `$6D04`, `$6D24` | Item name |
| `$0580`, `$0588` | Battle: names of the acting and the target fighter |
| `$0590` | Battle: item name (string) or amount (u16) |
| `$002A` | Price or amount (u16) |
| `$7412`, `$7415` | Bank balance, latest deposit (u24) |

Item names are in PRG bank 0. The item table is at PRG `0x1800`, 8 bytes per
item, starting with a u16 pointer (`$8000` base) to a `00`-terminated string.

## Display

- The dialogue window is 22 columns by 4 rows, on every second tile row. Before
  scrolling away lines shown since the last button press, it waits for one.
- Messages printed outside that window (credits, warnings) have lines of up to
  28 columns.
- The script contains its own line breaks; the game does not wrap.
- One character is drawn per update. A sound plays on every second character
  that is not a space.
- `$07EF` bit 7 mutes that sound. Bit 6 slows printing: 40 frames after `,` and
  `.`, otherwise 3.

## Where IDs come from

IDs are u16, low byte first.

- Object scripts: opcode 8 is followed by the ID. The opcode table is at
  `$AB69` in bank `0x13`.
- Menus and default replies: table at PRG `0x26A87`.
- Battle: a one-byte number indexes the table at PRG `0x1081`. Number `0xFF`
  is the encounter message instead, `1300 + enemy`.

## Code

| Address | Bank | Purpose |
|---|---|---|
| `$CAA2` | `0x1E` | ID in `$74` (low), `$73` (high) to script offset in `$09`-`$0B`, then fetch |
| `$CAE1` | `0x1E` | Request 64 bytes; the NMI handler copies them to `$0110` |
| `$F99F` | `0x1F` | NMI side: map two CHR banks and read through `$2007` |
| `$CB1A` | `0x1E` | Advance the script offset past the line just read |
| `$C83D` | `0x1E` | Decode one line; control codes dispatch through `$C8AE` |
| `$C707` | `0x1E` | Print one line character by character |
| `$AD21` | `0x13` | Dialogue loop: lines, pauses, scrolling |
| `$A42D` | `0x17` | Battle message loop |

High byte `0x80` and up in `$73` means `$74`/`$73` is a CPU address of a string
in PRG or RAM. `0x7F` continues at the current script offset. The CHR bank is
`0x80 | offset >> 10`, so a line must fit in 64 bytes.

## Not verified

- `02`, `20`, `22`, `04`, number widths and the battle table were read from the
  disassembly, not seen running.
- The meaning of `$0590`, `$7412`, `$7415` and `$7689` is inferred from the
  messages that use them.
- The lengths of the menu table (about 68 entries) and the battle table (about
  173) are inferred from where the values stop being valid IDs.
- What the CHR data from `0x34000` up contains. It is not reached by any
  message.
