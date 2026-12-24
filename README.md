# Project Earthling

A homebrew Game Boy Color port of *Mother* (*EarthBound Beginnings*), built from
your own legally acquired ROM.

This repository holds only a converter and an engine. It contains no graphics,
maps, text or music from the game; those are read from your ROM at build time.
Don't share the ROMs it builds, or commit them (`.gitignore` blocks the usual
file types).

**To just play, use the [builder page](https://mreveryday98.github.io/project-earthling-builder/):**
drop your ROM on it and save the result. Nothing is uploaded or installed. What follows
is for building it yourself.

This is a fan project. It is not connected with, or endorsed by, Nintendo.

## Build

Requires Python 3.9+ and [GBDK-2020](https://github.com/gbdk-2020/gbdk-2020/releases)
4.3 or newer.

```bash
export GBDK_HOME=/path/to/gbdk
```

```bash
python3 -m earthling build path/to/your-rom.nes
```

Add `--soft-flashes` to replace the original's full-screen flashes, in cutscenes and
battles, with slow, pale tints. Fast flashes can be dangerous for people with
photosensitive epilepsy; the soft ones have not been tested with any medical standard.

The result is `build/earthling.gbc`, an MBC5 ROM for any GBC emulator or flash
cartridge. Supported dump (hash of PRG+CHR, so header differences don't matter):

| Dump | SHA-1 |
|---|---|
| EarthBound Beginnings (USA, Europe) (Virtual Console) | `8e9bd7f4d3999c973c1f2c28a995311267586c87` |

The Famicom *Mother* ROM is not supported yet: its offsets have not been checked.

### On an EZ-Flash Junior

The game is written to suit this cartridge, and has been played on a real one without problems.
It is 1 MB, and saves are 8 KB. According to the source code of the cartridge's menu:

- Saving in the game only fills the cartridge's memory. The menu copies it to the SD card
  **the next time the console is switched on**: it shows `BACKUPSAVE`, and **A** makes the
  copy. After **B**, the next start of the game brings back the older save from the card.
- The save is found by the ROM's file name. Give a new build the same name as the old one.

### The web page

`web/build.py` makes a page that builds the ROM in the browser, for people without
Python and GBDK. They drop their ROM, or a zip file with it, on the page.

```bash
python3 web/build.py
```

The result, `build/earthling-builder.html`, is one file of 7.5 MB that works without a
server or the internet. It holds the converter, the compiled engine and
[Pyodide](https://github.com/pyodide/pyodide) (downloaded once, and checked), but
nothing of the game, and it can't send the player's ROM anywhere. Tested in Chromium and
WebKitGTK. Whoever passes the page on should add `web/LICENSES`, for Pyodide and Python.

Other commands: `inspect ROM` describes a dump and prints its hash;
`sheet ROM` exports every tile to a PNG.

## Controls

| Button | Action |
|---|---|
| D-pad | Walk, in eight directions |
| A | Talk, check or open; confirm a choice; dismiss a message |
| B | Answer no; hold to walk twice as fast, or to print messages faster |
| Left/Right | Pick an answer |
| Start | Open the command menu (its Check examines what also talks); finish a name; skip the intro |
| Select | Open the town map |

## Status

Working: tiles, colours, the whole world map, area palettes, collision, doors,
the walking player, people and objects (standing, wandering, blocking), talking
to them, gift boxes, the dialogue window and music. The script is re-wrapped from
22 to 18 columns at build time.

The game starts with the original's title, music, naming screen and intro text. The
title leads to three slots for saved games, which can be copied and erased.

Conversations run the source game's own scripts, including yes/no questions,
story flags (people appear and disappear with them), items, money, shops, the
bank, storage and saving (on the cartridge).

Battles follow the original's rules: random ones and those of the story, all actions,
items and PSI, automatic fighting, running away, experience, levels, found items and
defeat, the scenes before and after the final battle, and the ending with the credits.

People walk about in cutscenes and lead the player along, party members join, leave
and walk behind the player, and the train, aeroplane, tank and boat work. So do the
concert and the scenes with melodies.

START opens the command menu: goods, PSI, state, check, setup and quick save. Setup gives
B and SELECT other functions (state, map or run) and sets how long battle messages stay.
Every item and PSI has its effect outside battle; travelling by PSI needs a run-up,
which the D-pad steers. The town map is shown at its full size; scroll it with the
D-pad.

All 52 songs are converted. The first room, doors, scripts and battles choose the
song. The two drum samples are imitated with noise. All sound effects are converted by
running the original's sound driver, and play where the original plays them.

Two things are new, and change nothing unless they are used:

- **Quick save**, in the menu, saves the game anywhere. The title then offers "Quick"
  beside "Continue", which still goes on from the last proper save. Each slot has its own.
- **Battle background**, in Setup, puts a pattern behind the enemies, still or moving. New
  games begin with "Off", the original's black. The patterns and motions follow
  MrEveryDay98's *GB Battle Backgrounds* for GB Studio, in the original's darkest colours.
  They don't flash, but they do move; nobody has tested them for photosensitive epilepsy.

## Layout

- `earthling/`: the converter. `world.py`, `objects.py`, `text.py` and `music.py`
  decode the ROM, `items.py`, `party.py`, `actors.py` and `songs.py` prepare items,
  characters, map objects and songs, `sounds.py` and `cpu.py` the sound effects,
  `dialogue.py` re-wraps the script, `battle.py` decodes battles and `fights.py`
  prepares them, `backgrounds.py` draws what can be behind them, `title.py` prepares the
  screens before the game and the town map, `ending.py` those after it, `convert.py`
  lists the assets, `pack.py` links them behind the engine.
- `engine/`: the GBDK engine. Code is in bank 0 and even banks up to 12; assets start at
  bank 16.
- `web/`: the page that builds the ROM in the browser. `earthling/page.py` is what it runs.
- `docs/`: the source ROM's data formats, and [lessons learned](docs/lessons-learned.md), for
  anyone who starts a similar project.

## Tests

```bash
python3 -m unittest discover -t . -s tests
```

The tests use a synthetic ROM with original content. The engine tests also need
GBDK and `pip install pyboy`, and are skipped without them. Set `EARTHLING_ROM`
to your dump to add a random walk through the real world, checked tile by tile.

## Licence

The code and notes in this repository are under the [MIT licence](LICENSE). It doesn't
cover *Mother* / *EarthBound Beginnings*, or ROMs built from it: those belong to their
owners. Pyodide and Python, which `web/build.py` puts into the page, have their own
licences, in `web/LICENSES`.
