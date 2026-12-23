"""Decodes the source game's battle data and states its battle formulas.

Format notes: docs/battle-format.md. Items and the record of a character are
described in docs/menu-format.md.
"""
from typing import NamedTuple

from .world import BANK, GROWTH, SPRITES, u16

BATTLE = 0x16 * BANK  # mapped at 0x8000 during battles
ENEMIES, ENEMY_COUNT = BATTLE, 122  # 32 bytes each
POSITIONS = BATTLE + 0x0F40  # 22 formations of four tile columns
GROUPS, GROUP_COUNT = BATTLE + 0x0F98, 165  # 10 bytes each
SHAPES = BATTLE + 0x160A  # 16 pointers to tile arrangements
OVERLAYS = BATTLE + 0x17C8  # sprites drawn over an enemy, 3 bytes each
ACTIONS, ACTION_COUNT = BATTLE + 0x17FB, 137  # pointers to action scripts
ACTION_TARGETS = BATTLE + 0x1EC7  # 2 bits per action
PALETTES = 0x0E81  # 16 sets of 32 bytes
MESSAGES, MESSAGE_COUNT = 0x1081, 172  # u16 text number per battle message
PSI, PSI_COUNT = 0x1E00, 64  # 8 bytes each
VARIATION = 0x3F37D  # percentage per half random number
ENCOUNTER_LISTS = 0x29200  # 16 battle numbers each
ENCOUNTER_RATES = 0x2958A  # per rate 1-8: battles in 256 steps
ENCOUNTER_AREAS = 0x29593  # per object list
REPEL_LEVELS = 0x324F2  # 18 levels, then an index into them per battle

NOBODY = 0xFF
BASE_LINE = 12  # nametable row of an enemy's first row


class Enemy(NamedTuple):
    name: bytes  # characters, see text.char()
    status: int  # conditions it starts with; 0 for all
    resist: int  # RESIST_* bits
    hp: int
    pp: int
    offense: int
    defense: int
    fight: int
    speed: int
    wisdom: int
    strength: int
    force: int
    actions: tuple  # 8 action numbers, one is drawn at random every turn
    exp: int
    money: int
    item: int  # it may drop this; 0 = nothing
    chr_bank: int  # 1 KiB CHR bank
    shape: int
    palette: int  # which of the formation's background palettes
    raised: int  # rows it hovers above its shape's normal position
    overlay: int  # sprites drawn over it, 0 = none
    last_act: int  # LAST_ACTS key: what it does when beaten
    defeat: int  # chooses the message that reports its defeat


class Member(NamedTuple):
    enemy: int
    letter: int  # 0 = none, 1 = A, ... shown behind its name
    waiting: bool  # absent until another enemy calls for help


class Group(NamedTuple):
    members: tuple  # four places: Member or None
    kind: int  # KIND_*
    formation: int  # positions() index
    palettes: int  # palettes() index
    song: int


# Group kinds. In all but the first, enemies can't be hurt normally.
KIND_NORMAL, KIND_DUEL = 0, 1
RESIST_SPRAY_WEAK, RESIST_BEAM, RESIST_MIND, RESIST_THUNDER = 1, 2, 4, 16
RESIST_FREEZE, RESIST_FIRE, RESIST_ALL_STATUS = 32, 64, 128
LAST_ACTS = {1: 0x19, 2: 0x1A}  # action it performs instead of just vanishing


def _name(prg, pointer):
    start = pointer - 0x8000
    return prg[start:prg.index(0, start)] if start > 0 else b""


def enemies(prg):
    out = []
    for number in range(ENEMY_COUNT):
        r = prg[ENEMIES + number * 32:][:32]
        hp, pp, offense, defense = (u16(r, i) for i in (3, 5, 7, 9))
        # The unused upper six bits of these four describe its looks.
        out.append(Enemy(
            _name(prg, u16(r, 0x18)), r[1], r[2],
            hp & 1023, pp & 1023, offense & 1023, defense & 1023, *r[0x0B:0x10],
            actions=tuple(r[0x10:0x18]), exp=u16(r, 0x1A), money=u16(r, 0x1C),
            item=r[0x1E], chr_bank=r[0x1F], shape=hp >> 12,
            palette=hp >> 10 & 3, overlay=pp >> 10, raised=offense >> 13,
            last_act=offense >> 10 & 7, defeat=defense >> 10 & 7))
    return out


def groups(prg):
    """The battles that script opcode 0x44 and the encounter lists name."""
    out = []
    for number in range(GROUP_COUNT):
        r = prg[GROUPS + number * 10:][:10]
        members = tuple(
            None if r[i] == NOBODY
            else Member(r[i], r[i + 1] & 7, bool(r[i + 1] & 0x80))
            for i in range(0, 8, 2))
        song = r[9] >> 4
        out.append(Group(members, r[8] >> 5, r[8] & 31, r[9] & 15,
                         0x2C if song == 5 else song))
    return out


def positions(prg, formation):
    """Tile column of each of a group's four places."""
    return tuple(prg[POSITIONS + formation * 4:][:4])


def palettes(prg, number):
    """32 NES colours: four background, then four sprite palettes."""
    return prg[PALETTES + number * 32:][:32]


def shape(prg, number):
    """(first row, rows of tile numbers 0-63 in the enemy's CHR bank)."""
    at = BATTLE + u16(prg, SHAPES + number * 2) - 0x8000
    rows, columns, first = prg[at:at + 3]
    return first, [prg[at + 3 + r * columns:][:columns] for r in range(rows)]


def overlay(prg, number):
    """[(dx, dy, tile, attributes)] relative to the enemy's top left corner.

    Tiles are in the sprite half of the pattern table; attributes are the
    NES's: palette, priority and flips.
    """
    if not number:
        return []
    count, pointer = prg[OVERLAYS + number * 3], u16(prg, OVERLAYS + number * 3 + 1)
    at = SPRITES + pointer - 0x8000
    layout, first_tile, selector = u16(prg, at), prg[at + 2], prg[at + 3]
    out = []
    for i in range(count):
        dx, dy, flags, tile = prg[SPRITES + layout - 0x8000 + i * 4:][:4]
        out.append((dx - 16, dy - 16, (tile + first_tile * (flags >> 4 & 1)) & 255,
                    flags & 0xE0 | selector >> (flags & 3) * 2 & 3))
    return out


class Encounters(NamedTuple):
    rate: int  # 1-8, index of encounter_rates(); 0 = no random battles
    battles: tuple  # 16 equally likely battles; 0 = draw again
    saved: int  # offset in the save state of the byte that decided, or None


def encounter_rates(prg):
    """Battles in 256 steps for rate 0 (none) to 8."""
    return (0,) + tuple(prg[ENCOUNTER_RATES + 1:][:8])


def encounters(prg, state):
    """[Encounters] per object list, given the 64 bytes of the save state."""
    out = []
    for value in prg[ENCOUNTER_AREAS:][:64]:
        saved = None
        if value and not value & 7:
            saved = value >> 3
            value = state[saved]
        battles = prg[ENCOUNTER_LISTS + (value & 0xF8) * 2:][:16] if value else b""
        out.append(Encounters(value & 7, tuple(battles), saved))
    return out


def repel_levels(prg):
    """Per battle: from the level above this one, the repellent prevents it."""
    levels = prg[REPEL_LEVELS:][:18]
    return [levels[i] for i in prg[REPEL_LEVELS + 18:][:GROUP_COUNT]]


# What an action's target may be; players choose it, enemies draw it.
NO_CHOICE, OWN_SIDE, OPPONENT = range(3)


def action_targets(prg):
    return [prg[ACTION_TARGETS + (i >> 2)] >> 6 - 2 * (i & 3) & 3
            for i in range(ACTION_COUNT)]


def action_starts(prg):
    """Bank addresses of the action scripts, for instructions()."""
    return [u16(prg, ACTIONS + i * 2) for i in range(ACTION_COUNT)]


def instructions(prg, start):
    """{address: (opcode, operand)} of all code reachable from start.

    The operand is None, a byte, or an address in the bank for jumps and calls.
    """
    out, todo = {}, [start]
    while todo:
        at = todo.pop()
        while at not in out:
            offset = BATTLE + at - 0x8000
            opcode = prg[offset]
            kind = opcode >> 4
            if kind in (0, 1, 5, 11):
                size, operand = 1, None
            elif kind in (2, 3, 4, 6, 12):
                size, operand = 2, prg[offset + 1]
            elif kind in (7, 8, 9, 10):
                size, operand = 3, u16(prg, offset + 1)
                todo.append(operand)
            else:
                raise ValueError(f"unknown battle opcode {opcode:#x} at {at:#x}")
            out[at] = opcode, operand
            if kind in (0, 10):
                break
            at += size
    return out


def messages(prg):
    """Text number per battle message; 0xFF shows 1300 + the enemy instead."""
    return [u16(prg, MESSAGES + i * 2) for i in range(MESSAGE_COUNT)]


class Psi(NamedTuple):
    name: bytes
    levels: tuple  # characters 1 and 2 may learn it above this level
    field: int  # field action
    action: int  # battle action
    cost: int


def psi(prg):
    out = []
    for number in range(PSI_COUNT):
        r = prg[PSI + number * 8:][:8]
        out.append(Psi(_name(prg, u16(r, 0)), (r[2], r[3]), r[4], r[5], r[7]))
    return out


class Growth(NamedTuple):
    experience: int
    psi: int  # index into Psi.levels, or None
    gains: tuple  # fight, speed, wisdom, strength, force


def growth(prg):
    """Per character number, 0-7."""
    out = []
    for number in range(8):
        r = prg[GROWTH + number * 8:][:8]
        out.append(Growth(r[0], r[2] - 2 if r[2] else None, tuple(r[3:])))
    return out


# The formulas. A roll is a random byte.

def vary(prg, value, roll):
    scaled = (value & 1023) * 64
    change = scaled // 100 * prg[VARIATION + (roll >> 1)]
    return ((scaled - change if roll & 1 else scaled + change) >> 6) | (value & ~1023)


def attack_damage(offense, defense):
    """Damage of a plain attack before vary() and what halves it."""
    if offense >= defense:
        return max(1, offense - defense // 2)
    return max(1, (3 * offense - defense) // 4)


def _advantage(a, b):
    return max(0, (256 + a - b) // 2 - 102)


def dodges(target_fight, attacker_fight, roll):
    return roll <= _advantage(target_fight, attacker_fight)


def is_critical(attacker_fight, target_fight, roll):
    return roll < _advantage(attacker_fight, target_fight)


def condition_works(wisdom, guard, roll):
    """guard is the target's strength or force, depending on the condition."""
    # A guard of 0 or 1 makes this 256, which the game cuts to 0.
    return roll < (max(0, wisdom - guard // 2) * 256 // wisdom & 255)


def experience_needed(growth, level):
    """Total experience at which this level becomes the next one."""
    return (level + 1) ** 2 * (level + 2) * growth.experience >> 8


def stat_gain(gain, roll):
    return (gain + (roll >> 6)) // 2


def points_gain(goal, maximum, roll):
    """How much maximum HP or PP grows towards its goal at a new level."""
    lack = goal - maximum
    pace = 2 if lack < 0 else 16 if lack > 255 else min(16, 2 * lack & 255)
    return (roll >> 4) * pace >> 4


def hp_goal(strength):
    return strength + min(255, strength + 20)


def pp_goal(force):
    return force + force // 2
