#!/usr/bin/env python3
"""Pack the mascots' PNG frames into one file for the screen's flash.

    python tools/mkanim.py gato robot       # anim/<mascot>/<name>/<name>_NN.png -> anim/mascotas.bin
    python tools/mkanim.py                  # the same two as above (the default pair)

All the mascots stay in anim/; only the ones named here are packed (about 5 MB
each, the partition holds two). Load the result into the "anim" partition
(see partitions.csv):

    python -m esptool --port COMx --baud 230400 write_flash 0x310000 anim/mascotas.bin

or let tools/cambiar-mascotas.py do both steps.

The frames are mixed with the panel's background colour, so the screen needs no
transparency. Only the pixels that are not background are stored, row by row.
In the animations that follow the cache colour, the pixels of the body (the
mascot's base colour, lighter or darker) carry a mark in the lowest bit of
green so the screen knows which ones to recolour.

The order and names below must match `enum Act` in src/mascot.h.
"""
import math
import struct
import sys
from pathlib import Path

from PIL import Image, ImageChops

W, H = 228, 224
BACK = (10, 10, 18)   # same as BG in src/main.cpp
DEFAULT = ["gato", "robot"]
MAX_MASCOTS = 4

# folder -> name shown on the screen, base colour of the body (the one that is tinted),
# the lightest it may get relative to the base, and how far a pixel may stray from
# "the base colour, lighter or darker" (tighter for the cat so its white muzzle stays out)
MASCOTS = {
    "chamy": ("Chamy", (0xFF, 0x7A, 0x1A), 1.35, 30),
    "astronauta": ("Astronauta", (0xF3, 0xE6, 0xCF), 1.35, 30),
    "gato": ("Gato", (0xA1, 0xA4, 0xB1), 1.15, 22),
    "robot": ("Robot", (0x37, 0xB7, 0xB6), 1.35, 38),
}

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


def is_body(p, body):
    base, kmax, distance = body
    k = sum(a * b for a, b in zip(p, base)) / sum(b * b for b in base)   # brightness relative to the base colour
    if k < 0.4 or k > kmax:
        return False
    return math.dist(p, [k * b for b in base]) <= distance


# Some mascots' frames come out of the drawing tool without a common anchor: the
# character drifts a few dozen pixels from frame to frame. These are aligned to the
# first idle frame by matching silhouettes. Chamy's frames are already steady.
ALIGN = {"astronauta", "gato", "robot"}
# animations in which the whole body really moves (a hop, a jump): keep their motion
# and only place the first frame
FREE = {"done", "party", "poke"}


def silhouette(im):
    return im.split()[3].point(lambda v: 255 if v >= 128 else 0)


def mismatch(a, b):
    return ImageChops.difference(a, b).histogram()[255]


def best_shift(ref, mask, radius=30):
    """(dx, dy) that, applied to `mask`, makes it overlap `ref` the most."""
    half = (W // 2, H // 2)
    r2, m2 = ref.resize(half), mask.resize(half)
    cx, cy = min(((dx, dy) for dy in range(-radius, radius + 1) for dx in range(-radius, radius + 1)),
                 key=lambda d: mismatch(r2, ImageChops.offset(m2, *d)))
    cx, cy = cx * 2, cy * 2
    return min(((cx + dx, cy + dy) for dy in range(-2, 3) for dx in range(-2, 3)),
               key=lambda d: mismatch(ref, ImageChops.offset(mask, *d)))


def align_anim(images, ref, free):
    """Positions of the frames of one animation: steady inside it, close to the resting pose, never cut off."""
    masks = [silhouette(i) for i in images]
    rel = [(0, 0)] * len(images) if free else [best_shift(masks[0], m, 24) for m in masks]
    boxes = [i.split()[3].point(lambda v: 255 if v >= 16 else 0).getbbox() for i in images]
    left = min(b[0] + r[0] for b, r in zip(boxes, rel))
    top = min(b[1] + r[1] for b, r in zip(boxes, rel))
    right = max(b[2] + r[0] for b, r in zip(boxes, rel))
    bottom = max(b[3] + r[1] for b, r in zip(boxes, rel))
    cx, cy = best_shift(ref, masks[0])
    cx = max(2 - left, min(W - 2 - right, cx))     # keep everything inside the picture
    cy = max(2 - top, min(H - 2 - bottom, cy))
    return [shifted(i, cx + r[0], cy + r[1]) for i, r in zip(images, rel)], (cx, cy)


def shifted(im, dx, dy):
    out = Image.new("RGBA", im.size, (0, 0, 0, 0))
    out.paste(im, (dx, dy))
    return out


def frame_bytes(im, body, tint):
    assert im.size == (W, H), im.size
    px = im.load()
    out = bytearray()
    for y in range(H):
        row = []
        for x in range(W):
            r, g, b, a = px[x, y]
            if a < 32:
                a = 0                                    # haze that the eye cannot see but would dirty the background
            rgb = [round(c * a / 255 + k * (255 - a) / 255) for c, k in zip((r, g, b), BACK)]
            v = rgb565(*rgb)
            if tint and a >= 200:
                v &= ~0x20                               # green's lowest bit: 1 = body, 0 = anything else
                if is_body(rgb, body):
                    v |= 0x20
            row.append(v)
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


def pack_mascot(folder, body):
    """One mascot: 'CHMY' header, animation index, frame offsets (from the start of this block), frames."""
    root = Path(__file__).resolve().parent.parent / "anim" / folder
    frames = []
    ref = None
    if folder in ALIGN:
        ref = silhouette(Image.open(root / "idle" / "idle_00.png").convert("RGBA"))
    for name, fps, tint in ANIMS:
        files = sorted((root / name).glob(f"{name}_*.png"))
        assert files, f"missing frames for {folder}/{name}"
        images = [Image.open(f).convert("RGBA") for f in files]
        if ref is not None:
            images, moved = align_anim(images, ref, name in FREE)
            print(f"  {folder}/{name}: placed at {moved}")
        data = [frame_bytes(im, body, tint) for im in images]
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
    return out, count, frames


def main():
    names = sys.argv[1:] or DEFAULT
    assert 1 <= len(names) <= MAX_MASCOTS, "between 1 and 4 mascots"
    for n in names:
        assert n in MASCOTS, f"unknown mascot {n!r}; options: {', '.join(MASCOTS)}"
    assert len(set(names)) == len(names), "repeated mascot"

    blocks = []
    for n in names:
        shown, *body = MASCOTS[n]
        data, count, frames = pack_mascot(n, body)
        blocks.append((shown, data))
        print(f"{shown}: {count} frames, {len(data) / 1e6:.2f} MB")

    # directory: "MSCT", count, then per mascot a 12-byte name and the offset of its block
    dir_size = 8 + 16 * len(blocks)
    at = (dir_size + 15) & ~15
    out = bytearray(b"MSCT" + struct.pack("<HH", len(blocks), 0))
    body = bytearray()
    for shown, data in blocks:
        out += shown.encode("utf-8")[:11].ljust(12, b"\0") + struct.pack("<I", at + len(body))
        body += data
        body += b"\0" * (-len(body) % 16)
    out = bytes(out).ljust(at, b"\0") + bytes(body)
    path = Path(__file__).resolve().parent.parent / "anim" / "mascotas.bin"
    path.write_bytes(out)
    print(f"{len(out) / 1e6:.2f} MB in total -> {path.name} (the partition holds 13.57 MB)")
    assert len(out) <= 0xCF0000, "does not fit in the anim partition"


if __name__ == "__main__":
    sys.exit(main())
