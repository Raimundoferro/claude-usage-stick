#!/usr/bin/env python3
"""Pack the mascot's PNG frames into one file for the screen's flash.

    python tools/mkanim.py            # anim/chamy/<name>/<name>_NN.png -> anim/chamy.bin

The frames are mixed with the panel's background colour, so the screen needs no
transparency. Only the pixels that are not background are stored, row by row.
Load the result into the "anim" partition (see partitions.csv):

    python -m esptool --port COMx --baud 230400 write_flash 0x310000 anim/chamy.bin

The order and names below must match `enum Act` in src/mascot.h.
"""
import struct
import sys
from pathlib import Path

from PIL import Image

W, H = 228, 224
BACK = (10, 10, 18)   # same as BG in src/main.cpp

# name, frames per second, body can be tinted by the cache colour
ANIMS = [
    ("sleep", 6, False), ("idle", 8, True), ("think", 10, True), ("code", 10, True), ("run", 10, True),
    ("read", 10, True), ("web", 10, True), ("agents", 10, True), ("talk", 10, True), ("tool", 10, True),
    ("wait", 10, True), ("done", 10, True), ("oops", 10, True), ("cold", 10, False), ("full", 10, False),
    ("critical", 10, False), ("stressed", 10, True), ("party", 12, False), ("poke", 10, False),
]


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


BACK565 = rgb565(*BACK)


def frame_bytes(path):
    im = Image.open(path).convert("RGBA")
    assert im.size == (W, H), f"{path}: {im.size}"
    px = im.load()
    out = bytearray()
    for y in range(H):
        row = []
        for x in range(W):
            r, g, b, a = px[x, y]
            r, g, b = [round(c * a / 255 + k * (255 - a) / 255) for c, k in zip((r, g, b), BACK)]
            row.append(rgb565(r, g, b))
        runs, x = [], 0
        while x < W:
            if row[x] == BACK565:
                x += 1
                continue
            start, end = x, x
            while x < W and x - end <= 3:   # join runs split by up to 3 background pixels
                if row[x] != BACK565:
                    end = x
                x += 1
            runs.append((start, end - start + 1))
            x = end + 1
        out.append(len(runs))
        for start, length in runs:
            out += bytes((start, length))
            for v in row[start:start + length]:
                out += struct.pack(">H", v)   # byte order of the screen's sprite buffer
    return bytes(out)


def main():
    root = Path(__file__).resolve().parent.parent / "anim"
    frames = []
    for name, fps, tint in ANIMS:
        files = sorted((root / "chamy" / name).glob(f"{name}_*.png"))
        assert files, f"missing frames for {name}"
        data = [frame_bytes(f) for f in files]
        if len(data) > 1 and data[-1] == data[0]:
            data.pop()   # the last frame repeats the first: playing both would stall the loop
        frames.append((name, fps, tint, data))

    count = sum(len(f[3]) for f in frames)
    table_at = 12 + 8 * len(ANIMS)
    data_at = table_at + 4 * count
    blob, offsets, index = bytearray(), [], []
    for name, fps, tint, data in frames:
        index.append((len(data), fps, int(tint), table_at + 4 * len(offsets)))
        for d in data:
            offsets.append(data_at + len(blob))
            blob += d
    head = (b"CHMY" + struct.pack("<HHHH", len(ANIMS), W, H, BACK565))           # 12 bytes
    head += b"".join(struct.pack("<HBBI", *i) for i in index)
    out = head + b"".join(struct.pack("<I", o) for o in offsets) + bytes(blob)
    (root / "chamy.bin").write_bytes(out)
    print(f"{count} frames, {len(out) / 1e6:.2f} MB")
    for (name, fps, tint, data), (n, *_rest) in zip(frames, index):
        print(f"  {name:9} {len(data):2} frames @ {fps:2} fps  {sum(map(len, data)) / len(data) / 1024:5.1f} KB/frame")


if __name__ == "__main__":
    sys.exit(main())
