"""Decodes the source game's songs. Format notes: docs/music-format.md.

    music = Music(rom)              # an ines.NesRom that passed check_supported
    for i in range(1, music.count + 1):
        pulse1, pulse2, triangle, noise = music.song(i)

A channel is None or a list of events, each a tuple starting with its kind:

    ("length", frames)            duration of every following note and rest
    ("note", n)                   pulse/triangle: n indexes Music.periods
                                  noise: n is a drum hit, see Music.hit()
    ("rest",)
    ("instrument", effect, level) raw bytes, see envelope() and bend()
    ("loop", times)               start of a section played `times` times
    ("next",)                     end of that section; sections never nest
    ("tempo", base)               for information: the lengths and notes
    ("transpose", semitones)      of all channels already include these
    ("goto", index)               continue at events[index], forever
    ("end",)                      stops all channels, not just this one
"""
from collections import namedtuple

# Two builds of the driver: bank 0x1C for the game, 0x1B for the ending.
# Bank 0x1D follows either one in the CPU's address space.
_Driver = namedtuple("_Driver", "bank lengths envelopes hits")
_GAME = _Driver(0x1C, 0x9074, 0x8E85, 0x89A7)
_ENDING = _Driver(0x1B, 0x891A, 0x86DA, 0x81F0)

_GAME_SONGS = 0x32
_INDEX = 0x90DC        # header offsets for songs 1-0x18, then for 0x19-0x31
_HEADERS = 0x910E, 0x91FE
_ENDING_HEADERS = 0x89CD, 0x89C3
_PERIODS, _PERIOD_COUNT = 0x8FEA, 69
_BENDS = 0x8A85
_RESTS = 1, 2

# Song 1's pattern list is built in RAM from the melodies learned so far.
_MELODY_LIST = 0x076C
_MELODY_DEFAULTS, _MELODY_PATTERNS = 0x80E6, 0x8238


def _semitones(transpose):
    # The driver subtracts with a borrow, so negative values are off by one.
    if transpose & 0x80:
        transpose = -(transpose & 0x7F) - 1
    return transpose // 2


class _Track:
    """Executes one channel, reading its events only as they are reached.

    Lengths and notes are recorded as resolved with the tempo and key in force.
    """

    def __init__(self, source):
        self.source, self.stored, self.resolved = source, [], []
        self.flat, self.uneven = [], False
        self.reached = {}  # stored index -> (time, index in flat)
        self.at = self.time = self.length = 0
        self.done = False

    def step(self):
        """Returns the next event and its index, then moves on."""
        at = self.at
        if at == len(self.stored):
            self.stored.append(next(self.source))
            self.resolved.append(None)
        self.reached[at] = self.time, len(self.flat)
        event = self.stored[at]
        self.at += 1
        if event[0] == "loop":
            self.start, self.passes = self.at, event[1]
        elif event[0] == "next":
            self.passes -= 1
            if self.passes:
                self.at = self.start
        elif event[0] == "goto":
            self.at = event[1]
        return at, event

    def record(self, at, event):
        if self.resolved[at] not in (None, event):
            self.uneven = True
        self.resolved[at] = event
        if event[0] not in ("loop", "next", "goto"):
            self.flat.append(event)

    def finish(self, event):
        """Keeps what has played so far, followed by a goto or end."""
        if self.done:
            return
        self.done = True
        stored = [e for e in self.resolved if e]
        if stored[-1][0] != "goto":
            stored.append(event)
        if event[0] == "goto":
            event = "goto", self.reached[event[1]][1]
        flat = self.flat + [event]
        # Loops are written out only if their passes differ.
        self.events = flat if self.uneven else stored


class Music:
    count = _GAME_SONGS + 2

    def __init__(self, rom):
        self.prg = rom.prg
        self.periods = [
            self._byte(_GAME, at) << 8 | self._byte(_GAME, at + 1)
            for at in range(_PERIODS, _PERIODS + _PERIOD_COUNT * 2, 2)]

    @staticmethod
    def _driver(song):
        return _GAME if song <= _GAME_SONGS else _ENDING

    def _byte(self, driver, at):
        if not 0x8000 <= at < 0xC000:
            raise ValueError(f"music pointer ${at:04X} is outside its banks")
        bank = driver.bank if at < 0xA000 else 0x1D
        return self.prg[bank * 0x2000 + at % 0x2000]

    def _word(self, driver, at):
        return self._byte(driver, at) | self._byte(driver, at + 1) << 8

    def _header(self, song):
        if not 1 <= song <= self.count:
            raise ValueError(f"no song {song}")
        if song > _GAME_SONGS:
            return _ENDING_HEADERS[song - _GAME_SONGS - 1]
        if song == _GAME_SONGS:  # its offset would not fit the index's bytes
            return _HEADERS[1] + 250
        return _HEADERS[song >= 0x19] + self._byte(_GAME, _INDEX + song - 1)

    def _pattern_pointer(self, driver, at, melodies):
        if at >= 0x8000:
            return self._word(driver, at)
        index = at - _MELODY_LIST >> 1
        if not 0 <= index <= 9:
            raise ValueError(f"unexpected pattern list ${at:04X}")
        if 1 <= index <= 8 and melodies >> index - 1 & 1:
            return self._word(driver, _MELODY_PATTERNS + index * 2 - 2)
        return self._word(driver, _MELODY_DEFAULTS + index * 2)

    def _events(self, driver, where, channel, melodies):
        """Yields a channel's events in stored order; the last is its goto/end.

        "length" events still hold their code rather than a frame count, and
        notes are not transposed.
        """
        index, seen = 0, {}
        while where not in seen:
            seen[where] = index
            pattern = self._pattern_pointer(driver, where, melodies)
            if pattern < 0x100:
                yield ("end",)
                return
            if pattern >= 0xFF00:
                where = self._word(driver, where + 2)
                continue
            for event in self._pattern(driver, pattern, channel):
                yield event
                index += 1
            where += 2
        yield ("goto", seen[where])

    def _pattern(self, driver, at, channel):
        in_loop = False
        while command := self._byte(driver, at):
            at += 1
            if command == 0x9F:
                yield ("instrument", self._byte(driver, at),
                       self._byte(driver, at + 1))
                at += 2
                continue
            if command in (0x9C, 0x9E):
                yield ("tempo" if command == 0x9E else "transpose",
                       self._byte(driver, at))
                at += 1
                continue
            if command == 0xFF:
                if in_loop:
                    yield ("next",)
                in_loop = False
                continue
            if command >= 0xC0:
                in_loop = True
                yield ("loop", command & 63 or 256)
                continue
            if command & 0xB0 == 0xB0:
                yield ("length", command & 15)
                command = self._byte(driver, at)
                at += 1
            if channel == 3:
                yield ("note", command)
            elif command in _RESTS:
                yield ("rest",)
            elif command & 1:
                raise ValueError(f"misaligned note ${command:02X}")
            else:
                yield ("note", command // 2)
        if in_loop:
            raise ValueError("loop crosses a pattern boundary")

    def song(self, song, melodies=0xFF):
        """Songs 1-0x32 use the game's ids; 0x33 and 0x34 are the ending's.

        melodies: bit n set if the nth melody, played by song 1, was learned.
        """
        driver = self._driver(song)
        at = self._header(song)
        transpose = _semitones(self._byte(driver, at))
        tempo = self._byte(driver, at + 1)
        tracks = []
        for channel in range(4):
            where = self._word(driver, at + 2 + channel * 2)
            tracks.append(None if where >= 0xFF00 else _Track(
                self._events(driver, where, channel, melodies)))
        # Play every channel once through, in step: a tempo or key change in
        # one applies to all, and some channels lack a terminator because
        # another ends the song before they would need it.
        playing = [t for t in tracks if t]
        changed = 0
        while not all(t.done for t in playing):
            track = min(playing, key=lambda t: t.time)  # ties: channel order
            at, event = track.step()
            kind, *values = event
            before = transpose, tempo
            if kind == "tempo":
                tempo = values[0]
            elif kind == "transpose":
                transpose = _semitones(values[0])
                event = kind, transpose
            elif kind == "length":
                track.length = self._byte(
                    driver, driver.lengths + tempo + values[0])
                event = kind, track.length
            elif kind == "note" and track is not tracks[3]:
                event = kind, values[0] + transpose
            if before != (transpose, tempo):
                # Repeats begun earlier may differ from the ones to come.
                changed = track.time
                for t in playing:
                    t.done = False
            if kind == "end":
                for t in playing:
                    t.finish(event)
                break
            track.record(at, event)
            if kind in ("note", "rest"):
                track.time += track.length
            elif kind == "goto" and track.reached[values[0]][0] >= changed:
                track.finish(event)
        return [t and t.events for t in tracks]

    def envelope(self, song, effect):
        """Pulse volume per frame, from the frame after the note starts.

        Returns (volumes, sustain). After the last volume the note stays at its
        instrument's level if sustain is true, else it is silent. None: the
        level applies from the start.
        """
        if not effect & 31:
            return None
        driver = self._driver(song)
        at = self._word(driver, driver.envelopes + (effect & 31) * 2 - 2)
        volumes = []
        while (pair := self._byte(driver, at)) not in (0xF0, 0xFF):
            volumes += pair >> 4, pair & 15
            at += 1
        return volumes, pair == 0xFF

    def bend(self, effect, note):
        """Offsets added to the period's low byte, one per frame.

        Starts on the frame after the note does. Returns (offsets, index the
        sequence repeats from), or None.
        """
        kind = effect & 0xE0
        if not kind:
            return None
        if kind == 0x60:
            return [-2], 0
        if kind in (0x80, 0xC0) and note == 35:
            return [0], 0  # special-cased by the driver
        start, size, repeat = {
            0x40: (0x37, 0x10, 0x10), 0x80: (0, 0x31, 0x27),
            0xA0: (0x0C, 0x2B, 0x21), 0xC0: (0, 0x31, 0x27),
        }.get(kind, (0x2D, 10, 0))
        offsets = [(self._byte(_GAME, _BENDS + start + i) ^ 0x80) - 0x80
                   for i in range(size)]
        if kind == 0x40:
            offsets.append(-10)
        return offsets, repeat

    def hit(self, song, note):
        """($400C, $400E, $400F) values, then the DMC sample: 0 (none), 1, 2."""
        driver = self._driver(song)
        at = driver.hits + (note & 63)
        return (*(self._byte(driver, at + i) for i in range(3)),
                (0, 1, 2, 0)[note >> 6])

    def sample(self, index):
        """Raw 1-bit delta samples (least significant bit first) of 1 or 2."""
        start, size = ((0x3C000, 0x71), (0x3C080, 0xF1))[index - 1]
        return self.prg[start:start + size]
