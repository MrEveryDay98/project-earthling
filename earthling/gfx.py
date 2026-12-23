"""Tile and colour conversion."""
import math
import struct
import zlib


def nes_to_gb_tiles(data):
    """NES tiles store plane 0 then plane 1; Game Boy tiles interleave them."""
    if len(data) % 16:
        raise ValueError("tile data must be a multiple of 16 bytes")
    out = bytearray(len(data))
    for t in range(0, len(data), 16):
        out[t:t + 16:2] = data[t:t + 8]
        out[t + 1:t + 16:2] = data[t + 8:t + 16]
    return bytes(out)


def encode_gb_tile(rows):
    """Encode 8 rows of 8 colour indices (0-3)."""
    out = bytearray()
    for row in rows:
        out.append(sum((p & 1) << (7 - x) for x, p in enumerate(row)))
        out.append(sum((p >> 1) << (7 - x) for x, p in enumerate(row)))
    return bytes(out)


def rgb555(r, g, b):
    return (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10


def nes_rgb(color):
    """Approximate a NES colour (0-63) by demodulating its composite signal."""
    level, hue = (color >> 4) & 3, color & 15
    if hue > 13:
        return 0, 0, 0
    low = (0.350, 0.518, 0.962, 1.550)[level]
    high = (1.094, 1.506, 1.962, 1.962)[level]
    if hue == 0:
        low = high
    elif hue == 13:
        high = low
    y = i = q = 0.0
    for p in range(12):
        v = ((high if (hue + p) % 12 < 6 else low) - 0.518) / (1.962 - 0.518)
        y += v / 12
        i += v * math.cos(math.pi * (p + 4) / 6) / 6
        q += v * math.sin(math.pi * (p + 4) / 6) / 6
    rgb = (y + 0.956 * i + 0.621 * q,
           y - 0.272 * i - 0.647 * q,
           y - 1.107 * i + 1.704 * q)
    return tuple(round(255 * min(1, max(0, c))) for c in rgb)


def nes_palettes_to_gbc(data):
    """Convert 4-byte NES sub-palettes to little-endian BGR555.

    White has two numbers, 0x20 and 0x30. The engine tells them apart, to darken
    them as the NES does, by one step less blue for 0x20.
    """
    return b"".join(struct.pack("<H", rgb555(*nes_rgb(c)) - (0x400 if c == 0x20 else 0))
                    for c in data)


def tile_sheet_png(gb_tiles, columns=16):
    """Render tiles as a 2-bit greyscale PNG."""
    count = len(gb_tiles) // 16
    rows = -(-count // columns)
    raw = bytearray()
    for y in range(rows * 8):
        raw.append(0)  # PNG filter: none
        for col in range(columns):
            t = (y // 8) * columns + col
            lo = hi = 0
            if t < count:
                lo, hi = gb_tiles[t * 16 + y % 8 * 2:t * 16 + y % 8 * 2 + 2]
            bits = 0
            for x in range(7, -1, -1):
                bits = bits << 2 | (hi >> x & 1) << 1 | (lo >> x & 1)
            raw += bits.to_bytes(2, "big")

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body
                + struct.pack(">I", zlib.crc32(kind + body)))
    ihdr = struct.pack(">IIBBBBB", columns * 8, rows * 8, 2, 0, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
