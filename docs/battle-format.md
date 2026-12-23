# Battles

**[run]** = confirmed by running the original, **[code]** = only read, **[?]** = unknown.
Decoder: `earthling/battle.py`. Characters, items, PSI records, the variation of
amounts ("varied" below) and the random number generator are in
[menu-format.md](menu-format.md). `r` is a fresh random byte in every formula.

The battle code is in PRG bank 0x17 at `$A000`, its data in bank 0x16 at `$8000`
(PRG 0x2C000). All pointers in that data are CPU addresses.

## Enemies

122 records of 32 bytes at PRG 0x2C000. **[run]**

| Offset | Meaning |
|---|---|
| 01 | conditions it starts with |
| 02 | resistance, see below |
| 03, 05 | HP and PP, 10 bits |
| 07, 09 | offense and defense, 10 bits |
| 0B-0F | fight, speed, wisdom, strength, force |
| 10-17 | 8 actions; each turn draws one |
| 18 | name, pointer into bank 0 |
| 1A, 1C | experience and money, u16 |
| 1E | item it may leave, 0 for none |
| 1F | 1 KiB CHR bank with its tiles |

The upper 6 bits of the four 10-bit values describe looks and defeat:

| Byte | Bits | Meaning |
|---|---|---|
| 04 | 4-7 | shape |
| 04 | 2-3 | background palette |
| 06 | 2-7 | overlay, 0 for none |
| 08 | 5-7 | rows it is raised above its shape's place |
| 08 | 2-4 | last act: 1 performs action 0x19 when beaten, 2 action 0x1A |
| 0A | 2-4 | defeat message, 0x79 + n |

Resistance: 01 weak to sprays (the only weakness), 02 beam, 04 confusion, sleep and
similar, 10 thunder, 20 freeze, 40 fire, 80 cancels the weakness to sprays. 08 is set
for 13 enemies, but nothing reads it **[?]**.

## Groups

165 records of 10 bytes at PRG 0x2CF98. Battle numbers in scripts and encounter lists
are indexes into it. **[run]**

- Four places of 2 bytes: enemy (0xFF: empty), then bits 0-2 the letter behind the
  name and bit 7 "waiting", absent until another enemy calls for help.
- Byte 8: bits 5-7 kind, bits 0-4 formation. Byte 9: bits 0-3 palette set, bits 4-7
  song, where 5 stands for song 0x2C.

| Kind | Rules |
|---|---|
| 0 | normal |
| 1 | duel: only the first member fights. Ends after 4 rounds, or when that member's HP drop below a quarter. Damage is `(r & 7) \| 4`, critical `(r & 15) \| 8` |
| 2, 3, 4 | the enemy can't be hurt. Hits show `r & 3`, or `r & 63` from character 6 |
| 3 | also: enemies attack character 6 first, whose defeat runs action 0x88 and makes the battle normal |
| 4 | also: enemies attack characters 1, 2, 4 first. Losing is part of the story |
| 5, 6 | the final battle, see below |

## Graphics

An enemy is a rectangle of background tiles from its CHR bank. Shape n: pointer at PRG
0x2D60A + 2n to rows, columns, first row, then the tile numbers row by row. The top is
at pixel line `(12 + first row - raised) * 8`. The left column is the byte at PRG
0x2CF40 + 4 * formation + place. **[run]**

Palette sets are 32 NES colours at PRG 0x0E81 + 32n: four background, four sprite
palettes.

Overlays are sprites on top. Overlay n at PRG 0x2D7C8 + 3n: sprite count and a frame
pointer in the format of map objects ([objects-format.md](objects-format.md)).
`dx - 16, dy - 16` is relative to the enemy's top left corner. Bits 6-7 of the tile
select CHR bank 0x78, 0x79, 0 or 1. **[run]**

## Random battles

Checked after every step, unless the party rides or a script moves it.

1. `e` is the byte at PRG 0x29593 + object list of the sector. 0: no battles.
2. If `e & 7` is 0, `e` becomes the byte `e >> 3` of the save state at 0x7400.
3. There is a battle if `r` is below the byte at PRG 0x2958A + min(`(e & 7) + c`, 8).
   `c` counts the battles since the area was entered, up to 2. Areas without battles
   clear it.
4. The battle is entry `r >> 4` of the 16 at PRG 0x29200 + `(e & 0xF8) * 2`, drawn
   again while it is 0. **[run]**

The repellent's counter prevents a battle, and goes down by one, if the battle's level
is below that of character 1. That level is the byte at PRG 0x324F2 + index, the index
the byte at PRG 0x32504 + battle. **[run]**

## A fighter

RAM 0x600 + 0x20 * slot; slots 0-3 are the party, 4-7 the enemies.

| Offset | Meaning |
|---|---|
| 00 | present |
| 01, 02 | conditions, resistance |
| 03, 05, 07, 09 | HP, PP, offense, defense, u16 |
| 0B-0F | fight, speed, wisdom, strength, force |
| 10-17 | enemies: actions. Party: 10 bag slot of the item used, 11 character number |
| 18 | pointer to its record |
| 1A | bits 2-4 letter, bits 0-1 place |
| 1C, 1D | target and action, FF once done |
| 1E | 80 blinded, 40 PSI blocked, 20 roped, 10 shield, 08 guarding, 04 reflecting, 02 asthma, 01 waiting |

Condition 04 here means the turn is always lost. Poison does nothing in battle.
Characters 6 and 7 act by themselves.

## A round

1. In slot order everyone who is present, has none of the conditions F4 and is not
   roped chooses an action. An enemy draws one of its 8. Its target is a random
   standing fighter of the right side, but character 7 always comes first.
2. Up to 8 turns: everyone whose action is not done draws their speed, varied. The
   highest goes next; on a tie the later slot. Action 0x5E goes before all others.
3. The battle can end before the first turn and after each one. It also ends after
   256 rounds. **[run]**

What a turn's start does, in this order:

| State | Result |
|---|---|
| fainted, stone, paralysed | turn lost |
| asleep | wakes if `r < 32`; the turn is lost either way |
| condition 04 | turn lost |
| asthma | turn lost, except for action 0x76, which cures it |
| roped | gets free if `r < 64`; the turn is lost either way |
| confused | acts, on random targets |

## Action scripts

137 actions, pointers at PRG 0x2D7FB. What a player may aim an action at is 2 bits each
at PRG 0x2DEC7, highest first: 0 no choice, 1 own side, 2 opponent. **[run]**

| Code | Effect |
|---|---|
| 00 | end, or return |
| 10 | redraw the target |
| 11 | the target leaves; if it is a member, the party flees |
| 12, 13 | an enemy blinks; the party's box shakes |
| 14, 15 | a waiting enemy joins; the two differ in their texts |
| 16 | ends the battle without a winner |
| 17-1B | as 12 or 13, depending on the target, with a coloured background |
| 2x psi | pays for a PSI. Ends the script if it is blocked or PP are short |
| 3x item | names the item; 31 also takes it from the bag |
| 4x n | effect n |
| 5x | target: 0 keep, 1 as chosen, 2 the opponents' first slot, 3 the own side's, 4 oneself, 5 own side even if confused, 6 the next slot |
| 60 n | amount = plain attack; `n` is ignored |
| 61 n | amount = offense; `n` is ignored |
| 62 n | amount = n |
| 63 | speech of the final battle |
| 64 n | sets elements, in the bits of the resistance |
| 65 | check |
| 66 n | sound of an attack: cue 1, an enemy's 15; `n` is ignored |
| 67 n | cue for later: when the item is named or the PSI paid for (2x, 3x) |
| 69 n | cue n |
| 68 n | message n |
| 7c addr | jump if condition c holds |
| 8c addr | jump if it doesn't |
| 9x addr | call |
| Ax addr | jump |
| Bn | repeats what follows, up to its 00, n times |
| C0, C1 item | the item breaks if `r < 32` |
| C2 item | takes one from the bag of herbs |

Confusion turns target 1 into any standing fighter, and 2 and 3 into the other side if
`r >= 128`.

| c | Condition |
|---|---|
| 0 | user and target stand |
| 1 | the target dodges |
| 2 | critical hit |
| 3 | a blinded user misses, `r < 128` |
| 4 | the party attacks from the tank |
| 5 | the target carries item 0x68 |
| 6 | the target stands |
| 7 | the target is weak to sprays |
| 8 | `r < 128` |
| 9, A | the target has resistance bit 80, 04 |
| B | the battle was started by a script |
| C | the target acts by itself |
| D | this is the final battle |

## Formulas

All **[run]**. `F` is fight, `W` wisdom; capital `A` is the user, `T` the target.

- Plain attack: `O - D / 2` if offense `O` is at least defense `D`, otherwise
  `(3 * O - D) / 4`; at least 1.
- Dodge: `r <= max(0, (256 + F_T - F_A) / 2 - 102)`. Never if the target is asleep,
  paralysed, stone or blinded, or if the party is in the tank.
- Critical: `r < max(0, (256 + F_A - F_T) / 2 - 102)`; the amount is then the offense.
- Damage: the amount varied, then halved for each of shield, guard and matching
  resistance; at least 1. A reflecting target sends it back to the user.
- After a hit that leaves the target standing, confusion and sleep each end if `r < 64`.
- Conditions: work if `r < 256 * (W_A - X / 2) / W_A`, with `X` the target's strength for
  blindness, poison and paralysis, its force for the others. A result of 256 counts as
  0, so targets with `X` below 2 are immune.

## Effects

| n | Effect |
|---|---|
| 00, 01, 05 | HP, PP by the amount; all HP |
| 02 | speed by the amount |
| 03, 04 | offense, defense by its starting value, varied; up to twice that value |
| 06 | damage |
| 07 | defense down by the amount; elements count |
| 08 | fight down by the amount |
| 09 | beats the target |
| 0A | leaves the target 1-4 HP |
| 0B, 0C | offense, defense down by half the starting value, varied |
| 0D | experience: added at once for a member |
| 0E, 0F | beats the user; the user loses the amount |
| 10, 11 | offense of the user, of the target, up by the amount |
| 12, 13, 14, 15, 16 | blinds, poisons, confuses, puts to sleep, paralyses |
| 17 | blocks PSI, if the target has any PP |
| 18 | guard, until the next round |
| 19, 1A | shield, reflection |
| 1B | rope |
| 1C | stone, and defense as in 04 |
| 1D | asthma, for character 1 only |
| 1E | condition 04 |
| 1F, 20, 21, 22, 23, 24, 26 | ends poison, sleep, paralysis, asthma, confusion, shield, stone |
| 25 | revives with all HP |
| 27 | moves up to 10 PP to the user |
| 28 | takes the first edible item |
| 29 | the song |
| 2A | confuses without a chance to resist |

Amounts are varied. The limit for speed is twice the starting value modulo 256, so
speed can't rise from 128 on. That looks like an oversight in the original. **[run]**

## The end

| Result | Cause |
|---|---|
| won | no enemy is present |
| lost | no member who doesn't act by themselves can act; paralysis and stone count |
| fled | half of the tries. Impossible if a script started the battle |

Only a victory gives experience, money and items.

- Everyone standing gets the sum of the experience divided by their number, rounded up.
- Level `L` ends at `(L + 1)² * (L + 2) * g / 256`; `g` is byte 0 of the character's
  growth record (PRG 0x1DC0, 8 bytes each; bytes 3-7 are the gains). The last level is 99.
- A new level adds `((r >> 6) + gain) / 2` to fight, speed, wisdom, strength and force,
  up to 255. Offense also rises by the gain in fight, defense by that in speed.
- Maximum HP move towards strength + min(255, strength + 20), maximum PP towards
  1.5 * force: up by `(r >> 4) * pace / 16`, where pace is twice the difference, at most
  16, and 2 if the goal is already passed. The current HP and PP stay.
- After every battle not started by a script, won or not, characters 1 and 2 learn
  each unknown PSI below their level if `r < 64`.
- An item is left with a chance of 2^k / 256: `k` is the position from the top (1-3) of
  the highest bit set in the upper byte of its price, with 1/16 (`k = 4`) for everything
  below 0x2000. It goes to the first member with room.
- Money goes to the bank account.
- After a defeat character 1 has all HP and no PP, the others stay fainted, 6 and 7
  leave, half the cash is lost, and the party goes to one of two places at PRG 0x3D96F
  (packed like the saved position; the second is for one of the story's battles),
  then takes a step ahead, onto something that starts a script. Giving up goes back
  to the saved game instead.

## The final battle

Kinds 5 and 6. The enemy's action is a speech, one message at a time from 0x96 on.
After 0x9D the kind becomes 6, and from then on each song shows the next message. The one
after 0xA8 ends the battle. **[run]**

## Messages

The u16 at PRG 0x1081 + 2n is the text number of message n, for 172 messages; 0xFF is
1300 + enemy instead. Codes 0x0580 and 0x0588 insert user and target, 0x0590 the amount
or item ([text-format.md](text-format.md)).

| n | Used for |
|---|---|
| 03, 0D, 0E, 8F | start, victory, defeat, the defeat of kind 4 |
| 04-0C | attacks, dodging, critical hits, damage |
| 0F-11 | beaten fighters |
| 12, 55 | no effect |
| 13-39, 3B, 3D-4F | what actions and effects do |
| 3A, 3C, 46, 47, 56, 68, 1C, 8B, 8E | start of a turn |
| 43, 44 | running away and failing |
| 50-54 | misses, blocked or reflected actions, too few PP |
| 57-62, 66-74, 76-7A, 81, 8D | more actions and effects; 6A-6F check |
| 63-65, 75, 91 | using items and PSI |
| 79-80 | an enemy's defeat |
| 82-8A, 8C | levels, PSI, found items |
| 90, 93-95 | what checking a special enemy says |
| 92 | after the last round |
| 96-AB | the final battle |

6E, for resistance to beams, is never shown.

## How this was checked

The original ran in an emulator with patches that record every random number.

- Graphics: all 164 battles drawn from the decoded data match the original's
  screen, as do 10 groups with waiting members put in view.
- Enemies: 292 of 293 enemies start with the values of their records. The other
  is in the duel, where the game sets HP to 65535.
- Random battles: 4727 steps, 159 battles and 18 prevented, all as predicted.
- Rounds: a model of these rules was given the same start and random state. Over 3000
  rounds with random parties, enemies, actions and conditions, plus two complete final
  battles, every value and message was the same. Every action ran at least once.
- The end: 202 victories with 393 new levels, and 14 defeats, all as predicted.

- A further 63 ends of battles, with character 5 and with levels up to the limit of 99.
- Escapes: characters 1 and 2 learned a PSI after all 7 that succeeded.

Not run: characters 6 and 7 gaining levels.

## The scenes before and after the final battle

Battle A2 calls bank 14 at `$9779` first, wherever it was started. The picture is made of
four name tables below each other in CHR banks 54-57, with tiles from banks 50-53. The top
ten rows are the ground; the ship is further down, 120 rows with what the ending shows. A
split at line 159 keeps the ground in place while the rest scrolls.

1. All colours go to 38 in four steps, for about 100 frames altogether. Song B starts, the
   party stands on the horizon and looks up, and the picture appears in four steps.
2. The script at `$99C2` runs: pairs of a number of frames and a mode, ended by 0.
3. The music stops. 180 frames later the picture goes black, and after about 70 frames the
   battle starts, without the white frame and the circle.

| Mode | Meaning |
|---|---|
| bit 7 | the picture moves by a line every 4 frames |
| bit 6 | down instead of up |
| bit 5 | by a line every frame instead, and twice as fast with each further pair that has this bit |
| bit 2 | the picture shakes: 2 pixels to the side and back, every other frame, each time with noise effect 0A |
| bits 0-1 | first the background colour is number 1-3 at `$9A05` for 2 frames |

Only bits 7, 0 and 1 are used here: 176 lines in 704 frames, with seven flashes.

The movement stops at line 80 going down, and going up when row 120 is at the top, 960
lines in all. What is below the picture is blank.

After a victory `$14:97A3` shows the same place again, with the ship up. **[run]**

1. Song B starts and the script at `$99D5` runs: the ship sinks.
2. The music stops and the script at `$99E0` runs: everything shakes.
3. Noise effect 9 and effect 1 for both pulses start, and with the script at `$99E9` the
   whole ship rushes past, upwards, four times as fast in the end.
4. The picture goes black, and the [ending](ending-format.md) starts.

## Flashes

Measured in the original at 60 frames per second:

| When | Colours |
|---|---|
| start | one white frame, then a black circle grows for about 45 frames |
| coloured hit on an enemy | 3 times colour and black, 3 frames each: 20 changes per second |
| coloured hit on the party | 10 times colour and black, 2 frames each: 30 changes per second |
| song | another pale colour every 6 frames, 8 in turn: 10 changes per second |

## Sounds

A cue is a sound and a number of frames to wait after it. The 22 cues are at PRG
0x2DEE9, 4 bytes each: kind (0 noise, 1 pulse, 2 triangle, 3 both pulses), number (see
[music-format.md](music-format.md)), frames, unused. Cue 0 is none. Besides the scripts,
the rules use these: **[run]**

| Cue | When |
|---|---|
| 2, 16 | an enemy, a member is hit |
| 4 | a story battle is lost |
| 9 | offense, defense or speed rises |
| 10 | HP or PP rise, an ailment ends, a shield or reflection appears, revived, experience gained |
| 21 | a member faints |

An enemy that is beaten makes noise 6. After a battle, a found item makes pulse 6 and a
learned PSI pulse 9.

## In the port

- `fights.py` converts the data: ASSET_BATTLE 0 has enemies, groups, shapes, overlays,
  names, actions and encounters, 1 the messages, re-wrapped.
- `battle.c` runs the rounds (bank 8). `battle_menu.c` has the choices, `battle_screen.c`
  the picture, `battle_end.c` the end and random battles (bank 10). All are called from
  `battle_run()`, and `battle_meet()` decides after each step whether a battle starts.
- The rules and texts are the original's. The random numbers aren't.
- The screen has 20 columns instead of 32, so groups are moved closer together, the
  farther ones raised behind the others, if they don't fit side by side.
- What Setup can put behind the enemies isn't in the original. `backgrounds.py` makes it and
  `background.c` shows it:
  - The enemies are on the background layer, so bending that with the scroll registers
    would bend them too. Instead 32 frames of 2x4 tiles, which repeat all over the
    screen, are drawn when the ROM is built. The display's interrupt copies the next one
    with the DMA every third time. That takes no time worth mentioning.
  - Where the pattern meets an enemy, "edges" have both. They keep an outline of one black
    pixel, and all black that the enemy encloses. A tile has four colours. If the enemy
    leaves one of its three unused there, the pattern takes it, in a copy of the palette.
    Up to five palettes are free, and the converter picks those that help most. If the
    enemy needs all three, the tile only has the pattern with a hole, and a sprite shows
    the enemy's own tile in it.
  - Ten sprites fit in a line and 40 in all, so in 12 of the 165 battles some tiles stay
    black, those with the least background (`_black()`): at most 12 pixels each.
  - Sprites are see-through where they are black. Where enemies overlap, the edges
    behind therefore leave out both enemies (`load_covers()`).
  - Sprites can't use the tiles of a third kind of enemy, so these are copied to places
    that the first two leave unused.
  - At most 112 edges have to be drawn again for each frame, 24 each time the interrupt
    comes. They are in WRAM bank 2.
  - The enemy that comes first chooses the pattern. The colour is one of the NES's darkest,
    with a hue that the enemies lack.
- Flashes have the original's colours and speed, or with `--soft-flashes` a quarter of
  the colour that comes and goes slowly in the same time. All of them go through
  `tint()` in `battle_screen.c`.
- The scenes before and after the final battle are ASSET_BATTLE 2, made by `ship.py` and
  shown by `ship.c`. The ground is the window layer and the ship the background, so the picture
  needs no split. The lines where they meet are the source's, but the ship's widest part
  is 40 pixels narrower, and it is centred. Its flashes follow `--soft-flashes` too.
