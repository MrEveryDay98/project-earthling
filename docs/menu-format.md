# The command menu and character data

**[run]** = confirmed by running the original, **[code]** = only read.

The menu's code is in PRG bank 0x13 from 0x26178, its message numbers in a table at
0x26A87. The message for looking at an item is 1000 + the item's number. **[run]**

## Characters

64 bytes for each of seven characters. A new game starts with the copy at PRG
0x31E40; in RAM they are at 0x7440. The bytes 0x7408-0x740B hold the party, as
character numbers from 1. **[run]**

| Offset | Meaning |
|---|---|
| 01 | conditions: 01 cold, 02 poison, 04 puzzled, 08 confused, 10 asleep, 20 paralysed, 40 stone, 80 fainted |
| 02 | resistance: bit n + 1 is bit n of the pendant worn |
| 03, 05 | maximum HP and PP, u16 |
| 07, 09 | offense and defense, u16, with equipment |
| 0B-0F | fight, speed, wisdom, strength, force |
| 10 | level |
| 11 | experience, 3 bytes |
| 14, 16 | HP and PP, u16 |
| 20 | 8 items carried, without gaps |
| 28 | weapon, coin, ring, pendant |
| 2C | where the crumbs lead, packed like the saved position |
| 30 | known PSI, 8 bytes, a bit each, most significant first |
| 38 | name, 7 characters and a zero |

No condition costs HP while walking: 200 steps each with a cold, poison, both and
stone changed nothing. **[run]**

With any of the upper four conditions, a character can't use anything; the others can
still hand on or drop what they carry. **[run]**

## Items

8 bytes each from PRG 0x1800: u16 name, flags, equipment, field action, battle
action, u16 price. Records from 128 on are places and other things for sale, from
0xC0 on PSI.

- Flags: bits 0-5 who may use or equip it, bit 6 edible, bit 7 may not be sold or dropped.
- Equipment: 0, or bits 6-7 the slot and bits 0-5 the strength. "Use" puts it on, and
  the piece worn before takes its place in the bag. Weapons add to offense, coins and
  rings to defense. **[run]**

PSI records have the levels at which characters 1 and 2 learn them (0xFF: never)
instead of flags and equipment, and the PP cost in the last byte.

## Field actions

What an item is taken by the action unless noted. PSI costs its PP even when nothing
happens. **[run]** unless noted.

| Action | Effect |
|---|---|
| 01, 07 | event 0D for the object ahead; not used up |
| 05 | use: turns into item 3 and remembers this place; eat: 20 HP |
| 06 | use: as 01; eat: 15 HP |
| 08 | cancels the next 10 random battles with enemies below the level of character 1 |
| 0A-0F | 10, 20, 30, 60, 100, 1000 HP |
| 10 | 30 HP; can be used as often as the byte at 0x741F says |
| 11, 12 | cures poison, a cold |
| 13 | 20 PP; is used up one time in ten |
| 14, 15 | force, fight + 5 |
| 16-1A | speed, wisdom, strength, force, fight + 5 |
| 1B, 20, 21 | only text |
| 1E | takes the party to the place at PRG 0x26803; not used up |
| 1F | takes the party back to where the crumbs lead |
| 22 | shows the map, see [title-format.md](title-format.md) |
| 23 | plays song 1 |
| 25 | event 0C for the object ahead |
| 26 | travel to a chosen place, see below |
| 27, 28, 29 | 30, 80, 1000 HP |
| 2A, 2C, 2D | cures stone, poison, fainting (with full HP) |
| others | "nothing happened" |

Healing and curing ask for a target if the party has several members. Except for 2D,
they are in vain on somebody who has fainted.

Amounts other than 1000 vary. With `r` a random byte and `p` the entry `r / 2` of the
table at PRG 0x3F37D, `t = 64 * amount` becomes `(t ± t / 100 * p) / 64`, less if `r`
is odd. The random number generator is `x = x * 257 + 0x6375` in 16 bits; the byte is
the upper half. **[run]**

## Travelling by PSI

Action 26. **[run]** While event flag 254 is set, there is only a message (index 12 of
the menu's). Otherwise a menu lists the places whose event flags, 232-239, are set.
Their records are items 0x80-0x87: a name, and a position packed like the destination
of a door, with song and facing. After the message with index 0E the party starts to
run the way the player faces.

- The run has 40 steps, numbered from 5. The table at PRG 0x3CDB7 gives their speeds:
  step `n` takes `ceil(16 / (table[n] + 1))` frames, from 8 down to 1. The D-pad steers,
  also diagonally but not backwards, and takes effect a step late. Nobody can be
  touched, and there are no random battles.
- Doors and people block like walls, and the first blocked step ends the run: the
  picture is grey and shakes for 8 frames, and characters 1-5 who have not fainted are
  black with soot (sprite entry 0x8180) until a button is pressed. The PP are gone.
- From step 40 on nothing is in the way. 10 more steps follow, in which the party moves
  across the screen as fast as the map, and so leaves it.
- The screen is then blue (colour 0x22) while the place is loaded. The party arrives
  running, 23 steps with the speeds of steps 44, 42 ... 0. It just stops if it is blocked.
- Sounds: 1 at $07F4 at the start, 2 at $07F0 for a failure, 1 at $07F3 before the blue
  screen. The music is off until the end.

## Setup

The last command of the menu has four settings, which are saved with the game. **[run]**

| Address | Setting | Values | New game |
|---|---|---|---|
| `$743C` | B button | 08 run, 20 town map, 80 state | 08 |
| `$743D` | START button | the same | 20 |
| `$743E` | SELECT button | the same | 80 |
| `$743F` | speed of messages in battle, 1-5 | 08, 10, 20, 40, 80 | 20 |

- A battle message stays for `$7418` frames: 01, 11, 21, 31 or 41 (hexadecimal).
- The buttons work whenever A would open the command menu. B counts before SELECT if
  both are held. The map needs no item. **[code]** Indoors there is only message 1742.
  **[run]**
- "Run" works while its button is held, see "Ticks" in
  [objects-format.md](objects-format.md).

## In the port

START opens the menu (`engine/command.c`). A talks, and
checks what does not answer. A few things that answer have to be checked as well, two
of them to finish the game; for these the menu has Check. The state page shows PSI on
further pages with A, and other members with left and right.

START always opens the menu, so Setup has only B (run in a new game) and SELECT (town
map). The fourth setting is new: the battles' background, see
[battle-format.md](battle-format.md). It shares a byte with the message speed, so saves
from before it still fit, and have it off.

"Quick save" is new as well (`engine/saves.c`). It writes the same state as a proper save,
with where the player stands, to a place of its own, and leaves the point to return to
after a defeat alone. The menu only opens when nobody rides, walks in a scene or is led,
so nothing that the state lacks is going on. People who have moved are back where they
start, as after leaving the place.

Somebody who runs into a text or a battle can go on holding B: A works all the same, in
the original as well. **[run]** So `dialogue_release()` doesn't wait for B while it runs,
and `battle_wait()` doesn't take it for a wish to skip the message.

- 26: steps sideways at full speed take two frames instead of one, so all of it can take
  a second longer. With soft flashes the picture neither turns grey nor shakes.
- The generator is also stirred with the hardware timer.

## How this was checked

Every item that has a name was used, eaten, given, dropped and looked at in the original
and in the port: alone, with others, by and for somebody who has fainted, with a full
bag, by characters 1 to 4 and with other equipment on, 1426 cases. The messages and the
character records afterwards are the same in all of them. For this the table of
variations was zero in both; the formula was compared separately, 48 amounts.

PSI for the field was compared the same way in 57 cases, without the travelling one. The
only difference: the original skips a member that can't act, the port ignores the button.

Of 40 cases of using items and PSI on the objects that react to them, 38 have the same
messages, flags, bag and cash. The other two teach a melody, which did not work yet then;
one of them was compared later, with the same result.
