#!/usr/bin/env python3
"""Make the asset mod "SSX Blur sunset sky" from your own disc of SSX Blur for the Wii (docs/MODS.md).

    python tools/blur_sky.py WII_DISC MODS_DIR

WII_DISC: your disc as Dolphin's .rvz. An .iso of a Wii disc is encrypted: convert it in Dolphin first (right-click the
game, Convert File, RVZ). MODS_DIR: the game's mods folder; the mod is written to MODS_DIR/blur-sunset.
Needs numpy, and Python 3.14 or the package zstandard. The sky becomes 8x larger with Real-ESRGAN: the one that
tools/upscale_setup.py fetched, or REALESRGAN=<its folder, with models>. Without it, it is enlarged plainly.

Blur's sunset mountains take the place of the day sky of Roadkill, B & E and Last Call. Both games paint a sky on eight
side pictures and a top, but the domes they hang on differ in height, so the pictures are fitted to On Tour's. This
script holds nothing from either disc, only sizes and keys. The mod does: keep it to yourself.
"""
import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys

import numpy as np

import nintendo_village as nv
import upscale_pack as up

SKY = b"/p1bskyd.gsb"                                           # in data/worlds/skybox.big
# Places on the sky: the top, four pictures round the horizon, four below them. For each: the number of Blur's picture,
# and the key of On Tour's.
PLACES = [(4, "8c13ab0733dc1c4f"), (7, "f2d690dc0d49f009"), (0, "7323606cb54222f8"), (8, "746cb567840ec570"), (3, "e79a664e58a2e163"),
          (6, "99c7b5318ccb3646"), (5, "5cdc141f1b67c48b"), (1, "a2396e3be274ed7e"), (2, "b9447e72305da00e")]
ROWS = (2, 3, 4, 5), (1, 6, 7, 8)                               # the places round the horizon, and those below
TESTED = "RSXP69",                                              # the European disc
# The first 16 digits of the SHA-256 of each picture on that disc, to tell another edition's pictures.
SEEN = {0: "6793d2960cc377f6", 1: "7e285c1373903171", 2: "43fa52f43433dd05", 3: "dcabc2efc20574b4", 4: "688a53cd68d253bc",
        5: "8888b14aafdc06bd", 6: "b36f7bb9763d9b6d", 7: "ba21e4ce4c034381", 8: "e773accc331e3752"}
# The two domes. side: height at the top and the bottom of the upper row, 95 from the middle. ground: (distance, height)
# down the lower row. roof: (distance, height) across the top picture, which is 300 wide.
TOUR = dict(side=[(65, 0), (47, .188), (-11, 1)], ground=[(95, -11), (55.7, -39), (29.5, -49)],
            roof=[(150, 24.75), (138.5, 53.5), (106, 77.75), (57, 94), (0, 99.75)])
BLUR = dict(side=[(30.9017, 0), (-30.9017, 1)], ground=[(95, -30.9017), (55.7, -59.25), (29.5, -69.213)],
            roof=[(150, -25), (138.5, 3.5), (106, 28), (57, 44.25), (0, 50)])
K = 8                                                           # times larger
STRIP = 32                                                      # pixels round the pictures while they are enlarged


# ---- the Wii disc ----------------------------------------------------------

class Wii(nv.Rvz):
    """The game partition of a Wii disc. Dolphin keeps it decrypted in an .rvz, without the hashes between the data."""

    def __init__(self, path):
        super().__init__(path)
        self.f.seek(0xD8)
        n, size, at = struct.unpack(">IIQ", self.f.read(16))
        table = self.at(at, n * size)
        parts = [[struct.unpack(">IIII", table[i * size + 16 + 16 * j:i * size + 32 + 16 * j]) for j in range(2)] for i in range(n)]
        if not parts:
            sys.exit("this .rvz holds no Wii disc")
        self.part = max(parts, key=lambda p: p[1][1])           # the others are updates and channels
        self.step = self.chunk // 0x8000 * 0x7C00

    def part_group(self, i, size):
        if self.last[0] != i:
            at, n, packed = self.groups[i]
            b = self.at(at * 4, n & 0x7FFFFFFF)
            if not b:
                b = bytes(size)
            else:
                if n >> 31:
                    b = self.unpack(b)
                p = 0
                for _ in range(max(1, self.chunk // 0x200000)): # lists of hashes that differ
                    p += 2 + 22 * struct.unpack(">H", b[p:p + 2])[0]
                b = b[p if n >> 31 else p + 3 & ~3:]
                if packed:
                    b = nv.unpack_runs(b[:packed])
            self.last = i, b
        return self.last[1]

    def read(self, at, n):
        out = []
        while n > 0:
            for first, count, group, _ in self.part:
                start, size = (first - self.part[0][0]) * 0x7C00, count * 0x7C00
                if start <= at < start + size:
                    break
            else:
                break
            i = (at - start) // self.step
            b = self.part_group(group + i, min(self.step, size - i * self.step))[(at - start) % self.step:][:n]
            if not b:
                break
            out.append(b)
            at += len(b)
            n -= len(b)
        return b"".join(out)


def open_disc(path):
    if not os.path.isfile(path):
        sys.exit(f"no file {path}")
    with open(path, "rb") as f:
        head = f.read(0xD8)
    wii = b"\x5D\x1C\x9E\xA3"
    if head[:4] != b"RVZ\x01":
        sys.exit(f"{path} is " + ("an encrypted Wii disc" if head[0x18:0x1C] == wii else "not an .rvz")
                 + ": make an .rvz of your disc with Dolphin (right-click the game, Convert File, RVZ)")
    game, name = head[0x58:0x5E].decode("latin1"), head[0x78:0xB8].split(b"\0")[0].decode("latin1")
    if head[0x58 + 0x18:0x58 + 0x1C] != wii or not game.startswith("RSX"):
        sys.exit(f"this is another disc: {game} {name}. Needed: SSX Blur for the Wii")
    print(f"disc: SSX Blur ({game})")
    if game not in TESTED:
        print(f"  not a disc this script was tested with ({', '.join(TESTED)}): look at the sky before you trust it")
    return Wii(path)


def find_pictures(disc):
    """The nine pictures, by place"""
    base, _ = nv.disc_file(disc, "/data/worlds/skybox.big", 4)
    at, size = nv.member(disc, base, SKY)
    s = b""
    for i in range(size // 0x8000):
        c = disc.read(at + i * 0x8000, 0x8000)
        if c[:4] not in (b"CBXS", b"CEND"):
            break
        s += c[12:] if c[8] & 8 else nv.refpack(c[12:])
        if c[:4] == b"CEND":
            break
    found = dict(nv.pictures_in(s))
    if any(n not in found for n, _ in PLACES):
        sys.exit("the sky's pictures are not on this disc")
    other = [n for n, _ in PLACES if hashlib.sha256(found[n]).hexdigest()[:16] != SEEN[n]]
    if other:
        print(f"  not the pictures this script was tested with: {sorted(other)}. Look at the sky in the game.")
    return [nv.decode(found[n], (256, 128 if place else 256))[:, :, :3] for place, (n, _) in enumerate(PLACES)]


# ---- 8x --------------------------------------------------------------------

def enlarge(pictures, tool, work):
    """The sides joined, and the top, 8x. The model goes over them once; the step from 4x to 8x is a plain one."""
    sides = np.concatenate([np.concatenate([pictures[p] for p in row], 1) for row in ROWS])
    strips = [np.pad(np.pad(a, ((0, 0), (STRIP, STRIP), (0, 0)), how), ((STRIP, STRIP), (0, 0), (0, 0)), "edge")
              for a, how in ((sides, "wrap"), (pictures[0], "edge"))]
    if tool:
        exe = shutil.which(os.path.join(tool, "realesrgan-ncnn-vulkan"))
        if not exe:
            sys.exit(f"no realesrgan-ncnn-vulkan in {tool}")
        os.makedirs(work + "/4x")
        for i, a in enumerate(strips):
            up.write_png(f"{work}/{i}.png", np.ascontiguousarray(a))
            r = subprocess.run([exe, "-i", f"{work}/{i}.png", "-o", f"{work}/4x/{i}.png", "-m", os.path.join(tool, "models"), "-n", up.PHOTO,
                                "-s", "4", "-f", "png"], capture_output=True, text=True, errors="replace")
            if not os.path.isfile(f"{work}/4x/{i}.png"):
                sys.exit(f"Real-ESRGAN made no sky:\n{r.stderr[-1500:]}")
        big = [up.enlarge(nv.read_png(f"{work}/4x/{i}.png")[:, :, :3].astype(np.float32), 2, True) for i in range(2)]
    else:
        big = [up.enlarge(a.astype(np.float32), K, True) for a in strips]
    p = STRIP * K
    return [up.natural(b, a, 3, plain=0)[p:-p, p:-p].astype(np.float32) for b, a in zip(big, strips)]


# ---- from one dome to the other --------------------------------------------

def side_slope(dome, v):
    """Height over distance, seen from the middle, v down the sides: 0 to 1 the upper row, 1 to 2 the lower"""
    height = np.interp(v, [q[1] for q in dome["side"]], [q[0] for q in dome["side"]]) / 95
    s = np.clip(v - 1, 0, 1) * 2
    return np.where(v <= 1, height, np.interp(s, [0, 1, 2], [q[1] for q in dome["ground"]]) / np.interp(s, [0, 1, 2], [q[0] for q in dome["ground"]]))


def roof_slope(dome, r):
    return np.interp(r, [q[0] for q in dome["roof"]][::-1], [q[1] for q in dome["roof"]][::-1]) / np.maximum(r, 1e-3)


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def fit(sides, top):
    """Every direction keeps its colour. On Tour's sides reach higher than Blur's: there, and round the edge of the top,
    the sky is the top picture's colour at that height, the same all round."""
    n = top.shape[0]
    y, x = (np.mgrid[:n, :n] + .5) / n * 300 - 150
    far = np.hypot(x, y)
    ring = (far * 4).astype(int).ravel()
    count = np.maximum(np.bincount(ring), 1)
    colours = np.stack([np.bincount(ring, top[:, :, c].ravel()) / count for c in range(3)], 1)
    colours = np.stack([np.convolve(np.pad(colours[:, c], 20, "edge"), np.ones(41) / 41, "valid") for c in range(3)], 1)
    r = np.arange(1, 150, .25)
    slopes = roof_slope(BLUR, r)
    order = np.argsort(slopes)

    def where(t):
        return np.interp(t, slopes[order], r[order])

    def even(t):
        return np.stack([np.interp(where(t) * 4, np.arange(len(colours)), colours[:, c]) for c in range(3)], -1)
    rows = sides.shape[0]
    t = side_slope(TOUR, (np.arange(rows) + .5) * 2 / rows)
    v = (np.arange(20 * rows) + .5) / (10 * rows)
    at = np.interp(-t, -side_slope(BLUR, v), v) * rows / 2 - .5
    i = np.clip(np.floor(at).astype(int), 0, rows - 2)
    f = np.clip(at - i, 0, 1)[:, None, None]
    side = sides[i] * (1 - f) + sides[i + 1] * f
    angle = np.degrees(np.arctan(t)) - np.degrees(np.arctan(BLUR["side"][0][0] / 95))
    q = smooth((angle + 5) / 5)[:, None, None]
    side = side * (1 - q) + even(t)[:, None] * q
    side += np.random.default_rng(1).standard_normal(side.shape[:2] + (1,)) * np.clip((angle + 5) / 5, 0, 1)[:, None, None]
    t = roof_slope(TOUR, far)
    near = where(t) / far
    sx, sy = (x * near + 150) / 300 * n - .5, (y * near + 150) / 300 * n - .5
    ix, iy = np.clip(sx.astype(int), 0, n - 2), np.clip(sy.astype(int), 0, n - 2)
    fx, fy = np.clip(sx - ix, 0, 1)[..., None], np.clip(sy - iy, 0, 1)[..., None]
    roof = (top[iy, ix] * (1 - fx) + top[iy, ix + 1] * fx) * (1 - fy) + (top[iy + 1, ix] * (1 - fx) + top[iy + 1, ix + 1] * fx) * fy
    q = smooth((np.degrees(np.arctan(t)) - 36) / 9)[..., None]
    roof = even(t) * (1 - q) + roof * q + np.random.default_rng(2).standard_normal(roof.shape[:2] + (1,))
    out, h, w = [roof] + [None] * 8, rows // 2, side.shape[1] // 4
    for y, row in enumerate(ROWS):
        for x, place in enumerate(row):
            out[place] = side[y * h:y * h + h, x * w:x * w + w]
    return [np.dstack([a, np.full(a.shape[:2], 255.)]).round().clip(0, 255).astype(np.uint8) for a in out]


# ---- the mod ---------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("disc", metavar="WII_DISC")
    ap.add_argument("mods", metavar="MODS_DIR")
    o = ap.parse_args()
    mod = os.path.join(os.path.abspath(o.mods), "blur-sunset")
    new, old = mod + ".new", mod + ".old"
    if os.path.exists(mod) and not os.path.exists(mod + "/textures/ssx3_map.txt"):
        sys.exit(f"{mod} exists and is not this mod: move it away first")
    disc = open_disc(o.disc)
    print("1/3 the sky, from the Wii disc", flush=True)
    pictures = find_pictures(disc)
    for d in (new, old):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(new + "/textures")
    try:
        tool = nv.model_folder()
        print("2/3 8x " + ("with Real-ESRGAN" if tool else "without Real-ESRGAN (docs/MODS.md)"), flush=True)
        sky = fit(*enlarge(pictures, tool, new + "/work"))
        shutil.rmtree(new + "/work", ignore_errors=True)
        print("3/3 pack, about a minute", flush=True)
        with open(new + "/textures/ssx3_map.txt", "w", newline="\n") as f:
            f.write("# The sunset sky of SSX Blur, fitted to On Tour's (tools/blur_sky.py)\n")
            for place, (a, (_, key)) in enumerate(zip(sky, PLACES)):
                with open(f"{new}/textures/sky{place}.dds", "wb") as g:
                    g.write(nv.dds(a))
                f.write(f"{key} sky{place}.dds\n")
        with open(new + "/mod.txt", "w", newline="\n") as f:
            f.write("SSX Blur sunset sky\nSunset mountains behind Roadkill, B & E and Last Call\n")
        if os.path.exists(mod):                                 # only a whole mod replaces the old one
            os.rename(mod, old)
        os.rename(new, mod)
        shutil.rmtree(old, ignore_errors=True)
    finally:
        shutil.rmtree(new, ignore_errors=True)
    print(f"done: {mod}\nTurn on SSX Blur sunset sky in the launcher's Asset mods list, below Upscaled textures.")


if __name__ == "__main__":
    main()
