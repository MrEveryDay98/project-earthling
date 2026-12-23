# Music format

Offsets are for the dump listed in `world.py`. `$8000`-style numbers are CPU
addresses as the sound driver sees them; `earthling/music.py` is the decoder.

## Driver and banks

The driver exists twice. Both use the same song format but have their own
tables. A caller puts the driver's PRG bank in RAM `$07`; the routine at `$FFC5`
maps it to `$8000-$9FFF` and bank `0x1D`, which holds only music data, to
`$A000-$BFFF`. A song never needs any other bank.

| | game | ending |
|---|---|---|
| bank at `$8000` | `0x1C` | `0x1B` |
| length table | `$9074` | `$891A` |
| pulse envelope pointers | `$8E85` | `$86DA` |
| drum hits | `$89A7` | `$81F0` |
| periods | `$8FEA` | `$8890` (same values) |
| bend tables | `$8A85` | `$82DA` (same values) |
| song index (songs 1-0x18, 0x19 up) | `$90DC`, `$90F4` | not needed |
| song headers (songs 1-0x18, 0x19 up) | `$910E`, `$91FE` | `$89C3`, `$89CD` |

Entry points: `$8006` resets, `$8000` runs once per frame, `$8003` silences.

## Choosing a song

Writing a song number to `$07F5` starts it; `$3F` and up stop the music. The
driver clears the request each frame. `$078C` holds the number last requested,
and callers (`$FD28`, `$F255`) use it to avoid restarting the current song.

- **Doors**: the low 6 bits of the third word of a door record (`to_x`) are the
  song to play on arrival; 0 keeps the current one. The other 10 bits are the
  coordinate, as described in `rom-format.md`.
- **Saved games**: the first position word (`$7404`, new-game state byte 4) packs
  the song in the same way. This is how the first room gets its music.
- **Object scripts**: opcode `0x5A` plays the song in the next byte and saves it.
  `0x5B`, `0x5C` and `0x5D` request noise, pulse and triangle sound effects.
- **Battles**: bank `0x16`, offset `0xF98`, 10 bytes per enemy group (the number
  in RAM `$48`). The high 4 bits of byte 9 are the song; 5 would mean song
  `0x2C`, but no group has it. The previous song returns afterwards.

Sectors do not select music: byte 1 of a sector is an object list and CHR bank.

Song number to header:

- 1-0x18: `$910E` + the byte at `$90DC + song - 1`.
- 0x19-0x31: `$91FE` + the byte at `$90F4 + song - 0x19`.
- 0x32: always `$92F8`.
- 6 plays song 7 instead unless `$6707` is 1.
- The ending requests 0x2D and then 0x33 from its own driver, whose headers are
  `$89C3` and `$89CD`. 0x2D also exists in the game's driver, so the decoder
  numbers these two 0x34 and 0x33.

## Song header (10 bytes)

| byte | meaning |
|---|---|
| 0 | transposition, added to note bytes. If bit 7 is set, `(value & 0x7F) + 1` is subtracted instead |
| 1 | tempo: offset into the length table |
| 2-9 | pattern list pointers for pulse 1, pulse 2, triangle and noise; a high byte of `0xFF` means unused |

A pattern list is a series of 16-bit pattern pointers. A pointer whose high byte
is 0 ends the song, on all channels. One whose high byte is `0xFF` is followed
by the address of the list position to continue from. Some lists have no
terminator because another channel always ends the song first, so a decoder has
to follow the timing of all four channels.

Song 1's list is in RAM, at `$076C`. The driver copies its 10 words from `$80E6`,
then, for each bit set in `$761E` from bit 0 up, replaces the word at
`$076E + 2n` with the one at `$8238 + 2n`. Bit n is event flag 247 - n. The
defaults, for melodies not learned yet, are a high note of one frame and a pause of 72.
The ocarina plays this song, and so does a scene that needs all eight. When the party
sings in the last battle it is song 0x19, which is always the same.

## Patterns

Each channel reads commands until one takes up time. Every frame the channels are
handled in order: pulse 1, pulse 2, triangle, noise.

| bytes | meaning |
|---|---|
| `00` | end of pattern; continue with the next in the list |
| `01`-`89` | note, lasting the current length. `02` is a rest |
| `9C v` | set the transposition of the whole song (same form as header byte 0) |
| `9E v` | set the tempo of the whole song |
| `9F e l` | instrument: effect byte, level byte |
| `B0`-`BF`, note | length code (low 4 bits), then always a note byte |
| `C0`-`FE` | start of a section to be played `low 6 bits` times (0: 256) |
| `FF` | end of the section. Sections cannot nest |

Frames per note = length table[tempo + length code]; 0 would mean 256. Length,
instrument, tempo and transposition all carry over between patterns. Other
command bytes are not used by any song.

### Pitch

The period table has 69 big-endian words, one per semitone, so note bytes are
even: entry = `(byte + transposition) / 2`. Entry 2 is the C at 65.4 Hz on a
pulse channel, and an octave lower on the triangle. Whether a note is a rest is
decided before transposing, by the untransposed entry's low byte being 0. `01`
passes that test too, and works as a rest. The ending uses it.

### Level byte

- Pulse: written to `$4000`/`$4004` as is: duty (bits 7-6), halt and constant
  volume flags, volume (bits 3-0).
- Triangle: written to `$4008`, but each `B0`-`BF` command replaces it with a
  value derived from the effect byte:
  - low 5 bits not 0: those 5 bits;
  - otherwise bits 7-6 are `00` or `11`: `min(((frames - 1) * 4) & 0xFF, 0x3C)`,
    which silences the note after `frames - 1` frames or 15, whichever is less;
  - otherwise `0xFF`: sounds until the next note.

Sweep is always off (`$4001`/`$4005` = `0x7F`).

### Effect byte, bits 4-0: volume envelope (pulse only)

0: none. Otherwise entry `n - 1` of the envelope pointer table. An envelope is a
list of volumes, one per frame, high nibble first, starting on the frame after
the note does; the first frame has volume 0. A byte `FF` ends it by returning to
the level byte, `F0` by silencing the note. The duty and flags stay those of the
level byte.

### Effect byte, bits 7-5: bend (pulse and triangle)

A signed value per frame, starting on the frame after the note does, is added to
the low byte of the note's period. The high byte is never adjusted, so the sum
wraps. Values do not accumulate. Song 1 has no bends.

| bits 7-5 | table | behaviour |
|---|---|---|
| `001`, `111` | `$8AB2`, 10 values | repeats |
| `010` | `$8ABC`, 16 values | then stays at -10 |
| `011` | none | always -2 |
| `100`, `110` | `$8A85`, 49 values | then repeats from value 39. No effect on note byte `46` |
| `101` | `$8A91`, 43 values | then repeats from value 33 |

These are the game driver's addresses. The tables overlap.

### Drums

On the noise channel, bits 5-0 of a note byte are an offset into the drum hits:
three bytes for `$400C`, `$400E` and `$400F`. Bits 7-6 play a delta sample as
well: `01` or `10` for sample 1 or 2.

| sample | PRG offset | address | bytes | `$4012` | `$4013` |
|---|---|---|---|---|---|
| 1 | `0x3C000` | `$C000` | 113 | 0 | 7 |
| 2 | `0x3C080` | `$C080` | 241 | 2 | 15 |

Both use `$4010` = `0x0E` (72 CPU cycles per bit, about 24.9 kHz), so they last
36 and 78 ms. `$4011` is zeroed before each. No sample plays while `$07F7` is not
0.

## Sound effects

Effects are code, not data. A number written to a request byte starts one. The driver
handles the kinds in this order and clears the requests in every frame, so of two
requests of one kind in a frame the last one counts.

| request | playing | channels | numbers |
|---|---|---|---|
| `$07F0` | `$07F8` | noise | 1-10 |
| `$07F4` | `$07FC` | pulse 1 and 2 | 1-3 |
| `$07F3` | `$07FB` | triangle | 1-4 |
| `$07F1` | `$07F9` | pulse 1 | 1-18; 17 is silent |

While one plays, the music keeps advancing silently on that channel. A new effect
replaces the one of its kind, with two exceptions. An effect on both pulses blocks those
on pulse 1. Pulse 7 (healing) is not replaced by 5 or 14: such a request holds it up for
a frame. Some effects take pitches from the random number at `$BB`, so they sound
different each time.

What they are used for:

| effect | when |
|---|---|
| pulse 5 | a button that a menu or a full window takes |
| pulse 6 | something received |
| pulse 7 | healed or cured outside battle |
| pulse 9 | a PSI learned |
| pulse 10 | a present opens |
| pulse 13 | the cursor has moved |
| pulse 14 | every second letter |
| pulse 16 | leaving a map to white |
| triangle 4 | something put on |
| noise 2 | a flash |
| noise 6 | an enemy is beaten |
| noise 7 | the ground shakes |
| noise 8 | a door |

Closing a window after its last text is silent. If a name is refused, pulse 5 comes 15
times. For battles see `battle-format.md`, for scripts `objects-format.md`.

## On the Game Boy

`earthling/songs.py` converts the songs and `engine/music.c` plays them.

| NES | Game Boy | notes |
|---|---|---|
| pulse 1, 2 | channels 1, 2 | Same duty bits, same 16 volumes |
| triangle | channel 3 | A 32-step triangle in wave RAM. It never stops; NR32 mutes it, so notes join up as on the NES |
| noise | channel 4 | Each hit is converted once, to volumes and clocks per frame |
| samples | channel 4 | Imitated with noise, see below |

One conversion serves channels 1-3:

    frequency = 2048 - 131072 * 16 * (period + 1) / 1789773

which is `2048 - 1.1717 * (period + 1)`. Every note the songs use fits. The
rounding error is largest at the top: at most 12 cents. Bends are applied to the NES
period first and then converted. The one bent note whose low byte could wrap (note 7
in song 52) never sounds long enough to do so, so wrapping is not reproduced.

Volume 0 is written as `$08`, not 0, which would switch the channel's DAC off and
click. A new volume needs a restart of the channel, so it is written only on change.

In the NES mix, the triangle, loud noise and samples are louder than the pulses can
be. Here channel 3 is at full volume and pulse volumes are kept as they are, which
leaves the bass about 3 dB quieter relative to the pulses than on the NES.

### Timing

The player runs from the timer at 8192 / 136 = 60.2 Hz, because there is no VBlank
interrupt while the display is off. While it is on, VBlank reloads the timer to end
1.4 ms later, so songs run at 59.7 Hz (NES: 60.1) and never delay work that has to be
done during VBlank. Turning the display on can shift one frame of music by up to 13 ms.

### Imitated samples

Both samples are low drum sounds: most of the first one's energy is near 110 Hz, the
second one's near 170 Hz. Noise clocked slowly enough to be that low has another
property that matters: every restart resets the noise generator, so a hit always starts
with the same few long pulses.

The settings come from a search over the clocks, both noise widths and the volume in
each frame. It compared a model of the result with the decoded sample, mixed with the
hit's own noise as on the NES, in 40 frequency bands every 4 ms, with loudness
compressed and low frequencies weighted as the ear does (B-weighting). They are in
`_SAMPLES` in `songs.py`, as NR42 and NR43 for each frame:

| sample | frame 1 | 2 | 3 | 4 |
|---|---|---|---|---|
| 1 | `F8 6F` | `A8 57` | | |
| 2 | `F8 5F` | clock `7D`, no restart | `88 64` | `38 36` |

If the hit also has audible noise, the noise gets frame 3 and what follows the sample.
The samples are louder than channel 4 can be.

### Converted effects

`earthling/sounds.py` runs the source game's own sound driver on `earthling/cpu.py`, a
small 6502 interpreter, once for each effect. What it writes goes to a model of the
NES's channels: length counters, fades, sweeps and the triangle's linear counter. The
model's volumes and pitches become the engine's steps, in half frames, since many
effects slide 120 times a second. An effect that depends on `$BB` is stored in 32
versions, and the engine picks one.

They are asset 32, which can lie anywhere in a bank: all words in it are distances from
their own second byte.

| offset | contents |
|---|---|
| 0 | a word for each effect, by `kind << 5 \| number`; 0 if there is none. Kinds: 0 noise, 1 both pulses, 2 triangle, 3 pulse 1 |
| 256 | the effects and their steps |

An effect is a list of: channel, versions - 1, and a word for each version. `FF` ends it.
A step is 4 bytes; a 0 ends the list.

| byte | meaning |
|---|---|
| 0 | half frames |
| 1 | NRx2, or 0 to keep the volume |
| 2 | NRx3 |
| 3 | NRx4, with the pulse's duty in bits 4-3 |

`sound_play()` in `music.c` only notes a request; 0 does nothing. The timer interrupt
starts effects by the rules above. While one plays, the interrupt comes twice per frame,
and the music writes that channel's registers to a spare place in RAM. Then the music
goes on there with its present note.

What differs from the source:

- The Game Boy's lowest pulse note is 64 Hz. If most of an effect is lower, all of it is
  raised until it fits.
- The noise channel has other pitches and a longer short pattern, so each uses the
  nearest. Its volume changes only by restarting the channel or by the Game Boy's own
  fades, so it is up to one step of 15 off.
- The triangle is quieter relative to the pulses, as in the music.
- B answers a yes/no question with no, and sounds like a button. The source ignores B.

### Pack format

Each music asset fills a bank, so the pointers in it are plain addresses. All values
are little-endian.

| address | contents |
|---|---|
| `$4000` | 64 lengths: frames, and frames a triangle note sounds |
| `$4080` | first song number, number of songs |
| `$4082` | instrument in force before the first instrument event |
| `$4088` | pointer to the songs: four stream pointers each |
| `$408A` | 72 frequencies, by note |
| `$411A` | 32 pointers to drum hits |

Instruments are 6 bytes: duty (triangle: frames each note sounds, 0 = from the length
table), first volume, pointer to an envelope, pointer to a table of bends by note. An
envelope is a list of NRx2 values, one per frame, ending with 0. A bend is a list of
signed values for the frequency, one per frame; `80 n` goes back `n` bytes. A drum hit
is a list of frames, NR42 (0: no restart) and NR43, ending with 0 frames.

| stream byte | meaning |
|---|---|
| `00`-`7E` | note, or drum hit |
| `7F` | rest |
| `80`-`BF` | length, by index |
| `C0 pp pp` | instrument |
| `C1 n` | start of a section to be played `n` times |
| `C2` | end of the section |
| `C3 pp pp` | continue at an address |
| `C4` | end of the song, for all channels |
| `C5 m pp pp` | continue at an address unless a melody of mask `m` is learned |

Song 1 has every melody after a `C5`, and what stands for the missing ones after its end.
Song 6's replacement by song 7 is left to the caller.

## How this was checked

A small 6502 interpreter ran both drivers and logged every APU write, and a
player using only `music.py`'s output predicted them. Values, order and frame
agree for songs 1-0x33, from the start through two repeats or to the end. For
0x34 the one difference is that the driver goes on bending the triangle's period
during the silent `01` notes. The interpreter's driver RAM (`$0780-$07FE`, except
request bytes) also matched an NES emulator running the game, for songs 1-0x32
over 400 frames each. Doors to 18 different songs, the first room and two enemy
groups for each battle song were checked in the emulator.

When sounds are requested was logged in the source game and in the port, in menus,
texts, gifts, scripts, the naming screen and battles, including the final one. Copying and
erasing saved games were not compared. Not established: what `$6707` counts (probably the
party).

The Game Boy player was compared with the same prediction for all 52 songs, through
two repeats or to the end: every note starts on the predicted frame, volumes and
triangle gates agree on every frame, and every frequency is the nearest possible one.
Nobody has yet judged by ear how it sounds, least of all the imitated samples.
