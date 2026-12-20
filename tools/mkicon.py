#!/usr/bin/env python3
"""Draws the FlipNES icon (a NES-style controller) and writes src/win/flipnes.ico with 16, 32 and 48 px BMP entries."""
import struct
T = [
 "................",
 "................",
 ".gggggggggggggg.",
 "gkkkkkkkkkkkkkkg",
 "gkkkwkkkkkkkkkkg",
 "gkkwwwkkkkkkkkkg",
 "gkkkwkkkkkrrkrrg",
 "gkkkkkkkkkrrkrrg",
 "gkkkkkkkkkkkkkkg",
 "gggggggggggggggg",
 "gggggggggggggggg",
 ".gggggggggggggg.",
 "................",
 "................",
 "................",
 "................",
]
# make it a little more pad-like: select/start bars
T[6] = "gkkkwkkddkddkrrg"; T[7] = "gkkkkkkkkkkkkrrg"
PAL = {'.': (0, 0, 0, 0), 'g': (176, 176, 184, 255), 'k': (40, 40, 48, 255), 'w': (240, 240, 240, 255), 'r': (214, 36, 44, 255), 'd': (100, 100, 110, 255)}
def image(n):
    k = n // 16; px = []
    for y in range(n):
        for x in range(n): px.append(PAL[T[y // k][x // k]])
    return px
def entry(n):
    px = image(n); hdr = struct.pack('<IiiHHIIiiII', 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    xor = b''.join(struct.pack('<BBBB', b, g, r, a) for r, g, b, a in [px[y * n + x] for y in range(n - 1, -1, -1) for x in range(n)])
    rowb = ((n + 31) // 32) * 4; andm = bytes(rowb * n)
    return hdr + xor + andm
sizes = [16, 32, 48]; data = [entry(n) for n in sizes]
out = struct.pack('<HHH', 0, 1, len(sizes)); off = 6 + 16 * len(sizes)
for n, d in zip(sizes, data):
    out += struct.pack('<BBBBHHII', n, n, 0, 0, 1, 32, len(d), off); off += len(d)
open('src/win/flipnes.ico', 'wb').write(out + b''.join(data)); print('icon written', len(out) + sum(map(len, data)))
