"""Prepares songs for engine/music.c. The format is in docs/music-format.md."""
import struct
from functools import lru_cache

from .pack import BANK

BASE = 0x4000  # a chunk fills its bank, so its pointers can be absolute
TICK = 1 / 60  # seconds; the engine's timer runs at 60.2 Hz

LENGTH = 0x80
INSTRUMENT, LOOP, NEXT, GOTO, END, UNLESS = range(0xC0, 0xC6)
MELODIES = 8
REST = 0x7F
KEEP = 0x80  # ends a bend's values; the next byte is how far to go back
HOLD = 0xFF  # a gate longer than any note
SILENT = 0x08  # NRx2: volume 0. Upwards, or the DAC would switch off and click

MAX_NOTES, MAX_LENGTHS, MAX_HITS = 72, 64, 32
_HEADER = f"<{MAX_LENGTHS * 2}sBB6sH{MAX_NOTES * 2}s{MAX_HITS * 2}s"
_NO_INSTRUMENT = struct.pack("<BBHH", 0, SILENT, 0, 0)
_IDLE = [("length", 255), ("rest",), ("goto", 1)]  # for an unused channel

_CPU = 1789773
_NOISE_PERIODS = (4, 8, 16, 32, 64, 96, 128, 160,
                  202, 254, 380, 508, 762, 1016, 2034, 4068)
_LENGTHS = (10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
            12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30)

# The two drum samples, imitated with noise: (NR42, NR43) for each frame. A 0
# goes on without restarting the noise. How they were chosen is in the docs.
_SAMPLES = {
    1: ((0xF8, 0x6F), (0xA8, 0x57)),
    2: ((0xF8, 0x5F), (0x00, 0x7D), (0x88, 0x64), (0x38, 0x36)),
}
_NOISE_FRAME = 2  # the frame that a sampled hit leaves to its noise


def frequency(period):
    """NES timer period to the value for NRx3 and NRx4, for channels 1-3."""
    return 2048 - round(131072 * 16 * (period + 1) / _CPU)


def noise_clock(index, factor=1):
    """NR43 for the clock nearest to that of an NES noise period."""
    wanted = _CPU / _NOISE_PERIODS[index] * factor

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
    """Steps of (frames, NR42, NR43) for one Music.hit(), ending in silence."""
    control, noise, length, sample = hit
    levels = volumes(control)
    clock = noise_clock(noise & 15) | (noise >> 4 & 8)
    frames = [(v << 4 | SILENT, clock) for v in levels]
    if not control & 0x20:  # a length counter cuts it off
        limit = max(1, round(_LENGTHS[length >> 3] / 120 / TICK))
        if levels[-1]:
            frames += frames[-1:] * limit
        frames = frames[:limit]
    if sample:
        audible = [f for f in frames if f[0] != SILENT]
        frames = list(_SAMPLES[sample])
        frames[_NOISE_FRAME:_NOISE_FRAME + 1] = (
            audible[_NOISE_FRAME:_NOISE_FRAME + 1]
            or frames[_NOISE_FRAME:_NOISE_FRAME + 1])
        frames += audible[len(frames):]
    if frames[-1][0] != SILENT:
        frames.append((SILENT, clock))
    out = []
    for frame in frames:
        if out and out[-1][1:] == frame and out[-1][0] < 255:
            out[-1] = (out[-1][0] + 1, *frame)
        else:
            out.append((1, *frame))
    return out


def gate(ticks):
    """Frames that a triangle note lasts when its effect byte sets no gate."""
    return min((ticks - 1) * 4 & 0xFF, 0x3C) // 4


class _Chunk:
    """One bank: a header, then pieces of data that are shared when equal."""

    def __init__(self, music, first, songs):
        self.music = music
        self.data = bytearray(struct.calcsize(_HEADER))
        self.known = {}
        self.lengths, self.hits = [], [b"\0"]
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
            b"".join(struct.pack("<H", self.put(h)) for h in self.hits))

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
        out, places, targets = bytearray(), [], []
        for event in events:
            places.append(len(out))
            kind, *values = event
            if kind == "length":
                out.append(LENGTH + self.number(
                    self.lengths, values[0], MAX_LENGTHS))
            elif kind == "note" and channel == 3:
                steps = drum(self.music.hit(song, values[0]))
                out.append(self.number(self.hits, b"".join(
                    map(bytes, steps)) + b"\0", MAX_HITS))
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
                targets.append((len(out) + 1, values[0]))
                out += bytes((GOTO, 0, 0))
            elif kind == "unless":
                targets.append((len(out) + 2, values[1]))
                out += bytes((UNLESS, values[0], 0, 0))
            elif kind in ("next", "end"):
                out.append(NEXT if kind == "next" else END)
        for at, event in targets:
            out[at:at + 2] = struct.pack("<H", BASE + len(self.data) + places[event])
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


def _melodies(music):
    """Song 1 plays the melodies learned so far. The others are left out for something
    short, which follows the end here."""
    none, learned = music.song(1, 0), music.song(1)
    channel = next(i for i, events in enumerate(none) if events)
    start, *short, end = none[channel]
    size = len(short) // MELODIES
    events, places, at = [start], [], 1
    for i in range(MELODIES):
        length = len(music.song(1, 1 << i)[channel]) - len(none[channel]) + size
        events += ["unless", *learned[channel][at:at + length]]
        places.append(len(events))
        at += length
    events.append(end)
    skips = [i for i, event in enumerate(events) if event == "unless"]
    for i, (skip, place) in enumerate(zip(skips, places)):
        events[skip] = "unless", 1 << i, len(events)
        events += [*short[i * size:][:size], ("goto", place)]
    return [events if i == channel else None for i in range(4)]


def pack_songs(music):
    """Returns chunks of exactly one bank each, with the songs in order."""
    songs = [_melodies(music)] + [music.song(n) for n in range(2, music.count + 1)]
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
