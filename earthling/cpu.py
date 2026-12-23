"""Runs a 6502 subroutine: enough of the processor for the source game's sound driver.

    cpu = CPU(lambda address: ...)   # how to read above the 2 KB of RAM
    cpu.ram[0x10] = 1
    cpu.call(0x8000)                 # until its rts
    cpu.writes                       # [(address, value)] outside RAM

Decimal mode, interrupts, bit, brk and undocumented instructions are missing.
"""
_ALU = "ora and eor adc sta lda cmp sbc".split()
_SHIFT = "asl rol lsr ror stx ldx dec inc".split()
_INDEX = {4: "sty", 5: "ldy", 6: "cpy", 7: "cpx"}
_BRANCHES = "bpl bmi bvc bvs bcc bcs bne beq".split()
_IMPLIED = {
    0x18: "clc", 0x38: "sec", 0xB8: "clv", 0x48: "pha", 0x68: "pla", 0x60: "rts",
    0x88: "dey", 0xA8: "tay", 0xC8: "iny", 0xE8: "inx", 0x8A: "txa", 0x98: "tya",
    0xAA: "tax", 0xCA: "dex", 0xEA: "nop", 0x0A: "asl", 0x2A: "rol", 0x4A: "lsr",
    0x6A: "ror"}
_ALU_MODES = "indirect_x zero immediate absolute indirect_y zero_x absolute_y absolute_x".split()
_MODES = {0: "immediate", 1: "zero", 3: "absolute", 5: "zero_x", 7: "absolute_x"}


def _decode(op):
    """Returns the instruction's name and addressing mode."""
    if op in _IMPLIED:
        return _IMPLIED[op], None
    if op in (0x20, 0x4C, 0x6C):
        return "jsr" if op == 0x20 else "jmp", "pointer" if op == 0x6C else "absolute"
    if op & 0x1F == 0x10:
        return _BRANCHES[op >> 5], "relative"
    group, mode = op >> 5, op >> 2 & 7
    if op & 3 == 1 and op != 0x89:
        return _ALU[group], _ALU_MODES[mode]
    name = _INDEX.get(group) if op & 3 == 0 else _SHIFT[group] if op & 3 == 2 else None
    if not name or mode not in _MODES or not mode and name not in ("ldx", "ldy", "cpx", "cpy"):
        raise ValueError(f"unsupported 6502 instruction ${op:02X}")
    mode = _MODES[mode]
    if name in ("stx", "ldx"):  # these index with y
        mode = mode.replace("_x", "_y")
    return name, mode


class CPU:
    def __init__(self, read):
        self.ram, self.read_rom, self.writes = bytearray(0x800), read, []
        self.a = self.x = self.y = self.carry = self.overflow = 0
        self.result = 0  # what the zero and negative flags follow
        self.sp = 0xFF

    def read(self, at):
        return self.ram[at] if at < 0x800 else self.read_rom(at)

    def word(self, at):
        return self.read(at) | self.read(at + 1) << 8

    def write(self, at, value):
        if at < 0x800:
            self.ram[at] = value
        else:
            self.writes.append((at, value))

    def push(self, value):
        self.ram[0x100 + self.sp] = value
        self.sp = self.sp - 1 & 0xFF

    def pull(self):
        self.sp = self.sp + 1 & 0xFF
        return self.ram[0x100 + self.sp]

    def address(self, mode, at):
        """Returns the operand's address and its size."""
        if mode == "immediate":
            return at, 1
        value = self.read(at)
        if mode == "relative":
            return at + 1 + (value ^ 0x80) - 0x80, 1
        if mode.startswith("zero"):
            return value + {"zero": 0, "zero_x": self.x, "zero_y": self.y}[mode] & 0xFF, 1
        if mode == "indirect_y":
            return self.word(value) + self.y & 0xFFFF, 1
        if mode == "indirect_x":
            return self.word(value + self.x & 0xFF), 1
        value = self.word(at)
        if mode == "pointer":
            return self.word(value), 2
        return value + {"absolute": 0, "absolute_x": self.x,
                        "absolute_y": self.y}[mode] & 0xFFFF, 2

    def add(self, value):
        total = self.a + value + self.carry
        self.overflow = ~(self.a ^ value) & (self.a ^ total) & 0x80
        self.carry, self.a = total >> 8, total & 0xFF
        self.result = self.a

    def shift(self, name, value):
        carry = self.carry if name in ("rol", "ror") else 0
        if name in ("asl", "rol"):
            self.carry, value = value >> 7, (value << 1 | carry) & 0xFF
        else:
            self.carry, value = value & 1, value >> 1 | carry << 7
        self.result = value
        return value

    def call(self, at, limit=20000):
        depth = 0
        for _ in range(limit):
            name, mode = _decode(self.read(at))
            at += 1
            if mode:
                where, size = self.address(mode, at)
                at += size
            if name == "rts":
                if not depth:
                    return
                depth -= 1
                at = (self.pull() | self.pull() << 8) + 1
            elif name == "jsr":
                depth += 1
                self.push(at - 1 >> 8)
                self.push(at - 1 & 0xFF)
                at = where
            elif name == "jmp":
                at = where
            elif mode == "relative":
                taken = {"bpl": self.result < 0x80, "bmi": self.result >= 0x80,
                         "bvc": not self.overflow, "bvs": self.overflow,
                         "bcc": not self.carry, "bcs": self.carry,
                         "bne": self.result, "beq": not self.result}[name]
                if taken:
                    at = where
            elif name in ("sta", "stx", "sty"):
                self.write(where, getattr(self, name[2]))
            elif name in ("lda", "ldx", "ldy"):
                self.result = self.read(where)
                setattr(self, name[2], self.result)
            elif name in ("cmp", "cpx", "cpy"):
                value = getattr(self, "a" if name == "cmp" else name[2]) - self.read(where)
                self.carry, self.result = int(value >= 0), value & 0xFF
            elif name in ("ora", "and", "eor"):
                value = self.read(where)
                self.a = {"ora": self.a | value, "and": self.a & value,
                          "eor": self.a ^ value}[name]
                self.result = self.a
            elif name in ("adc", "sbc"):
                self.add(self.read(where) ^ (0xFF if name == "sbc" else 0))
            elif name in ("asl", "rol", "lsr", "ror"):
                if mode:
                    self.write(where, self.shift(name, self.read(where)))
                else:
                    self.a = self.shift(name, self.a)
            elif name in ("inc", "dec"):
                self.result = self.read(where) + (1 if name == "inc" else -1) & 0xFF
                self.write(where, self.result)
            elif name in ("inx", "iny", "dex", "dey"):
                self.result = getattr(self, name[2]) + (1 if name[0] == "i" else -1) & 0xFF
                setattr(self, name[2], self.result)
            elif name in ("tax", "tay", "txa", "tya"):
                self.result = getattr(self, name[1])
                setattr(self, name[2], self.result)
            elif name == "pha":
                self.push(self.a)
            elif name == "pla":
                self.a = self.result = self.pull()
            elif name in ("clc", "sec"):
                self.carry = int(name == "sec")
            elif name == "clv":
                self.overflow = 0
        raise ValueError("a 6502 subroutine does not return")
