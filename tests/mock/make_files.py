#!/usr/bin/env python3
"""Makes small pretend game files for testing the app: python3 make_files.py <folder>"""
import pathlib, sys


def rom(title, size=0, cart=0, ram=0, color=0, length=None):
    d = bytearray(length or 32768 << size)
    d[0x104:0x108] = b"\xCE\xED\x66\x66"
    d[0x134:0x134 + len(title)] = title.encode()
    d[0x143], d[0x147], d[0x148], d[0x149] = color, cart, size, ram
    s = 0
    for b in d[0x134:0x14D]: s = (s - b - 1) & 255
    d[0x14D] = s
    return bytes(d)


def nes(kind=0):
    return b"NES\x1a\x02\x01" + bytes([(kind & 15) << 4, kind & 0xF0]) + bytes(8 + 2 * 16384 + 8192)


if __name__ == "__main__":
    out = pathlib.Path(sys.argv[1])
    for name, data in {"Good Game.gb": rom("GOOD GAME", 5, 3, 2), "Color Only.gb": rom("COLOR", color=0xC0),
                       "Too Big.gb": rom("BIG", 6, 1), "Not A Game.gb": b"hello " * 9000,
                       "Good NES.nes": nes(), "Special NES.nes": nes(5), "Zipped.zip": b"PK\3\4" + bytes(500), "Cut Short.gb": rom("SHORT", 2, 1, length=40000)}.items():
        (out / name).write_bytes(data)
