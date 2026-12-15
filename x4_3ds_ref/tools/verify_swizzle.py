"""Verify the PICA200 texture layout used by the 3DS backend.

tex3ds converts images into the swizzled layout the GPU expects. The 3DS
backend writes its tile atlas by hand, so the layout has to match tex3ds
byte for byte. This script renders a known gradient, converts it with
tex3ds and compares the result with the layout implemented in C.
"""
import struct
import subprocess
import sys
import zlib
from pathlib import Path

WIDTH = 64
HEIGHT = 64
TEX3DS = Path("C:/devkitPro/tools/bin/tex3ds.exe")
TEMP = Path("C:/Users/Oddinx/AppData/Local/Temp/opencode/swztest")


def png(path):
    """Write an RGB8 PNG whose pixels encode their own coordinates."""
    raw = bytearray()
    for y in range(HEIGHT):
        raw.append(0)
        for x in range(WIDTH):
            raw += bytes((x * 4, y * 4, 128))

    def chunk(tag, data):
        out = struct.pack(">I", len(data)) + tag + data
        return out + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0)
    blob = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
    path.write_bytes(blob)


def morton(x, y):
    """Texel index inside an 8x8 block: x in the even bits, y in the odd ones."""
    return ((x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2)
            | ((x & 4) << 2) | ((y & 4) << 3))


def expected():
    """Reference swizzled RGBA5551 image."""
    out = [0] * (WIDTH * HEIGHT)
    for by in range(HEIGHT // 8):
        for bx in range(WIDTH // 8):
            base = (by * (WIDTH // 8) + bx) * 64
            for y in range(8):
                for x in range(8):
                    px = bx * 8 + x
                    py = by * 8 + y
                    r5 = (px * 4) >> 3
                    g5 = (py * 4) >> 3
                    b5 = 128 >> 3
                    a1 = 1
                    value = (r5 << 11) | (g5 << 6) | (b5 << 1) | a1
                    out[base + morton(x, y)] = value
    return out


def main():
    TEMP.mkdir(parents=True, exist_ok=True)
    source = TEMP / "grid.png"
    raw = TEMP / "grid.raw"
    png(source)
    subprocess.run([str(TEX3DS), "-f", "rgba5551", "-z", "none", "-r",
                    "-o", str(raw), str(source)], check=True)
    data = raw.read_bytes()
    # tex3ds prefixes the payload with a four byte compression header:
    # one type byte plus the little endian uncompressed size.
    if len(data) >= 4 and struct.unpack_from("<I", data, 0)[0] & 0xFFFFFF:
        size = struct.unpack_from("<I", data, 0)[0] & 0xFFFFFF
        data = data[4:4 + size]
    words = [struct.unpack_from("<H", data, i * 2)[0] for i in range(len(data) // 2)]
    if len(words) != WIDTH * HEIGHT:
        print(f"unexpected raw size: {len(words)} words")
        return 1
    want = expected()
    failures = 0
    for index, (got, expect) in enumerate(zip(words, want)):
        if got != expect:
            failures += 1
            if failures < 12:
                block = index // 64
                inside = index % 64
                print(f"mismatch at word {index} (block {block}, offset {inside}): "
                      f"got {got:04x} expected {expect:04x}")
    if failures:
        print(f"{failures} mismatches out of {len(words)}")
        return 1
    print(f"swizzle layout confirmed for {len(words)} texels")
    return 0


if __name__ == "__main__":
    sys.exit(main())
