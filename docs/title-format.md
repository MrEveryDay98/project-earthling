# Title, naming screen and town map

For the dump named in [rom-format.md](rom-format.md). PRG offsets exclude the iNES
header. **[run]** = confirmed by running the original, **[code]** = only read.
`$14:8000` means address `$8000` in PRG bank 0x14.

## Before the game

Two screens with credits, the title, the choice of a saved game, the naming screen and
two pages of text. **[run]**

- Each credits screen stays for 319 frames or until START, then fades out; 64 black
  frames follow. The title waits for START without end. There is no demonstration.
- Song 0x16 (the byte at `$14:9D8A`) starts with the first screen and goes on up to the
  last page of text, which is silent. The song of the first room comes after it.

The code is at `$14:9D60` **[code]**. The pictures are text blocks with the control
codes of [text-format.md](text-format.md), printed with a font of pictures. A block
starts with `MOVE x y`; the screen shows it one row lower than y. **[run]**

| Address | Content |
|---|---|
| `$14:9EC4`, `$14:9EEA` | blocks of the two credits screens |
| `$14:9F18` | block of the title: logo in rows 7-13, notice in row 23 |
| `$14:9E6F`, `$14:9E8F` | palettes of credits and title: 4 for the background, 4 for sprites |
| `$14:9E63`, `$14:9E69` | CHR banks of credits and title |
| `$15:96B0` | 7 pictures of the globe, 4 bytes each: u16 sprite layout, first tile, palettes |

A list of CHR banks has six bytes for the mapper's registers: two 2 KiB banks for sprites,
then four 1 KiB banks for the background's tiles 0-255. All text uses palette 2. The globe
is 4x4 sprite tiles at pixel (88, 87) and changes every 10 frames. **[run]**

## Saved games

The title leads to three boxes, one per slot. The texts are in the block copied from PRG
0x33800, which the next section describes. **[run]**

- A used slot shows the name and level of character 1, and offers to continue, copy or
  erase. An empty one starts a new game, which is later saved there.
- Copying asks for one of the other two slots, chosen with up and down; B gives up. If it
  is used, it asks whether that game may vanish. Erasing asks the same. "Yes" comes
  first, and B does nothing there.
- The slots are 768 bytes each at `$7700`, `$7A00` and `$7D00`, the running game at
  `$7400`. The byte at +2 is 0xB0 plus the slot's number, and the one at +3 is 0 in an
  erased slot.

In the port, a slot can also have a quick save (see [menu-format.md](menu-format.md)). If
it has both, "Quick" is beside "Continue"; if it only has that one, "Continue" takes it.
Copying and erasing apply to both. The cartridge has 8 KiB: two copies of each save, then
five places that the three quick saves share. A new one goes to a free place before the
old one is erased, so that switching off in between loses nothing.

## Naming screen

The code and its texts are copied from PRG 0x33800 to `$6000-$67FF`, and the windows
with some labels from CHR bank 0x5E to `$6C00-$6FFF`. **[run]**

| Address | Content |
|---|---|
| `$62CA` | five questions, 6 bytes each: the character's picture in bank 0x15 or 0, text, where the answer goes |
| `$6470` | four rows of 15 letters, each followed by a zero |
| `$637F`, `$6398` | the refusal of a name, and the reason |
| `$63F8` | names not allowed, each ended by 1, the list by 0 |
| `$6CAB`, `$6CCC` | labels on the last page, for the food and the final question |
| `$64D0`, `$667D` | the two texts that follow |

The answers go to `$7478`, `$74B8`, `$74F8`, `$7538` (characters 1-4, 7 letters) and
`$7689` (food, 11 letters). **[run]**

- The cursor starts on the first letter. In the row of commands below the letters it
  has columns 2 and 9, and 3 in the row with "previous"; from a letter it moves to the
  nearer command.
- B or "back" erases a letter, START or "end" finishes. In a full entry a new letter
  replaces the last one. Spaces at the end are dropped. An empty answer is not accepted.
- "Previous" goes back a question, and from the first to the choice of a saved game.
- An answer equal to a name in the list is refused. The names there are padded to 7
  characters with the character for an empty place (0xA2), so only whole names match.
  The last entry is a single space, which refuses names that start with one, without a
  reason **[code]**. Food is checked like names.
- The last page shows all answers. "No" starts again at the first question, with the
  answers still in place.
- The two texts appear letter by letter, with 40 frames after `,` and `.`, and wait for
  A or B.

The name of the person who plays is asked by script opcode 66 (`$13:B9E4`), during the
game: up to 17 letters, capitals only, always starting empty, without a list of names
not allowed. It is stored at `$7420`. The entry stays above the dialogue window for the
following question. **[run]**

## Town map

Field action 22, code at `$13:A825`. `$14` holds the area, which is the lower 6 bits of a
sector's first byte. In areas 1 and 2, the outdoor world, message 1743 is followed by the
map, elsewhere by message 1742. **[run]**

| Address | Content |
|---|---|
| `$13:A8E3` | CHR banks, as above; the last is a placeholder for CHR bank 0x5B |
| `$13:A8E9` | palettes, 4 for the background and 4 for sprites |
| CHR bank 0x5B | not tiles, but the whole name table with its attributes from 0x3C0 |

Rows 1-29 of the name table are on screen. **[run]**

The marker is tile 0x5F of CHR bank 0x78, an arrow that points up and left. With
`u = x / 4` and `v = y / 4` in metatiles, it is at pixel (u - 8, v - 32). From u = 128 on
it is mirrored and 7 pixels further left, from v = 128 on mirrored and 7 pixels
further up. It is on and off for 8 frames each. Only B closes the map. **[run]**

## In the port

`earthling/title.py` cuts the pictures to 20x18 tiles, `engine/title.c`, `engine/map.c`
and `engine/picture.c` show them.

- Nothing is scaled. The rows between logo and notice are fewer, and the line on the
  credits screens ends sooner.
- A, B and START all skip a screen, and the pictures change without fading.
- Both questions about losing a game start on "no", and B means "no". With the slots,
  START works like A, and afterwards the cursor stays where it was instead of going to
  the first one. A slot needs two lines, as the three options don't fit in one.
- Each game is stored twice, with a checksum: 6 x 711 of the cartridge's 8192 bytes.
- The texts are wrapped again to 18 columns, and START skips them.
- The map is larger than the screen. It opens around the marker, and the D-pad moves it.
  A and START close it too. Then the people nearby start from their first places again.

## How this was checked

- The converter's pictures were compared with frames of the original, pixel by pixel:
  no differences, apart from sprites and the left 8 pixels, which the original hides.
- The built ROM was compared in the same way: both credits, the title with all seven
  pictures of the globe, and the map in its four corners. The only difference is the
  original's marker, which was off in the port at that moment.
- On the naming screen, 1665 random button presses in 7 runs gave the same question,
  entry and place in it after each press. The last page was only compared by eye.
- The screen with the slots was compared by eye. Copying to an empty or a used slot and
  erasing were compared from every slot with one, two and three different games, with
  either answer: the same sounds, and the same game in each slot afterwards, 38 of 38. An
  automated test fills all three, copies, erases and plays on.
- The marker was compared at 16 random places, 9 in area 1 and 7 in area 2: the same
  pixel in all of them. In 5 places in four other areas the original shows no map; the
  port does the same in the 3 of them that were tried.
- Not checked: how long the port shows the credits, the music by ear, and whether people
  nearby move back in the original too when the map closes.
