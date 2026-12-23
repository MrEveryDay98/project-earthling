"""Prepares sound effects for engine/music.c. Format notes: docs/music-format.md.

The source game's effects are code, so its own sound driver runs here, on cpu.py. What
it writes goes to a model of the NES sound chip, and the engine gets the chip's volumes
and pitches, for every half frame.
"""
import struct

from .cpu import CPU
from .songs import _LENGTHS, SILENT, frequency, noise_clock

_BANK = 0x1C
_RESET, _FRAME = 0x8006, 0x8000
_RANDOM = 0xBB
# Requests and the effects now playing, by kind. The kinds are in the order in which
# the driver handles them, and the engine numbers effects as kind << 5 | number.
NOISE, BOTH, TRIANGLE, PULSE = range(4)
_REQUESTS, _PLAYING = (0x7F0, 0x7F4, 0x7F3, 0x7F1), (0x7F8, 0x7FC, 0x7FB, 0x7F9)
_COUNTS = 10, 3, 4, 18
_UNHEARD = PULSE, 17
_CHANNELS = (3,), (0, 1), (2,), (0,)  # that each kind uses
_VARIANTS = 32  # versions of an effect that depends on random numbers
_LONGEST = 1000  # frames

STEP = "<BBBB"  # half frames, NRx2 (0: keep), NRx3, NRx4 with the duty in bits 4-3
MAX_LENGTH = 252  # the engine may have to add 2
TRIGGER = 0x80
_WAVE_VOLUMES = 0x80, 0x40, 0x20  # NR32, by how much of a half frame is heard
_LOWEST = 1740  # pulse period
END = 0xFF


class _Channel:
    """What the NES's channels have in common, clocked by quarters of a frame."""
    index = 0

    def __init__(self):
        self.control = 0x10
        self.period = self.length = self.level = self.divider = 0
        self.restart = False

    def write(self, register, value):
        if register == 0:
            self.control = value
        elif register == 2:
            self.period = self.period & 0x700 | value
        elif register == 3:
            self.period = self.period & 0xFF | (value & 7) << 8
            self.length = _LENGTHS[value >> 3]
            self.restart = True

    def quarter(self):
        if self.restart:
            self.restart, self.level, self.divider = False, 15, self.control & 15
        elif self.divider:
            self.divider -= 1
        else:
            self.divider = self.control & 15
            self.level = self.level - 1 if self.level else self.control >> 5 & 1 and 15

    def half(self):
        if self.length and not self.control & 0x20:
            self.length -= 1

    def volume(self):
        if not self.length:
            return 0
        return self.control & 15 if self.control & 0x10 else self.level


class _Pulse(_Channel):
    sweep = 0
    steps = 4  # The sweep's timer always runs, so it rarely starts at 0.
    reload = False

    def __init__(self, index):
        super().__init__()
        self.index = index

    def write(self, register, value):
        super().write(register, value)
        if register == 1:
            self.sweep, self.reload = value, True

    def target(self):
        change = self.period >> (self.sweep & 7)
        if self.sweep & 8:
            change = -change - (self.index == 0)
        return self.period + change

    def muted(self):
        return self.period < 8 or not self.sweep & 8 and self.target() > 0x7FF

    def half(self):
        super().half()
        if not self.steps and self.sweep & 0x80 and self.sweep & 7 and not self.muted():
            self.period = max(0, self.target())
        if not self.steps or self.reload:
            self.steps, self.reload = self.sweep >> 4 & 7, False
        else:
            self.steps -= 1

    def volume(self):
        return 0 if self.muted() else super().volume()


class _Triangle(_Channel):
    def quarter(self):
        if self.restart:
            self.level = self.control & 0x7F
        elif self.level:
            self.level -= 1
        if not self.control & 0x80:
            self.restart = False

    def half(self):
        if self.length and not self.control & 0x80:
            self.length -= 1

    def volume(self):
        return 15 if self.length and self.level else 0


class _Noise(_Channel):
    def write(self, register, value):
        if register == 2:
            self.period = value
        else:
            super().write(register, value & 0xF8 if register == 3 else value)


class Chip:
    """The four channels. frame() takes one frame's register writes and returns, for
    each of its quarters, every channel's (volume, period, duty)."""

    def __init__(self):
        self.channels = _Pulse(0), _Pulse(1), _Triangle(), _Noise()

    def frame(self, writes):
        out = []
        for quarter in range(4):
            # The driver restarts the chip's sequencer first thing in every frame.
            for channel in self.channels:
                channel.quarter()
                if not quarter & 1:
                    channel.half()
            if not quarter:
                for at, value in writes:
                    if 0x4000 <= at < 0x4010:
                        self.channels[at >> 2 & 3].write(at & 3, value)
            out.append([(c.volume(), c.period, c.control >> 6) for c in self.channels])
        return out


class Sounds:
    def __init__(self, rom):
        self.prg = rom.prg

    def _read(self, at):
        if at < 0x8000:
            raise ValueError(f"the sound driver reads ${at:04X}")
        return self.prg[_BANK * 0x2000 + at - 0x8000]  # four banks in order

    def writes(self, kind, number, random=0):
        """Per frame, the (register, value) writes of an effect played alone.

        Also returns the kinds of effect that played, with the frame in which each
        gave its channels back to the music."""
        cpu = CPU(self._read)
        cpu.call(_RESET)
        cpu.ram[_REQUESTS[kind]] = number
        frames, ends, before = [], {}, set()
        while True:
            cpu.ram[_RANDOM] = random
            cpu.writes.clear()
            cpu.call(_FRAME)
            frames.append(list(cpu.writes))
            playing = {k for k, at in enumerate(_PLAYING) if cpu.ram[at]}
            ends.update((k, len(frames) - 1) for k in before - playing)
            before = playing
            if not playing:
                return frames, ends
            if len(frames) == _LONGEST:
                raise ValueError(f"sound {kind}/{number} does not end")

    def play(self, kind, number, random=0):
        """Returns {channel: Chip's output for each quarter of a frame}."""
        frames, ends = self.writes(kind, number, random)
        chip = Chip()
        quarters = [q for writes in frames for q in chip.frame(writes)]
        return {channel: [q[channel] for q in quarters[:ends[k] * 4]]
                for k in sorted(ends) for channel in _CHANNELS[k]}


def _offset(channels):
    """What to take off an effect's pulse periods to bring them within range.

    0 unless most of the effect is too low: a slide may end on the lowest note."""
    periods = sorted(q[1] for i in channels if i < 2 for q in channels[i] if q[0])
    return max(0, periods[len(periods) // 2] - _LOWEST) if periods else 0


def _fade(levels):
    """Fits a Game Boy envelope to the start of a list of volumes, one per frame.

    Returns NR42 and how many frames it is good for. Each restart of the noise channel is
    audible, so fades should take as few as possible."""
    best = 0, 0
    for control in range(16):
        pace, change = control & 7, 1 if control & 8 else -1
        for at, level in enumerate(levels):
            fade = 0
            if pace:  # 64 clocks a second; the first comes too early by half on average
                fade = int((at * 64 / 60 + 0.5) / pace) * change
            if abs(min(max(levels[0] + fade, 0), 15) - level) > 1:
                break
        else:
            at += 1
        if at > best[1] or at == best[1] and control == 8:
            best = control, at
    return levels[0] << 4 | best[0] or SILENT, best[1]


def _noise_steps(quarters):
    frames = [quarters[at:at + 4] for at in range(0, len(quarters), 4)]
    levels = []
    for frame in frames:
        heard = [q[0] for q in frame if q[0]]
        levels.append(round(sum(heard) / len(heard)) if heard else 0)
    out, fits = [], 0
    for at, frame in enumerate(frames):
        # What the NES repeats after 93 steps in its short mode takes 127 here.
        period = next((q[1] for q in frame if q[0]), frame[0][1])
        short = period & 0x80
        clock = noise_clock(period & 15, 127 / 93 if short else 1) | short >> 4
        control = 0
        if not fits:
            control, fits = _fade(levels[at:]) if levels[at] else (
                SILENT, next((i for i, v in enumerate(levels[at:]) if v), len(levels)))
        fits -= 1
        if out and not control and out[-1][2] == clock and out[-1][0] + 2 <= MAX_LENGTH:
            out[-1][0] += 2
        else:
            out.append([2, control, clock, 0])
    return out


def _tone_steps(channel, quarters, offset):
    out, before, last = [], None, quarters[0]
    for at in range(0, len(quarters), 2):
        heard = [q for q in quarters[at:at + 2] if q[0]]
        if heard:
            last = heard[0]
        value = min(max(frequency(last[1] - offset), 0), 2047)
        high = value >> 8
        if channel == 2:
            level = _WAVE_VOLUMES[len(heard)]
        else:
            level = (sum(q[0] for q in heard) + 1) // 2 << 4 | SILENT
            high |= last[2] << 3
        state = level, value & 0xFF, high
        if state == before and out[-1][0] < MAX_LENGTH:
            out[-1][0] += 1
            continue
        changed = before is None or level != before[0]
        out.append([1, level if changed else 0, value & 0xFF,
                    high | (TRIGGER if changed and channel != 2 else 0)])
        before = state
    return out


def steps(channel, quarters, offset=0):
    """Returns the engine's steps for one channel."""
    out = (_noise_steps(quarters) if channel == 3
           else _tone_steps(channel, quarters, offset))
    return b"".join(struct.pack(STEP, *s) for s in out) + b"\0"


def pack_sounds(sounds):
    """A table by kind << 5 | number, then the effects and their steps.

    An effect is a list of: channel, versions - 1, and a word for each version. Words
    are distances from their own second byte, so the asset can go anywhere."""
    data, known, words = bytearray(256), {}, []

    def put(blob):
        if blob not in known:
            known[blob] = len(data)
            data.extend(blob)
        return known[blob]

    for kind, count in enumerate(_COUNTS):
        for number in range(1, count + 1):
            if (kind, number) == _UNHEARD:
                continue
            versions = [sounds.play(kind, number)]
            if versions[0] != sounds.play(kind, number, 0xFF):
                versions = [sounds.play(kind, number, i << 3 | i & 7)
                            for i in range(_VARIANTS)]
            record = []
            for channel in versions[0]:
                streams = [put(steps(channel, v[channel], _offset(v))) for v in versions]
                if len(set(streams)) == 1:
                    del streams[1:]
                record.append((channel, streams))
            words.append(((kind << 5 | number) * 2, len(data)))
            for channel, streams in record:
                data += bytes((channel, len(streams) - 1))
                for stream in streams:
                    words.append((len(data), stream))
                    data += bytes(2)
            data.append(END)
    for at, target in words:
        struct.pack_into("<H", data, at, target - at - 1 & 0xFFFF)
    return bytes(data)
