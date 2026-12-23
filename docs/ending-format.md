# The ending

For the dump named in [rom-format.md](rom-format.md). **[run]** = confirmed by running the
original, **[code]** = only read. `$1A:A000` means address `$A000` in PRG bank 0x1A.
Decoder: `earthling/ending.py`.

Winning the final battle leads to `$14:97A3`: what had risen before it goes away, see
[battle-format.md](battle-format.md). Then `$1A:A000` takes over for good. The game doesn't
go on and nothing is saved. **[run]**

`$1A:A000` waits 120 frames, clears the screen, stops the music and runs the script at
`$1A:A2D3`. Its commands are bytes with a jump table at `$1A:A068`. All were seen running
**[run]**, except for the two unused ones **[code]**.

| Command | Meaning |
|---|---|
| 00 | end: stay in this picture |
| 01 n | wait n frames |
| 02 mask | wait for a button (unused) |
| 03 | fade out in four steps, then clear the name table, figures and texts |
| 04 a b c d | CHR banks for MMC3 registers R2, R3 (figures), R0, R1 (picture) |
| 05 at16 w h data | tiles into the name table, h rows of w |
| 06 at16 w h data | the same with attribute bytes |
| 07 c x 16 | show the picture in these background colours |
| 08 at16 | go there (unused) |
| 09 n s x y pose16 | place figure n (0-11), of s sprites; bit 7 of s: 256 pixels further left |
| 0A n d16 dx dy | add d to figure n's pose address, and move it by dx, dy every frame |
| 0B n | song |
| 0C a | CHR bank for the second half of the figures |
| 0D a b c d e f | CHR banks for R4, R5 (letters), R2, R3, R0, R1 |
| 0E n | repeat what follows n times |
| 0F at16 | end of the loop, which starts there |
| 10 n | remove figure n |
| 11 m16 | message m below the picture, at column 2, row 19 |
| 12 m16 x y | message m as part of the picture, at column x + 2, row y + 2 |
| 13 | show again in the colours of the last 07 |

- A pose is a frame as in [objects-format.md](objects-format.md), in PRG bank 0x15.
- The figures' colours are always the 16 at `$1A:A2C3`.
- Pictures are 20x16 tiles, at column 8, row 4 of the name table. Those with words from
  command 12 are blank otherwise, or have more tiles from 05.
- Message 0x708 is only the player's own name, which the game asks for in the story. The
  letters there are capitals.
- After 03 the next picture takes 60 frames more than the script waits, and about 36 if it
  only has words. **[run]**

Order: eight pictures with a text each, a room in which the cast walks by in groups, the
credits, one page of logos, and a last picture with a text. It takes about 20,600 frames,
or 5:43 minutes, from the end of the battle. **[run]**

## In the port

- `ending.py` turns the script into another one for `engine/ending.c`, with the pictures
  put together. They are ASSET_BATTLE 3 and up, as few as possible: blocks of data go
  wherever there is room. The first one starts with where the script, poses, colours and
  texts are. Command numbers are at the top of both files.
- Pictures are shown in full, with the original's colours and timing. The clock runs on
  while something loads, and waits make up for it.
- The text gets the two rows below the picture. Longer ones are split into parts, which
  share the time that the original gives the whole text, by length. The last text shows each
  part for 200 frames.
- Sprites are 8x16, so two of the source's sprites above each other are one here. Where
  their palettes differ there are two, moved apart so that they share no line: a line
  has room for ten. Figures with more than 9 sprites become part of the picture. The
  second row of the one group that has two is put next to the first.
- CHR banks for figures aren't switched: only the tiles in use are loaded, again for every
  group of the cast.
- With `--soft-flashes` pictures fade in too, where the source shows them at once.
