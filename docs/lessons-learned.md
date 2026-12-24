# Lessons learned: porting an NES game to the Game Boy Color

For whoever, person or AI agent, next works with NES or Game Boy Color data. It says how
this project was done, what went wrong, and what to do from the start next time. The
formats of this one game are in the other files here; this file is about method.

If you read only one section, read [The rules](#the-rules). If you are about to start a
project, continue with [Order of work](#order-of-work).

- [What was built](#what-was-built)
- [The rules](#the-rules)
- [Order of work](#order-of-work)
- [Tools](#tools)
- [Decoding an NES game](#decoding-an-nes-game)
- [Comparing with the original](#comparing-with-the-original)
- [From NES to Game Boy Color](#from-nes-to-game-boy-color)
- [The engine: GBDK, SDCC and the hardware](#the-engine-gbdk-sdcc-and-the-hardware)
- [Testing the port](#testing-the-port)
- [Sharing the work between agents](#sharing-the-work-between-agents)
- [Working with the user](#working-with-the-user)
- [Publishing](#publishing)
- [Mistakes and what they teach](#mistakes-and-what-they-teach)
- [Not known yet](#not-known-yet)
- [Keeping this file useful](#keeping-this-file-useful)

## What was built

A converter (Python, standard library only) reads the player's own ROM and turns its data
into about 245 assets. An engine written from scratch in C for GBDK runs them on the Game
Boy Color. The converter appends the assets to the compiled engine. A web page does the
same in a browser, with the engine compiled in advance. Neither the repository nor the
page contains anything of the game.

| | |
|---|---|
| Source | NES, MMC3 (mapper 4), 256 KiB PRG, 256 KiB CHR |
| Result | 1 MiB MBC5 ROM with battery RAM, Game Boy Color only |
| Converted | world map, 683 objects and their scripts, 1,375 messages, 52 songs, 34 of 35 sound effects, all battles, the title and the ending |
| Rebuilt by hand | everything that was 6502 code: walking, script commands, menus, battle rules, cutscenes |
| Time | about 12 hours from the first look at the ROM to a game that can be finished, waiting for answers included; up to three agents at once |

The decision that shaped everything: **convert data, rewrite code.** Emulating or
recompiling the 6502 code was not tried. The game's own bytecode (its event scripts) is
data, so it is packed unchanged and the engine interprets it. One script interpreter
brought in hundreds of events at once.

## The rules

1. **The running original is the authority.** Not a wiki, not memory of the game, not a
   plausible reading of the disassembly. Several confident statements made from reading
   code alone were wrong; see [the table](#mistakes-and-what-they-teach).
2. **Say how you know.** Mark each statement in the notes: **[run]** seen in the running
   original, **[code]** only read, **[?]** unknown. The faults were nearly always in
   statements that weren't [run].
3. **Check whole sets, not examples.** All 52 songs, all 683 objects, all battles. A
   script checks the lot in minutes, and the odd ones are where the faults are.
4. **Compare pictures, not only numbers.** A vehicle had the right position in every frame
   and was invisible.
5. **Look at every picture you make, all of it.** A garbled screen was in a picture that
   was made to show something else, and nobody noticed until the user did.
6. **Suspect your test as well.** Many differences between original and port came from the
   test setup and not from the port. But find the cause; don't just assume it.
7. **A new test must fail on the old code.** Run it there once. One check here turned out
   to be unable to fail.
8. **One fact, one place.** A constant that existed in two C files drifted apart and broke
   a screen that had been right.
9. **PyBoy forgives what a real console refuses.** Test timing separately, see
   [Testing the port](#testing-the-port).
10. **Put nothing of the game in the repository**: no ROM, picture, text or name, not in
    tests or notes either. Then it can be made public later without a clean-up. Tests use
    an invented ROM.

## Order of work

What we would do again, in this order. The items in bold came too late here.

1. Identify the dump: header, mapper, SHA-1 of PRG + CHR without the header. Support
   exactly that dump, and refuse others with a clear message.
2. Get the original running under a script, with save states, and look at RAM.
3. Decode the map, tiles and palettes. Render a large part as a picture and compare it
   with the running original.
4. Decode text, objects and music. These are independent, so separate agents can do them.
5. Build the smallest engine that shows the map and walks. Fix the asset pack's format
   and **a memory and bank plan with room to grow**.
6. **Write the invented test ROM and the test driver now**, while there is little to
   cover.
7. **Set up the strict emulator now**, not at the end, and let it run over each new part.
8. Interpret the scripts. Log what the original does for each opcode before writing it.
9. Menus, then battles, then cutscenes. Compare each with the original while building it.
10. Sound effects, last but planned: they need places in every other part.
11. **Work out from the scripts what is needed to finish the game**, then play that route
    in both, by script, in one go. This found two faults that made the game impossible to
    finish, after all parts had passed their own tests.
12. Give the user a build early. What they found while playing had passed every test.

## Tools

All of these run without a screen on Linux.

| Tool | For | Notes |
|---|---|---|
| [`cynes`](https://pypi.org/project/cynes/) (pip) | running the original | Fast; memory can be read and written, states saved. No sound, no access to the CPU's registers, no breakpoints |
| [`py65`](https://pypi.org/project/py65/) (pip) | 6502 disassembler and CPU | Enough for reading. For running a sound driver we wrote a small one, `earthling/cpu.py` |
| [`pyboy`](https://pypi.org/project/pyboy/) (pip) | running the port in tests | Hooks on addresses. Lets video memory change at any time. 2.9.1 could hang with many hooks |
| [SameBoy](https://github.com/LIJI32/SameBoy) (build it) | is this allowed on a real console? | `Core` compiles as a library, and small additions make it report violations |
| FCEUmm and Gambatte | recording sound from both consoles | As libretro cores inside the `stable-retro` wheel on PyPI; a small `ctypes` front end drives them |
| [GBDK-2020](https://github.com/gbdk-2020/gbdk-2020/releases) 4.3 | compiling the engine | A download, no installation. Contains SDCC 4.4.1 |
| Pillow, ffmpeg, headless Chromium | pictures, films, testing the web page | |

Name scratch scripts with care: a `dis.py` or `nt.py` in the working folder hides Python's
own module of that name.

## Decoding an NES game

### Find your way around

- PRG offset = `bank * 0x2000 + (address & 0x1FFF)` for an MMC3's 8 KiB banks. Add 16 for
  the header when reading the file. Always write down which bank an address belongs to:
  the same bank may be mapped at `$8000` or at `$A000`, and pointers assume one of them.
- The last two banks are fixed. The bank switching routine, the NMI and the common helpers
  are there. Games keep copies of the current bank numbers in zero page; find them early.
- Look for pointer tables first. A table's length often follows from where the first
  thing it points to begins.
- Unused bits usually aren't unused. Here two bits of the map's sector table belonged to
  another table, and the low six bits of a door's destination were the number of a song.
  Mask what you don't understand, note it, and come back.
- Text and pictures can be in CHR ROM too, read through `$2007`.
- A decoder that consumes **every byte** of a region, with no unknown codes and no gaps, is
  strong evidence. One that works for ten examples isn't.

```python
from py65.devices.mpu6502 import MPU
from py65.disassembler import Disassembler

prg = open(path, "rb").read()[16:]

def listing(bank, origin, start, end):
    """origin: where the bank is mapped, such as 0x8000 or 0xE000."""
    cpu = MPU()
    cpu.memory[origin:origin + 0x2000] = prg[bank * 0x2000:][:0x2000]
    disassembler = Disassembler(cpu)
    while start < end:
        size, text = disassembler.instruction_at(start)
        print(f"{start:04X}  {text}")
        start += size
```

### Ask the running game

Hypothesis, prediction, experiment: change one byte of RAM or ROM, and see whether what
you predicted happens. The most productive experiments:

- **Point something at other data.** One conversation's message number was changed to read
  266 other messages from the screen.
- **Teleport.** Write the player's position and let the game reload. That made it possible
  to see all objects in minutes.
- **Force the rare case**: set the flag, the money, the HP. Then restore the state.
- **Save memory may be write-protected.** On an MMC3, set `$A001` to `$80` before writing
  to `$6000`-`$7FFF`, or the writes are silently lost.

When memory isn't enough, patch the ROM so that it keeps a log. `cynes` has no breakpoints,
but this does the same:

```python
def at(bank, address):
    return 16 + bank * 0x2000 + (address & 0x1FFF)

def hook(rom, bank, address, old, free, code, fixed=0x1F):
    """Calls code at address. The instructions it replaces (old) run first."""
    assert rom[at(bank, address):][:len(old)] == old and len(old) >= 3
    body = old + code + b"\x60"                          # RTS
    place = at(fixed, free)                              # in a bank that is always mapped
    assert set(rom[place:place + len(body)]) == {0xFF}   # really unused
    rom[place:place + len(body)] = body
    start = at(bank, address)
    rom[start:start + len(old)] = bytes((0x20, free & 255, free >> 8)) + b"\xEA" * (len(old) - 3)

# PHP, INC $07ED, PLP: count how often a place is reached
hook(rom, 0x1C, 0x81DC, bytes.fromhex("85BF85B2"), 0xFEA2, bytes.fromhex("08EEED0728"))
```

- Replace whole instructions, and none that something jumps into the middle of.
- Save the registers and flags your code changes.
- Check that the RAM you log to is really free, over a long run. Twice it wasn't.
- **The game may check its own ROM.** This one sums parts of itself and shows a warning
  screen in some late scenes when it was patched. Use the unpatched ROM for those.

### Run the original's code at build time

If a part is self-contained, let the original's code produce the data. The sound effects
weren't decoded: the converter runs the game's own sound driver in a 6502 interpreter of
170 lines and stores what it writes to the sound chip. That is exact, and covers odd cases
nobody has to understand. The same interpreter served to prove the music decoder: every
register write of 52 songs was predicted and compared.

## Comparing with the original

Comparing the port and the original automatically was the best investment of the project.

1. Log the same thing in both: positions, flags, messages, register writes, sounds.
2. Start both from the same state.
3. Compare in order, and look into the first difference only. Later ones often follow from it.
4. Then compare pictures at chosen moments.

**Randomness.** Whole runs differ, because random numbers do. Three ways that worked:
- Write the rules as a model in Python. Feed the model the random numbers that the original
  really drew, and compare every result. Then compare the engine with the model over
  hundreds of thousands of cases, far more than the original could be run for.
- Compare what depends on what (which sound comes before which message), not whole runs.
- For probabilities, count hundreds of cases. Beware of pressing buttons at fixed
  intervals: a random number that comes from a timer then hardly varies.

**The usual errors in the test, not in the port:**

| What you see | Cause |
|---|---|
| The original ignores a button | It was pressed too briefly, too early or never released. A menu can need 50 frames to open. Press in pulses, 4 of 30 frames |
| Everything is off by one frame | Sprites in OAM are one frame ahead of the picture. Scroll registers read after a frame belong to the next one |
| Sprites are 1 pixel lower | The NES draws them one line below their Y |
| A sprite is missing in the original only | The NES draws at most 8 per line, the Game Boy 10 |
| The first 8 pixels of a line differ | The game hides the left column |
| A different person moved | Bystanders wander at random. Freeze them or ignore them |
| Timing "0.7 % too slow" | The NES runs at 60.1 frames per second, the Game Boy at 59.7 |
| A place shows garbage in the original | You teleported to a place that needs another graphics bank |

## From NES to Game Boy Color

| NES | Game Boy Color | What to know |
|---|---|---|
| Tiles: plane 0, then plane 1 | Planes alternate by line | Reorder the bytes (`gfx.nes_to_gb_tiles`). No colours are lost |
| 256 + 256 tiles, switched by the mapper in no time | 2 × 384 tiles in VRAM, which must be copied | General-purpose DMA copies 64 tiles in one vertical blank. The map's CHR banks became 64-tile pages |
| 4 background palettes, one per 16×16 pixels | 8, one per 8×8 | An improvement: the spare ones serve text boxes |
| 4 sprite palettes | 8 | |
| A fixed palette of colours, no RGB values | 15-bit RGB | Calculate the colours from the video signal (`gfx.nes_rgb`). `$xE` and `$xF` are black, and there are two whites, `$20` and `$30`: keep them apart if the game darkens colours by subtracting `$10` |
| 256×240 pixels | 160×144 | The real design problem, see below |
| Raster splits through the mapper's interrupt | LYC interrupt, or the window | The window is enough for a fixed lower part |
| 64 sprites, 8 per line, 8×8 or 8×16 | 40 sprites, 10 per line | Wide groups of figures can lose parts |
| Priority by OAM index | The same in Game Boy Color mode | |
| Pulse 1, 2 | Channels 1, 2 | The same four duties and 16 volumes |
| Triangle | Channel 3 with a 32-step triangle | Mute it with NR32, never by stopping it |
| Noise | Channel 4 | Set clock and volume for every frame; only the timbre differs |
| Samples (DMC) | none | Imitate with noise, or borrow channel 3. We built both; the user preferred noise |

**Pitch.** One formula serves the pulses and the triangle:
`2048 - 131072 * 16 * (period + 1) / 1789773`. The lowest note of a pulse channel is 64 Hz.
Notes were at most 12 cents off.

**Volume.** Writing volume 0 switches a channel's converter off and clicks; write `$08`. A
new volume needs a restart of the channel, so write it only when it changes. Restarting
noise in every frame is audible: use the hardware's envelope for fades.

**The small screen.** Decide early, with a mock-up for the user:
- *Map:* show it at its own size and crop. Scaling pixel art was never an option.
- *Text:* wrap it again at build time. 22 columns became 18. Reserve the longest possible
  length for every inserted name and number, or a line overflows months later.
- *Menus and battles:* new layouts. Crop pictures around what matters.

**Time.** The original moves everybody together, once per 16 frames. Keep such a rhythm if
the game has one: scripts, followers and random events all depend on it.

## The engine: GBDK, SDCC and the hardware

### Memory plan

- Bank 0 is the bottleneck: 16 KiB for interrupts, everything that maps other banks, and
  GBDK's library. It was full several times. Keep only what must be there, and measure it
  at every build.
- Put engine code in even banks (0, 2, 4…) and leave the odd ones empty. Code that grows
  beyond its bank then lands in an empty one, where `pack.link` finds it. Otherwise it
  overwrites another bank without a word.
- Every function that maps a bank and may be called from banked code must put back the bank
  it found. We use a pair of macros, `KEEP_BANK` and `RESTORE_BANK`.
- Start assets at a bank that allows for growth. Moving that border means changes everywhere.
- The size of a pack's directory is a limit as well: many small assets filled its 255 entries.
  Combine small ones into tables.
- Generate or share constants between Python and C. Where both have a copy, a comment in
  each has to name the other.

### Traps in SDCC

**An offset that is cast to `uint8_t` inside a sum can be sign-extended.** Verified with
SDCC 4.4.1 (GBDK 4.3.0), without any warning:

```c
extern const uint8_t *table;
// Wrong for offsets from 128: the compiler emits "rlca; sbc a, a" and subtracts.
uint8_t bad(uint16_t x) {
    return *(table + (uint8_t)((uint8_t)((uint8_t)(x >> 8) << 4 | (uint8_t)x >> 4) << 2));
}
// Right: go through a variable.
uint8_t good(uint16_t x) {
    uint8_t at = (uint8_t)((uint8_t)(x >> 8) << 4 | (uint8_t)x >> 4) << 2;
    return table[at];
}
```

It broke the half of the world with x ≥ 512, while every test near the start passed.
**Test on both sides of 128, 256 and 512**, and look at the generated code (`lcc -S`) when a
fast expression matters.

Others:
- `a + b < a` doesn't detect an overflow of two `uint8_t`: they are added as `int`. Assign
  the sum to a `uint8_t` first. The same goes for differences.
- Your names can collide with GBDK's (`delay`), and macros with the names of struct members.
- Arguments of `BANKED` functions are on the stack, others in registers. A test's hook has
  to look in the right place.
- Hot loops: compare bytes rather than pointers, and use `static` in place of many locals.
  The music player's stream reader is in assembly because the C version was twice as big.

### Video memory

- The CPU can't reach VRAM while a line is drawn (mode 3), and colours neither. On real
  hardware such writes are **lost**, not delayed. GBDK's functions wait; your own DMA and
  register writes don't.
- Wait for the vertical blank **directly** before a DMA, after all searching and bank
  switching. We first waited and then searched: the time was up, and a vehicle was invisible.
- **Switching the display off makes the screen white**, which flickers at each door. Leave it
  on, set all colours to black, and load with DMA in the blanks. Some GBDK functions
  (`font_load`) switch it off for you.
- The tile maps are 32 cells wide and the screen shows 21 while scrolling. Draw columns
  ahead. Shaking the screen shows the next column as well.
- If the display is off there is no VBlank interrupt, so music has to run from the timer.
  Let VBlank adjust the timer, so that both never fall together.

### Flash cartridges

A flash cartridge imitates the original's chips, and does it best for what many games used.

- **Stay at or below 4 MB with MBC5.** Banks from 256 on need a ninth bit, written to
  `$3000`. In another project of ours an EZ-Flash Junior showed the wrong half of an 8 MB
  ROM: the player walked up a room and was in another dungeon. Every emulator was fine.
  `pack.link` refuses to go beyond 4 MB.
- Write the bank registers at `$0000`, `$2000`, `$3000` and `$4000` themselves, and enable
  the save memory with exactly `$0A`. The EZ-Flash's own registers are at `$7F00`-`$7FFF`.
- **Set `VBK` before the first write to VRAM**, and initialise all you read. A menu that
  starts the game without a reset leaves everything as it was. We found that all text
  became noise if the menu had left VRAM bank 1 mapped.
- A save may reach the card only when the console is switched on again, so tell the player.
- [ezgbkernel](https://github.com/ezflash-team/ezgbkernel) is the source of the EZ-Flash
  Junior's menu, and [ezflashjr-fpga-re](https://github.com/nitro2k01/ezflashjr-fpga-re)
  describes its chip.
- To check all this without the cartridge, change the emulator: log all writes below
  `$8000`, let it ignore or confuse the bank registers, fill all memory with junk at the
  game's first instruction, and take the save memory's contents after each single write of
  a save. Compare pictures, and break something on purpose to see that the check notices.

### Moving patterns behind pictures on the background layer

Scrolling differently on each line is the usual trick, but it moves everything on the layer.
If the pattern repeats, animate its tiles instead: draw all frames when building, and let the
VBlank interrupt copy one with the DMA. A pattern of 16x32 pixels is 128 bytes per frame, so
32 frames take 4 KiB, and the CPU hardly notices.

Where it meets a picture, look for tiles that don't use all of their colours: with a palette
of their own they have room for the pattern. That was about 80% of the area around the
enemies here. For the rest, put only the pattern into the tile, leave the picture's shape
black, and lay a sprite with the picture's own tile over it. No art has to change. Leaving
those tiles black instead looked like a mistake to the player at once.

- Give the pattern one colour only, number 1, and the picture 2 and 3. Then only one of the
  two bit planes ever changes, and drawing a tile is 8 times "pattern AND mask OR picture",
  about 175 cycles. A second, darker colour in the pattern would stop at each picture.
- Leave an outline of one pixel, or the pattern creeps into every gap.
- Sprites have holes where they are black. Whatever they cover must be black there too.
- Count the sprites in each line when building, and drop those that matter least.
- Check it by machine: take each picture with and without the pattern. All of the picture's
  pixels have to be the same, and nothing may be black that the pattern should reach. That
  found what looking at 160 small pictures had missed.

Buffers of this size fit into WRAM bank 2. The stack is in bank 1, so the code that uses them
can't call, push or be interrupted while bank 2 is there.

An interrupt that maps a bank, changes `VBK` or uses the DMA must put back what it found, and
nothing else may be setting up a DMA meanwhile.

### Saved games

Keep the whole state in one `struct`, and save it with a magic word, a version and a
checksum, twice, so that switching off while saving can't ruin it. Enable the save memory
only while using it. Raise the version whenever the struct changes. In a hobby project,
refusing old saves is fine during development. Tell the player when it happens.

Once people play, avoid it: a new setting can share a byte with an old one whose values are
small, so that old saves read as "off". Test with a file that the last version wrote.

With more places than saves, one copy of each is as safe as two: write the new one to a free
place, its magic word last, then erase the old one.

## Testing the port

Four layers, each of which found faults that the others missed:

1. **Converter tests** with an invented ROM (`tests/fixture.py`): under a second. The fixture
   puts made-up data at the real addresses, so it also documents the formats.
2. **Engine tests** in PyBoy (`tests/test_engine.py`): the compiled engine with the fixture's
   data. A small second implementation in Python (`Model`) says what the map should look
   like. Checking VRAM against it after every step of a random walk covers a lot for
   little work.
3. **Timing tests** (`tests/test_timing.py`): PyBoy accepts writes at any time, so these find
   the instructions that start a DMA or set a colour, hook them, and look at the display's
   state.
4. **The strict emulator**, outside the repository. We added calls to SameBoy's
   `Core/memory.c` that record an event wherever it ignores or blocks an access:
   - VRAM, sprite memory or colours used while the display has them; DMA while drawing
   - reading RAM that was never written (start with random contents)
   - using save memory while it is disabled
   - running code outside the engine's banks, and how deep the stack gets

   This is about 75 lines of C and found the sign-extension fault. **Build a deliberate
   violation of each kind first**, to see that the checker reports it.

Also worth doing:
- Compile once per test run and share the result between tests. Run the tests in several processes.
- Make the build script stop when the build fails. Old files that are still lying about
  look like success; this fooled us more than once.
- Don't edit files while a test run compiles them.
- When a full playthrough is scripted, note every jump and boost it takes. A run that was
  reported as complete had skipped three guards.
- Save, switch off, load and go on, at many places of the story and not just one.

## Sharing the work between agents

Eight agents did parts of the work besides the coordinator, at most three at once. What worked:

- **Split by format, then by part of the game**: text, objects, music; later battles,
  cutscenes, sound. Each has its own files, its own code bank and its own asset numbers,
  assigned in advance.
- **A worktree per agent, and one who merges.** Agents hand over a patch made against a
  named commit, don't commit themselves, and state its cost in bytes of bank 0. Use
  `git apply --3way`. `git stash` on a moving branch caused conflicts.
- **Ask for a fixed kind of report**: what works, what was compared and in how many cases,
  **what wasn't checked**, and what to watch when merging. The honest "not checked" lists
  led to several finds.
- **Check a sample of what is reported.** The coordinator measured ten cases of one claim and
  it was wrong. Agents also corrected the coordinator.
- **Keep agents alive for later parts.** They know their area; a message with the next task
  is cheaper than a new start.
- **Write knowledge into the notes at once.** Long sessions get summarised, and only what is
  in files survives reliably. Scratch scripts need a comment saying what they do and
  what they need.
- Tell everybody about changes that affect them, such as a new start screen that every test
  script now has to pass.

## Working with the user

- **Show, don't tell.** A picture for each finished part, with the original beside it, kept
  the user able to steer. For sound, a film with labels worked where buttons in a page didn't.
- **Mock up before building** what is a matter of taste. The battle layout was approved from
  a picture.
- **Offer choices as finished samples.** The user could judge two versions of the drums at
  once by ear; a description would not have helped.
- **When the original is unpleasant or risky, keep it and add an option.** The fast flashes
  stayed the default, and `--soft-flashes` replaces them. Fast full-screen flashes can be
  dangerous for people with photosensitive epilepsy, so raise this early.
- **Correct yourself plainly.** Several things reported as working or planned turned out
  otherwise. Say so when you find out.
- A user's vague report ("an NPC changes its sprite") deserves a complete search: find the
  case, then check everything of the same kind, and say what you covered.

## Publishing

- **A web page is the best way to hand out a converter.** `web/build.py` packs the converter,
  the compiled engine and [Pyodide](https://github.com/pyodide/pyodide) into one file of 7.5 MB. It needs
  no server and no installation, takes about four seconds, and its ROM is identical to the
  command's. It works because the converter needs only Python's standard library: **avoid
  dependencies from the start.**
- Make privacy a fact, not a promise: a content security policy with `connect-src 'none'`
  stops the page from sending anything.
- Test in more than one browser engine. In WebKit, a page opened from a file couldn't read a
  `Blob`'s stream, and the page didn't start. Ubuntu's WebKitGTK package is enough to notice.
- GitHub publishes a branch named `gh-pages` as a website by itself.
- Before making a repository public, check its **whole history**: for personal details, for
  runs of bytes that are also in the ROM, and for phrases from the game's text.
- Keep the licences of what you include. GBDK's library has an exception for compiled programs.

## Mistakes and what they teach

| What happened | Cause | Lesson |
|---|---|---|
| Naming screen showed garbled portraits and no cursor; the user found it | Two copies of one constant, and a later change moved only one | Share constants. Look at old screens again after changing a layout |
| A walking object flashed into something else | One type has a single picture, the code assumed two | Check every type, not every kind of behaviour you know |
| Vehicle invisible, reported as working | DMA after the vertical blank; the check compared positions only | Compare pictures. Wait directly before the DMA |
| Wrong map data for x ≥ 512 | SDCC extended a sign | Test far from the start |
| The game couldn't be finished | Two events need "check" instead of "talk", and a lost battle left the player held | Play the whole route by script |
| Notes said worn equipment goes to the end of the bag, poison hurts while walking, quakes happen at doors | Concluded, not measured | Only [run] counts |
| Statistics grew too much at some levels | Signed comparison of bytes | Test the full range of a formula, not typical values |
| "This is never used up in 40 tries" | Buttons pressed in a fixed rhythm that matched the random number's timer | Vary the timing |
| Fight ended wrongly when the last blow hit the attacker; speed near 255 wrapped | Rare cases, met only in mass comparison | Compare hundreds of thousands of cases with a model |
| A table seemed to have 128 entries, later things got garbage names | It had 184 | Find where a table really ends |
| Asset directory overflowed at 259 entries | One asset per small record | Plan limits, combine small assets |
| Copying a saved game offered less than the original | The notes were wrong, and the port followed them | Check menus with every combination, full slots included |
| Holding B after running blocked A | Tests press one button at a time; people don't | Test with buttons held |
| Diagonal walking was missing, though the collision rules for it were in the notes | The notes had it for people on paths; nobody held two keys in the original | Try every combination of the D-pad there first, eight ways and the opposites |
| A night at the hotel was one instruction that filled up HP | Known only from the part of its code that was read; the picture and music were in calls below it | Watch every instruction run once, screen and sound included |
| White flicker at doors | Display switched off for loading | See [Video memory](#video-memory) |
| Test results from an old build | The compile had failed, or was still running | Delete the old output first; stop on errors |

## Not known yet

- The port has been played on one kind of flash cartridge, an EZ-Flash Junior, and its player
  saw no problems (December 2026). That was ordinary play, not a test of every part, and
  other cartridges are untried.
- Only one dump is supported. Other versions of the game will have other addresses. The
  decoders keep them in constants at the top of each file, so finding the new addresses
  is the work.
- Nobody has judged the difficulty at normal strength from start to end yet.

## Keeping this file useful

Add what cost you more than half an hour and would have been avoided by a sentence here. Say
what happened, why, and what to do instead. Give the version of the tool. If something here
turns out to be wrong, correct it rather than adding a contradiction. Leave out everything
that belongs to the game itself.
