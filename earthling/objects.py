"""Decodes the source game's map objects: people, signs, gift boxes, triggers.

Format notes: docs/objects-format.md. Doors are decoded by world.World.doors().
"""
import struct
from typing import NamedTuple

from .world import BANK, DOOR_TYPES, OBJECT_BANKS, SPRITES, u16

TYPE_ATTRIBUTES = 0x3E105  # per type: u16 handler - 1, sprite count, flags
FACING_FRAMES = 0x3EBF1  # 8-byte stride: offset of a facing's first frame
LIST_CHR = 0x3D634  # per object list: CHR bank of sprite tiles 128-255
GIFT = 0x20

# What each type's handler does every tick (one tick = one player step):
# WANDER steps in a random direction 1 time in 8, WANDER_OFTEN 1 in 2; TURN
# faces a random way 1 time in 2; TREMBLE shakes by a pixel 1 time in 16;
# TREMBLE_WANDER steps 1 time in 4 and shakes otherwise.
# ANIMATED shows its two frames in turn. MARK sets an event flag when near.
STILL, WANDER, WANDER_OFTEN, TURN, TREMBLE, TREMBLE_WANDER, ANIMATED, MARK = range(8)
MOVEMENT = {0x11: WANDER, 0x15: WANDER, 0x12: WANDER_OFTEN, 0x16: WANDER_OFTEN,
            0x22: WANDER_OFTEN, 0x13: TURN, 0x17: TURN, 0x21: TREMBLE,
            0x27: TREMBLE_WANDER, 0x28: ANIMATED, 0x29: MARK}
MARKER = 0x29
# Handlers that pick the frames for the current facing; others use frame 0.
FACES = (*range(0x10, 0x18), 0x22, 0x28, 0x2B, 0x2C)
# Handlers that load their own CHR bank in place of the list's.
TYPE_CHR = {0x28: 0x74, 0x2B: 0x72, 0x2C: 0x74}
# Handlers that hide the object depending on the flag its script starts with.
CONDITIONAL = (*range(0x14, 0x18), *range(0x1C, 0x20), 0x21, 0x27, 0x28,
               0x2B, 0x2C, 0x2D)
HIDE_IF_SET, HIDE_IF_CLEAR = 5, 6

# Party members' 64-byte records; bytes 0x1D (sprite count in the low bits) and
# 0x1E (frame pointer) say what they look like. Fainted ones use other frames.
CHARACTERS, CHARACTER_SIZE, CHARACTER_COUNT = 0x31E40, 64, 7
FAINTED = 0xA0
ROBOT, ROBOT_CHR = 6, (0x70, 0x72)  # the large one, and a CHR bank for each leg
# Vehicles, from the scripts' instructions for boarding them: the first frame
# entry, the offset of the frame for each facing (0-7), and the facings in which
# it takes turns with the next one.
VEHICLE_SPRITES = 9
FOUR_WAYS = (0, 0, 8, 16, 16, 16, 24, 0)
VEHICLES = (  # aeroplane, tank, boat, front and rear of the train
    (0x8AFC, FOUR_WAYS, range(8)), (0x8B1C, FOUR_WAYS, range(8)),
    (0x8B3C, FOUR_WAYS, range(8)),
    (0x8A28, (20, 20, 28, 4, 4, 0, 12, 16), (0, 4)),
    (0x8A28, (16, 20, 28, 4, 0, 0, 12, 16), (0, 4)))
SPARKS = 0x99F8, 0x99FC  # opcode 6A: a spark, then what is left there
SOOT = 0x8180  # everybody after a failed teleport

# Script instruction sizes in bytes, opcode included, for opcodes 0x00-0x6B.
OPCODE_SIZES = bytes.fromhex(
    "01020401020202010302020203030101" "02020302020204030202030202030401"
    "02020603030203030202020202020202" "02030203020202050202030202050302"
    "02010303020102020202010202010102" "02020302030101010102020202020101"
    "020202020102010101010101")


class Object(NamedTuple):
    x: int  # metatiles
    y: int
    type: int
    facing: int  # 0-7 clockwise from up; people use 0, 2, 4 and 6
    solid: bool
    talks: bool  # answers the talk and check commands through its script
    movement: int
    hide_op: int  # 0, HIDE_IF_SET or HIDE_IF_CLEAR
    hide_flag: int  # event flag number
    item: int  # gift boxes: item number, 0 if empty
    gift_flag: int  # gift boxes: opened-flag number
    sprites: int  # hardware sprites per frame; 0 = invisible
    frames: int  # PRG offset of the first frame entry
    chr_bank: int  # 1 KiB CHR bank for tiles 128-255; 0 = none needed
    script: int  # PRG offset of the first instruction, 0 = no script
    base: int  # PRG offset of the record; script jumps are relative to it
    slot: int  # index in the full list, doors included; scripts refer to it

    def visible(self, flags=()):
        """Whether it exists, given the numbers of the event flags now set."""
        if not self.hide_op:
            return True
        return (self.hide_flag in flags) == (self.hide_op == HIDE_IF_CLEAR)


def _decode(prg, base, list_index, slot):
    x, y = struct.unpack_from("<2H", prg, base)
    kind = x & 63
    sprites, attributes = prg[TYPE_ATTRIBUTES + kind * 4 + 2:][:2]
    script = base + (attributes & 15) if kind != GIFT else 0
    hide_op = prg[script] if kind in CONDITIONAL else 0
    if hide_op not in (HIDE_IF_SET, HIDE_IF_CLEAR):
        hide_op = 0
    gift, flag = prg[base + 6:][:2] if kind == GIFT else (0, 0)
    return Object(
        x >> 6, y >> 6, kind, y & 7,
        solid=bool(attributes & 0x80), talks=bool(attributes & 0x40),
        movement=MOVEMENT.get(kind, STILL),
        hide_op=hide_op, hide_flag=(prg[script + 1] if hide_op else
                                    prg[base + 4] if kind == MARKER else 0),
        item=gift & 0x7F, gift_flag=(gift & 0x80) << 1 | flag,
        sprites=sprites,
        frames=SPRITES + u16(prg, base + 4) - 0x8000 if sprites else 0,
        chr_bank=TYPE_CHR.get(kind, prg[LIST_CHR + list_index]) if sprites else 0,
        script=script, base=base, slot=slot)


def objects(world):
    """Per object list, in the order of World.object_lists(): [Object]."""
    prg, result = world.prg, []
    for bank in OBJECT_BANKS:
        start = bank * BANK
        for i in range((u16(prg, start) - 0x8000) // 2):
            at = start + u16(prg, start + i * 2) - 0x8000
            found, slot = [], 0
            while pointer := u16(prg, at):
                base = start + pointer - 0x8000
                if prg[base] & 63 not in DOOR_TYPES:
                    found.append(_decode(prg, base, len(result), slot))
                at += 2
                slot += 1
            result.append(found)
    return result


def frame(prg, obj, facing=None, step=0):
    """[(dx, dy, tile, attributes)], in the convention of World.player().

    Tiles 0-127 are in the player's CHR bank, 128-255 in obj.chr_bank. step
    picks the second walking frame, or the open picture of a gift box.
    """
    if not obj.sprites:
        return []
    at = obj.frames + step * 4
    if obj.type in FACES:
        at += prg[FACING_FRAMES + (obj.facing if facing is None else facing) * 8]
    return picture(prg, at, obj.sprites)


def picture(prg, at, sprites):
    """The frame whose entry is at this PRG offset, see frame()."""
    pointer, first_tile, palettes = struct.unpack_from("<HBB", prg, at)
    out = []
    for i in range(sprites):
        dx, dy, flags, tile = prg[SPRITES + pointer - 0x8000 + i * 4:][:4]
        if flags & 0x10:
            tile += first_tile
        out.append(((dx - 0x10) & 255, (dy - 0x20) & 255, tile & 255,
                    (flags & 0xC0) >> 1 | (flags & 0x20) << 2
                    | palettes >> (flags & 3) * 2 & 3))
    return out
