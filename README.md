# Project Earthling

A homebrew Game Boy Color port of *Mother* (*EarthBound Beginnings*), built from
your own legally acquired ROM.

This directory holds only a converter and an engine. It contains no graphics,
maps, text or music from the game; those are read from your ROM at build time.
Don't share the ROMs it builds, or commit them (`.gitignore` blocks the usual
file types).

## Build

Requires Python 3.9+ and [GBDK-2020](https://github.com/gbdk-2020/gbdk-2020/releases)
4.3 or newer.

```bash
export GBDK_HOME=/path/to/gbdk
```

```bash
python3 -m earthling build path/to/your-rom.nes
```

The result is `build/earthling.gbc`, an MBC5 ROM for any GBC emulator or flash
cartridge. Supported dump (hash of PRG+CHR, so header differences don't matter):

| Dump | SHA-1 |
|---|---|
| EarthBound Beginnings (USA, Europe) (Virtual Console) | `8e9bd7f4d3999c973c1f2c28a995311267586c87` |

The Famicom *Mother* ROM is not supported yet: its offsets have not been checked.

Other commands: `inspect ROM` describes a dump and prints its hash;
`sheet ROM` exports every tile to a PNG.

## Controls

| Button | Action |
|---|---|
| D-pad | Walk |
| A | Talk, check or open; confirm a choice; dismiss a message |
| B | Answer no; hold to print messages faster |
| Left/Right | Pick an answer |
| Select | Toggle the debug tile viewer (Left/Right: page, A: palette) |

## Status

Working: tiles, colours, the whole world map, area palettes, collision, doors,
the walking player, people and objects (standing, wandering, blocking), talking
to them, gift boxes and the dialogue window. The script is re-wrapped from 22 to
18 columns at build time.

Conversations run the source game's own scripts, including yes/no questions,
story flags (people appear and disappear with them), items and money. A script
stops early when it reaches something the engine cannot do yet: shops and other
menus, choosing a character or an amount, battles, characters walking in
cutscenes, party members joining, vehicles, storage, the bank and saving.

Decoded but not in the engine yet: music.

Not working yet: trembling objects, character names in messages, the credits,
the command menu, battles, sound effects and saving. Map pieces that change with
the story stay in their new-game state, and doors the story locks are always
open.

## Layout

- `earthling/`: the converter. `world.py`, `objects.py`, `text.py` and `music.py`
  decode the ROM, `items.py` and `actors.py` prepare the item
  table and map objects,
  `dialogue.py` re-wraps the script, `convert.py` lists the assets, `pack.py`
  links them behind the engine.
- `engine/`: the GBDK engine. All code stays in bank 0; assets start at bank 4.
- `docs/`: the source ROM's data formats.

## Tests

```bash
python3 -m unittest discover -t . -s tests
```

The tests use a synthetic ROM with original content. The engine tests also need
GBDK and `pip install pyboy`, and are skipped without them. Set `EARTHLING_ROM`
to your dump to add a random walk through the real world, checked tile by tile.
