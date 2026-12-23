"""Prepares songs for engine/music.c. The format is in docs/music-format.md."""
import math
import struct
from functools import lru_cache
from itertools import accumulate

from .pack import BANK

BASE = 0x4000  # a chunk fills its bank, so its pointers can be absolute
TICK = 1 / 60  # seconds; the engine's timer runs at 60.2 Hz

LENGTH, INSTRUMENT, LOOP, NEXT, GOTO, END = 0x80, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4
REST = 0x7F
KEEP = 0x80  # ends a bend's values; the next byte is how far to go back
HOLD = 0xFF  # a gate longer than any note
SILENT = 0x08  # NRx2: volume 0. Upwards, or the DAC would switch off and click

MAX_NOTES, MAX_LENGTHS, MAX_HITS = 72, 64, 32
_HEADER = f"<{MAX_LENGTHS * 2}sBB6sH{MAX_NOTES * 2}s{MAX_HITS * 2}s{MAX_NOTES * 2}s2B"
_NO_INSTRUMENT = struct.pack("<BBHH", 0, SILENT, 0, 0)
_IDLE = [("length", 255), ("rest",), ("goto", 1)]  # for an unused channel

_CPU = 1789773
_NOISE_PERIODS = (4, 8, 16, 32, 64, 96, 128, 160,
                  202, 254, 380, 508, 762, 1016, 2034, 4068)
_LENGTHS = (10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
            12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30)

_SAMPLE_CLOCK = _CPU / 72  # bits per second of the two drum samples
RATE = 8192  # of the converted samples
BLOCK = 32  # samples in wave RAM
# The original is about four times as strong as channel 3 can be. This much makes
# up for some of that, at the cost of clipping the first few swings.
_DRIVE = 2.5
_SCALE = 4  # steps per volume level in the values that are mixed
TABLES = 0x4200  # one page each: the triangle, then clipping; then the samples


def frequency(period):
    """NES timer period to the value for NRx3 and NRx4, for channels 1-3."""
    return 2048 - round(131072 * 16 * (period + 1) / _CPU)


def noise_clock(index):
    """NR43 for the clock nearest to that of an NES noise period."""
    wanted = _CPU / _NOISE_PERIODS[index]

    def ratio(nr43):
        divider = (nr43 & 7) * 16 or 8
        clock = 4194304 / (divider << (nr43 >> 4))
        return max(clock / wanted, wanted / clock)
    return min((s << 4 | d for s in range(14) for d in range(8)), key=ratio)


def volumes(control):
    """Volume per frame for an NES volume register; the last one holds."""
    level = control & 15
    if control & 0x10:
        return [level]
    if control & 0x20:
        raise ValueError("looping hardware envelopes are not supported")
    # Down from 15 by one every (level + 1) / 240 s; take each frame's mean.
    out = []
    while True:
        volume = round(15.5 - (len(out) + 0.5) * TICK * 240 / (level + 1))
        if volume <= 0:
            return out + [0]
        out.append(volume)


@lru_cache(None)
def drum(hit):
    """Steps of (frames, NR42, NR43) for the noise of one Music.hit(), ending in
    silence."""
    control, noise, length, _ = hit
    levels = volumes(control)
    clock = noise_clock(noise & 15) | (noise >> 4 & 8)
    frames = [(v << 4 | SILENT, clock) for v in levels]
    if not control & 0x20:  # a length counter cuts it off
        limit = max(1, round(_LENGTHS[length >> 3] / 120 / TICK))
        if levels[-1]:
            frames += frames[-1:] * limit
        frames = frames[:limit]
    if frames[-1][0] != SILENT:
        frames.append((SILENT, clock))
    out = []
    for frame in frames:
        if out and out[-1][1:] == frame and out[-1][0] < 255:
            out[-1] = (out[-1][0] + 1, *frame)
        else:
            out.append((1, *frame))
    return out


def bass_step(period):
    """Part of the triangle's cycle, of 65536, that passes in one sample."""
    return min(0xFFFF, round(65536 * 65536 / (2048 - frequency(period)) / RATE))


def tables():
    """The triangle in 256 steps, then what a mixed value becomes in wave RAM."""
    levels = [15 - i if i < 16 else i - 16 for i in range(32)]
    triangle = bytes(int((levels[i >> 3] - 7.5) * _SCALE) & 255 for i in range(256))
    clip = bytes(min(15, max(0, 8 + ((i ^ 128) - 128) // _SCALE)) for i in range(256))
    return triangle + clip


def convert_sample(raw):
    """Delta samples to signed values at RATE, in whole blocks."""
    level, mean, last, values = 0, 0.0, 0, []
    keep = 1 - 2 * math.pi * 40 / _SAMPLE_CLOCK  # high-pass at 40 Hz: centre it
    for bit in range(len(raw) * 8):
        moved = level + (2 if raw[bit >> 3] >> (bit & 7) & 1 else -2)
        level = moved if 0 <= moved <= 127 else level
        mean, last = keep * (mean + level - last), level
        values.append(mean)
    count = int(len(values) * RATE / _SAMPLE_CLOCK)
    totals = [0, *accumulate(values)]

    def total(at):
        whole = int(at)
        return totals[whole] + (at - whole) * (values[whole] if at > whole else 0)
    ratio, limit = _SAMPLE_CLOCK / RATE, 127 - 30
    out = []
    for i in range(count):
        value = (total((i + 1) * ratio) - total(i * ratio)) / ratio
        value *= min(1, (count - i) / BLOCK)  # fade at the end
        out.append(max(-limit, min(limit, round(value / 8 * _DRIVE * _SCALE))))
    return struct.pack(f"{count}b", *out) + bytes(-count % BLOCK)


def gate(ticks):
    """Frames that a triangle note lasts when its effect byte sets no gate."""
    return min((ticks - 1) * 4 & 0xFF, 0x3C) // 4


class _Chunk:
    """One bank: a header, then pieces of data that are shared when equal."""

    def __init__(self, music, first, songs):
        self.music = music
        samples = [convert_sample(music.sample(n)) for n in (1, 2)]
        blocks = [len(s) // BLOCK for s in samples]
        self.data = bytearray(TABLES - BASE) + tables() + b"".join(samples)
        self.known = {}
        self.lengths, self.hits = [], [b"\0\0"]
        self.bent = {}  # effect bits 7-5 -> notes that need them
        self.bend_tables = {}
        for number, channels in enumerate(songs, first):
            for bend, note in _bends(number, channels):
                self.bent.setdefault(bend, set()).add(note)
        pointers = b""
        for number, channels in enumerate(songs, first):
            for channel, events in enumerate(channels):
                pointers += struct.pack("<H", self.stream(
                    number, channel, events or _IDLE))
        table = self.put(pointers)
        frequencies = [max(0, frequency(p)) for p in music.periods]
        self.data[:struct.calcsize(_HEADER)] = struct.pack(
            _HEADER,
            b"".join(bytes((n & 0xFF, gate(n))) for n in self.lengths),
            first, len(songs), _NO_INSTRUMENT, table,
            struct.pack(f"<{len(frequencies)}H", *frequencies),
            b"".join(struct.pack("<H", self.put(h)) for h in self.hits),
            struct.pack(f"<{len(frequencies)}H", *map(bass_step, music.periods)),
            *blocks)

    def put(self, blob):
        if blob not in self.known:
            self.known[blob] = BASE + len(self.data)
            self.data += blob
        return self.known[blob]

    @staticmethod
    def number(items, item, limit):
        if item not in items:
            items.append(item)
            if len(items) > limit:
                raise ValueError("too many different lengths or drum hits")
        return items.index(item)

    def instrument(self, song, effect, level):
        """A pulse channel's instrument record."""
        start = SILENT
        if envelope := self.music.envelope(song, effect):
            values, sustain = envelope
            values = values + [level & 15 if sustain else 0]
        else:
            start, *values = volumes(level)
            start = start << 4 | SILENT
        while len(values) > 1 and values[-1] == values[-2]:
            values.pop()
        steps = bytes(v << 4 | SILENT for v in values)
        return struct.pack("<BBHH", level & 0xC0, start,
                           self.put(steps + b"\0") if steps else 0,
                           self.bends(song, effect))

    def bass(self, song, effect, level):
        """The triangle's, with the gate that a length event sets instead."""
        if level:
            raise ValueError("unexpected triangle level")
        ticks = 0  # by length
        if effect & 31:
            # The linear counter runs at 240 Hz and starts at its next clock.
            ticks = max(1, round(((effect & 31) + 0.5) / 4))
        elif effect & 0xC0 in (0x40, 0x80):
            ticks = HOLD
        return struct.pack("<BBHH", ticks, 0, 0, self.bends(song, effect))

    def bends(self, song, effect):
        """Pointers by note, to a value per frame to add to the frequency."""
        kind = effect & 0xE0
        if not kind or song == 1 or kind not in self.bent:
            return 0
        if kind in self.bend_tables:
            return self.bend_tables[kind]
        table = []
        for note in range(MAX_NOTES):
            bend = (note in self.bent[kind]) and self.music.bend(kind, note)
            if not bend or not any(bend[0]):
                table.append(0)
                continue
            offsets, repeat = bend
            period = self.music.periods[note]
            values = [frequency(period + o) - frequency(period)
                      for o in offsets]
            table.append(self.put(
                struct.pack(f"{len(values)}b", *values)
                + bytes((KEEP, len(values) - repeat + 1))))
        self.bend_tables[kind] = self.put(
            struct.pack(f"<{MAX_NOTES}H", *table))
        return self.bend_tables[kind]

    def stream(self, song, channel, events):
        out, places, target = bytearray(), [], None
        for event in events:
            places.append(len(out))
            kind, *values = event
            if kind == "length":
                out.append(LENGTH + self.number(
                    self.lengths, values[0], MAX_LENGTHS))
            elif kind == "note" and channel == 3:
                hit = self.music.hit(song, values[0])
                out.append(self.number(self.hits, bytes(hit[3:]) + b"".join(
                    map(bytes, drum(hit))) + b"\0", MAX_HITS))
            elif kind == "note":
                if (not 0 <= values[0] < len(self.music.periods)
                        or frequency(self.music.periods[values[0]]) < 0):
                    raise ValueError(f"song {song} has no note {values[0]}")
                out.append(values[0])
            elif kind == "rest":
                out.append(REST if channel != 3 else 0)
            elif kind == "instrument":
                make = self.bass if channel == 2 else self.instrument
                out.append(INSTRUMENT)
                out += struct.pack("<H", self.put(make(song, *values)))
            elif kind == "loop":
                out += bytes((LOOP, values[0] & 0xFF))
            elif kind == "goto":
                target = len(out) + 1, places[values[0]]
                out += bytes((GOTO, 0, 0))
            elif kind in ("next", "end"):
                out.append(NEXT if kind == "next" else END)
        if target:
            at, place = target
            out[at:at + 2] = struct.pack("<H", BASE + len(self.data) + place)
        self.data += out
        return BASE + len(self.data) - len(out)


def _bends(song, channels):
    """Yields (effect bits 7-5, note) for every bent note."""
    for events in channels[:3]:
        effect = 0
        for event in events or ():
            if event[0] == "instrument":
                effect = event[1]
            elif event[0] == "note" and effect & 0xE0:
                yield effect & 0xE0, event[1]


def pack_songs(music):
    """Returns chunks of exactly one bank each, with the songs in order."""
    songs = [music.song(n) for n in range(1, music.count + 1)]
    chunks, first = [], 0
    while first < len(songs):
        best = None
        for last in range(first + 1, len(songs) + 1):
            chunk = _Chunk(music, first + 1, songs[first:last])
            if len(chunk.data) > BANK:
                break
            best = last, chunk
        if not best:
            raise ValueError(f"song {first + 1} does not fit a bank")
        first, chunk = best
        chunks.append(bytes(chunk.data).ljust(BANK, b"\xff"))
    return chunks
