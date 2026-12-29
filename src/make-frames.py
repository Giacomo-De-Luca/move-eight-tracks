#!/usr/bin/env python3
"""Turns startup-animation.png (38 pictures of 128x64, one below the other, 1 bit) into
octopus-frames.h: each picture as 8 rows of 128 bytes, lowest bit on top."""
import os, struct, zlib
here = os.path.dirname(os.path.abspath(__file__))
b = open(os.path.join(here, "startup-animation.png"), "rb").read()
assert b[:8] == b"\x89PNG\r\n\x1a\n"
i, data = 8, b""
while i < len(b):
    n, kind = struct.unpack(">I4s", b[i:i + 8])
    body = b[i + 8:i + 8 + n]
    if kind == b"IHDR": assert struct.unpack(">IIBBBBB", body) == (128, 38 * 64, 1, 0, 0, 0, 0), body
    if kind == b"IDAT": data += body
    i += 12 + n
raw, rows, prev = zlib.decompress(data), [], bytes(16)
for y in range(38 * 64):
    f, line = raw[y * 17], bytearray(raw[y * 17 + 1:y * 17 + 17])
    for x in range(16):
        a, u, c = (line[x - 1] if x else 0), prev[x], (prev[x - 1] if x else 0)
        p = a + u - c
        paeth = min((a, u, c), key=lambda v: abs(p - v))
        line[x] = (line[x] + (0, a, u, (a + u) // 2, paeth)[f]) & 255
    rows.append(bytes(line)); prev = bytes(line)
dot = lambda x, y: rows[y][x >> 3] >> (7 - (x & 7)) & 1
with open(os.path.join(here, "octopus-frames.h"), "w") as f:
    f.write("/* Made by make-frames.py from startup-animation.png. Do not edit. */\nstatic const uint8_t FRAMES[38][1024] = {\n")
    for k in range(38):
        f.write("{" + ",".join(str(sum(dot(x, k * 64 + r * 8 + j) << j for j in range(8))) for r in range(8) for x in range(128)) + "},\n")
    f.write("};\n")
