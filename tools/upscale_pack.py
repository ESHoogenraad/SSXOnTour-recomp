#!/usr/bin/env python3
"""Upscale the game's own textures into an asset mod, on Windows (docs/MODS.md). The Linux one is upscale_pack.sh.

    python tools/upscale_pack.py DUMP_DIR MOD_DIR [MODEL]

DUMP_DIR: a RECOMP_TEX_DUMP folder, or - for none. Most textures are read straight from the game's archives, so the
dump only has to hold what the game makes while it runs: the riders' outfits. MOD_DIR: the mod to write, e.g.
mods/upscaled (its textures/ is rebuilt, other files in it stay). MODEL: one Real-ESRGAN model for everything
(default: realesrgan-x4plus for courses and riders, realesrgan-x4plus-anime for menus and drawings).
--game: the game's data folder (default game/data). --work: working files (default work/upscale); a stopped run goes
on where it was, delete the folder to start over.
Needs numpy, the C compiler that builds the game, Real-ESRGAN ncnn-vulkan (REALESRGAN=<its folder, with models>) and
Microsoft's texconv from DirectXTex (TEXCONV=<texconv.exe>).

Everything becomes 4x, the skies 8x. The pack is made from your copy's art: keep it to yourself, like the generated code.
"""
import argparse
import concurrent.futures as cf
import ctypes as C
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PHOTO, DRAWN = "realesrgan-x4plus", "realesrgan-x4plus-anime"   # courses and riders; menus and drawings
LOW = 0x4000 if os.name == "nt" else 0                          # below normal priority
PAD = 8                                                         # pixels round each picture while it is upscaled
STRIP = 32                                                      # the same for a sky
UP = "up"                                                       # in the work folder: the model's results
L = None                                                        # upscale_pack.c, compiled


# ---- the C helpers ---------------------------------------------------------

def compile_helpers(work):
    global L
    src, lib = os.path.join(HERE, "upscale_pack.c"), os.path.join(work, "helpers.dll" if os.name == "nt" else "helpers.so")
    inc = next((d for d in (os.path.join(ROOT, "..", n, "src", "d3d") for n in ("xboxrecomp-ssxot", "xboxrecomp"))
                if os.path.exists(os.path.join(d, "d3d8_swizzle.h"))), None)
    if not inc:
        sys.exit("the xboxrecomp-ssxot toolkit is not beside the project: run scripts/setup first")
    if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(src):
        if os.name == "nt":
            where = os.path.expandvars(r"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe")
            if not os.path.isfile(where):
                sys.exit("no Visual Studio C++ compiler found (docs/WINDOWS.md)")
            vs = subprocess.run([where, "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                                 "-property", "installationPath"], capture_output=True, text=True).stdout.strip()
            bat = os.path.join(work, "helpers.bat")
            with open(bat, "w") as f:
                f.write(f'@call "{vs}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul 2>nul\n@cd /d "{work}"\n'
                        f'@cl /nologo /O2 /LD /I"{os.path.abspath(inc)}" "{src}" /Fe:helpers.dll\n')
            r = subprocess.run(["cmd", "/c", bat], capture_output=True, text=True)
        else:
            r = subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-I", inc, src, "-o", lib], capture_output=True, text=True)
        if not os.path.exists(lib):
            sys.exit("cannot compile upscale_pack.c:\n" + r.stdout + r.stderr)
    L = C.CDLL(lib)
    L.refpack.restype = C.c_int64
    L.refpack.argtypes = [C.c_char_p, C.c_int64, C.c_char_p, C.c_int64, C.POINTER(C.c_int64)]
    L.decode.restype = None
    L.decode.argtypes = [C.c_char_p, C.c_int, C.c_int, C.c_uint32, C.c_uint32, C.c_char_p, C.c_void_p]
    L.texkey.restype = C.c_uint64
    L.texkey.argtypes = [C.c_void_p, C.c_uint32, C.c_uint32]
    L.unpng.argtypes = [C.c_char_p, C.c_int, C.c_int, C.c_int, C.c_void_p]


def refpack(d):
    n = L.refpack(d, len(d), None, 0, None)
    if n <= 0:
        raise ValueError("bad RefPack header")
    out, used = C.create_string_buffer(n), C.c_int64()
    if L.refpack(d, len(d), out, n, C.byref(used)) != n:
        raise ValueError("bad RefPack data")
    return out.raw


# ---- pictures: TGA (BGRA, as RECOMP_TEX_DUMP writes it) and PNG ------------

def read_tga(path):
    d = open(path, "rb").read()
    w, h = struct.unpack("<HH", d[12:16])
    return np.frombuffer(d, np.uint8, w * h * 4, 18).reshape(h, w, 4)


def write_tga(path, a):
    h, w = a.shape[:2]
    with open(path, "wb") as f:
        f.write(struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, w, h, 32, 0x28))
        f.write(a.tobytes())


def write_png(path, a):
    h, w = a.shape[:2]
    raw = np.concatenate([np.zeros((h, 1), np.uint8), a.reshape(h, -1)], 1).tobytes()
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 1)) + chunk(b"IEND", b""))


def read_png(path):
    d = open(path, "rb").read()
    w, h, depth, kind = struct.unpack(">IIBB", d[16:26])
    c, p, z = {0: 1, 2: 3, 4: 2, 6: 4}[kind], 8, []
    while p < len(d):
        n = struct.unpack(">I", d[p:p + 4])[0]
        if d[p + 4:p + 8] == b"IDAT":
            z.append(d[p + 8:p + 8 + n])
        p += 12 + n
    out = np.empty((h, w, c), np.uint8)
    raw = zlib.decompress(b"".join(z))
    if depth != 8 or len(raw) != (w * c + 1) * h or not L.unpng(raw, w, h, c, out.ctypes.data):
        raise ValueError(path + ": unexpected PNG")
    return out


# ---- the game's archives ---------------------------------------------------

# EA shape record: type, flags (2 = RefPack, 0x40 = Morton order), offset of the
# palette record, of the pixels, their size, ..., width, height.
FORMATS = {0x60: (0x0C, 0.5), 0x61: (0x0E, 1), 0x78: (2, 2), 0x7B: (1, 1), 0x7D: (3, 4)}   # renderer's format, bytes a pixel
WORLD_IMAGE = re.compile(rb"[\x09\x0a]...(?=....[\x60-\x7e][\x01\x03].[\x00-\xf0].{4}\x80\x00\x00\x00)", re.S)


class Reader:
    """Collects {key: [type, width, height, [first places it was found]]} and writes each picture once."""

    def __init__(self, out):
        self.out, self.found, self.problems = out, {}, []

    def add(self, kind, a, place):
        h, w = a.shape
        key = "%016x" % L.texkey(a.ctypes.data, w, h)
        if key not in self.found:
            self.found[key] = [kind, w, h, []]
            write_tga(f"{self.out}/{key}.tga", a.view(np.uint8).reshape(h, w, 4))
        if len(self.found[key][3]) < 3:
            self.found[key][3].append(place)

    def image(self, b, place):
        kind, palette = b[0], None
        if kind not in FORMATS:
            self.problems.append(f"{place}: type {kind:02x}")
            return
        off, size = struct.unpack_from("<II", b, 8)
        w, h = struct.unpack_from("<II", b, 24)
        fmt, bpp = FORMATS[kind]
        px = b[off:off + size]
        if b[1] & 2:
            px = refpack(px)
        need = (w + 3) // 4 * ((h + 3) // 4) * int(16 * bpp) if fmt in (0x0C, 0x0E) else int(w * h * bpp)
        if not 0 < w <= 2048 or not 0 < h <= 2048 or len(px) < need:
            self.problems.append(f"{place}: {w}x{h}, {len(px)} bytes")
            return
        if kind == 0x7B:
            p = struct.unpack_from("<I", b, 4)[0]
            palette = b[p + struct.unpack_from("<I", b, p + 8)[0]:][:1024] if p else b""
            if len(palette) < 1024 or b[p] != 0x2A:
                self.problems.append(f"{place}: no palette")
                return
        a = np.empty((h, w), np.uint32)
        L.decode(px, fmt, int(bool(b[2] & 0x40)), w, h, palette, a.ctypes.data)
        self.add(kind, a, place)

    def font(self, d, place):
        """A font page: 4 bits of alpha a pixel, drawn white."""
        a = d.index(b"\x79\x01\x00\x00")
        w, h = struct.unpack_from("<II", d, a + 24)
        b = np.frombuffer(d, np.uint8, w * h // 2, a + 48)
        n = np.empty(w * h, np.uint32)
        n[::2], n[1::2] = b & 15, b >> 4
        self.add(0x79, (n * 17 << 24 | 0xFFFFFF).astype(np.uint32).reshape(h, w), place)

    def world(self, d, place):
        """A streamed course (.xsb): 32 KB blocks, each packed by itself, up to a CEND; textures lie among other records."""
        group = []
        for i in range(0, len(d) - 11, 0x8000):
            c = d[i:i + 0x8000]
            group.append(c[12:] if c[8] & 8 else refpack(c[12:]))
            if c[:4] != b"CEND":
                continue
            s, p, group = b"".join(group), 0, []
            while m := WORLD_IMAGE.search(s, p):
                a = m.start() + 8
                n, w, h = struct.unpack_from("<I", s, a + 12)[0], *struct.unpack_from("<II", s, a + 24)
                p = m.start() + 1
                if 0 < w <= 2048 and 0 < h <= 2048 and not w & w - 1 and not h & h - 1 and a + 128 + n <= len(s):
                    self.image(s[a:a + 128 + n], f"{place}:{i // 0x8000}/{m.start()}")
                    p = a + 128 + n

    def walk(self, d, place):
        if d[:2] == b"\x10\xfb":
            d = refpack(d)
        if d[:4] in (b"BIGF", b"BIG4", b"ShpX"):               # name table: offset, size, name
            p = 16
            for _ in range(struct.unpack(">I", d[8:12])[0]):
                a, n = struct.unpack(">II", d[p:p + 8])
                e = d.index(0, p + 8)
                name = d[p + 8:e].decode("latin1").split("/")[-1]
                p = e + 1
                try:
                    if d[:4] == b"ShpX":
                        self.image(d[a:a + n], f"{place}:{name}")
                    else:
                        self.walk(d[a:a + n], f"{place}|{name}")
                except (ValueError, IndexError, struct.error) as x:
                    self.problems.append(f"{place}|{name}: {x}")
        elif d[:4] == b"CBXS":
            self.world(d, place)
        elif d[:4] == b"FntF":
            self.font(d, place)


def extract(data, dumps, out):
    os.makedirs(out, exist_ok=True)
    r = Reader(out)
    for folder, _, files in os.walk(data):
        for f in sorted(files):
            if f.lower().endswith((".big", ".viv", ".xsh", ".ffn")) and "audio" not in folder.lower():
                r.walk(open(os.path.join(folder, f), "rb").read(), f)
    n = len(r.found)
    for dump in dumps:
        for f in sorted(os.listdir(dump)):
            m = re.fullmatch(r"([0-9a-f]{16})_(\d+)x(\d+)_f(..)\.tga", f)
            if m and m[1] not in r.found and m[4] != "12":     # 12: linear, the films' pictures
                r.found[m[1]] = [int(m[4], 16), int(m[2]), int(m[3]), ["dump"]]
                shutil.copy(os.path.join(dump, f), f"{out}/{m[1]}.tga")
    print(f"  {n} textures in the archives, {len(r.found) - n} more from dumps; not read: {len(r.problems)}", *r.problems[:5])
    return r.found


# ---- what is upscaled, and how ---------------------------------------------

# Raw material only: the game makes one picture per rider from these, which a dump has.
PARTS = ("torso", "legs", "face", "hats", "foot", "hand")


# The model draws faults into these: the game keeps its own.
FAULTY = ("1bd88fad62bd5760", "078024546eb0160d", "3317f9314cfb6907")


def group(v):
    place = v[3][0]
    if place == "dump":
        return "rider" if v[0] == 0x0B else "menu"
    for start, name in (("BAM.big", "world"), ("skybox", "sky"), ("texxbx", "rider")):
        if place.startswith(start):
            return name
    return "menu"


def effect(v):                                                  # sparks, dust, grain
    return v[3][0].startswith("tex.big")


def wanted(v):
    if v[0] == 0x7D and group(v) in ("world", "sky"):           # a light map: smooth, many patches in one picture
        return False
    if group(v) == "rider" and v[3][0].split("|")[-1].lower().startswith(PARTS):
        return False
    return max(v[1], v[2]) > 8


def fill(a):
    """The colour under full transparency is often noise, which the model smears into the drawing: put the nearest
    visible colour there. Not for courses and effects: some are drawn by a blend that ignores alpha."""
    c, w = a[:, :, :3].astype(np.float32), a[:, :, 3:].astype(np.float32) / 255
    levels, r = [(c * w, w)], None
    while min(levels[-1][0].shape[:2]) > 1:
        o = levels[-1][0]
        h, x = o.shape[0] // 2, o.shape[1] // 2
        levels.append(tuple(z[:h * 2, :x * 2].reshape(h, 2, x, 2, -1).sum((1, 3)) for z in levels[-1]))
    for o, t in reversed(levels):
        m = o / np.maximum(t, 1e-6)
        if r is not None:
            u = np.repeat(np.repeat(r, 2, 0), 2, 1)
            u = np.pad(u, ((0, o.shape[0] - u.shape[0]), (0, o.shape[1] - u.shape[1]), (0, 0)), "edge")
            q = np.minimum(t * 4, 1)
            m = m * q + u * (1 - q)
        r = m
    q = np.minimum(w * 4, 1)
    out = a.copy()
    out[:, :, :3] = np.clip(c * q + r * (1 - q), 0, 255).round()
    return out


def has_alpha(a):
    return a[:, :, 3].min() != a[:, :, 3].max()


def source(work, key, v):
    a = read_tga(f"{work}/original/{key}.tga")
    soft = a[:, :, 3].min() < 64 < a[:, :, 3].max()
    return fill(a) if soft and group(v) in ("menu", "rider") and not effect(v) else a


def esrgan(tool, model, src, dst):
    """Upscales what src holds and dst does not."""
    os.makedirs(dst, exist_ok=True)
    done = set(os.listdir(dst))
    for f in os.listdir(src):
        if f in done:
            os.remove(f"{src}/{f}")
    n = len(os.listdir(src))
    if not n:
        return
    r = subprocess.run([os.path.join(tool, "realesrgan-ncnn-vulkan"), "-i", src, "-o", dst, "-m", os.path.join(tool, "models"),
                        "-n", model, "-s", "4", "-f", "png"], capture_output=True, text=True, creationflags=LOW)
    left = [f for f in os.listdir(src) if not os.path.exists(f"{dst}/{f}")]
    print(f"  {os.path.basename(src)}: {n - len(left)} of {n}", flush=True)
    if r.returncode or left:
        sys.exit("Real-ESRGAN stopped:\n" + r.stderr[-1000:])


def upscale(tool, work, todo):
    """Colour and alpha apart: ncnn upscales alpha softly, and a font page is only alpha."""
    for d in ("photo", "photo_a", "drawn", "drawn_a"):
        shutil.rmtree(f"{work}/in/{d}", ignore_errors=True)
        os.makedirs(f"{work}/in/{d}")

    def prepare(item):
        key, v = item
        a, g = source(work, key, v), "drawn" if group(v) == "menu" else "photo"
        mode = "wrap" if group(v) == "world" else "edge"        # course textures repeat
        for d, px in ((g, a[:, :, 2::-1]), (g + "_a", np.repeat(a[:, :, 3:], 3, 2))):
            if (d == g or has_alpha(a)) and not os.path.exists(f"{work}/{UP}/{d}/{key}.png"):
                write_png(f"{work}/in/{d}/{key}.png", np.pad(px, ((PAD, PAD), (PAD, PAD), (0, 0)), mode))
    with cf.ThreadPoolExecutor(4) as ex:
        list(ex.map(prepare, todo.items()))
    for d in ("photo", "photo_a", "drawn", "drawn_a"):
        esrgan(tool, PHOTO if d.startswith("photo") else DRAWN, f"{work}/in/{d}", f"{work}/{UP}/{d}")


def shrink(a, k):
    h, w, c = a.shape
    return a.reshape(h // k, k, w // k, k, c).astype(np.float32).mean((1, 3))


def enlarge(a, k, lanczos):
    """k times larger: Lanczos-3, or bilinear. Edges are held."""
    r = 3 if lanczos else 1
    for ax in (0, 1):
        n = a.shape[ax]
        p = (np.arange(n * k) + .5) / k - .5
        i = np.floor(p).astype(int)
        out = total = 0
        for j in range(1 - r, r + 1):
            t = p - (i + j)
            w = np.sinc(t) * np.sinc(t / 3) if lanczos else 1 - np.abs(t)
            w = w.reshape([-1, 1, 1] if ax == 0 else [1, -1, 1]).astype(np.float32)
            out, total = out + np.take(a, np.clip(i + j, 0, n - 1), ax) * w, total + w
        a = out / total
    return a


def blur3(a):
    for ax in (0, 1):
        n = a.shape[ax]
        a = sum(np.take(a, np.clip(np.arange(n) + j, 0, n - 1), ax) for j in (-1, 0, 1)) / 3
    return a


def natural(new, old, amount, seed=1, plain=.5):
    """old: the picture, new: the model's result, 4x or 8x. The model alone looks painted (hard outlines, flat patches):
    take its colours back to the original's, mix in a share of a plain enlargement, add light grain."""
    old, k = old.astype(np.float32), new.shape[0] // old.shape[0]
    new = new + enlarge(blur3(old - shrink(new, k)), k, False)
    grain = blur3(np.random.default_rng(seed).standard_normal(new.shape[:2] + (1,)).astype(np.float32))
    return np.clip(new * (1 - plain) + (enlarge(old, k, True) * plain if plain else 0) + grain * (amount / grain.std()), 0, 255).round().astype(np.uint8)


def photo(v):                                                   # courses, and the paper behind the menus
    return group(v) == "world" or "|bg0.xsh:" in v[3][0]


def bolder():
    with open(os.path.join(HERE, "upscale_bolder.txt")) as f:
        return {key for line in f if not line.startswith("#") for key in line.split()}


def merge(work, todo):
    """Colour and alpha together again. A result that, shrunk back, is not the original (grain, a soft glow) is left
    out: the game then shows its own."""
    out, bold = [], bolder()

    def one(item):
        key, v = item
        a, g, p = source(work, key, v), "drawn" if group(v) == "menu" else "photo", PAD * 4
        h, w = a.shape[:2]
        o = np.empty((h * 4, w * 4, 4), np.uint8)
        c = read_png(f"{work}/{UP}/{g}/{key}.png")[:, :, :3].astype(np.float32)
        if photo(v):
            c = natural(c, np.pad(a[:, :, 2::-1], ((PAD, PAD), (PAD, PAD), (0, 0)), "wrap" if group(v) == "world" else "edge"),
                        2, int(key[:8], 16), .25 if key in bold else .5)
        o[:, :, :3] = c[p:-p, p:-p, ::-1]
        o[:, :, 3] = read_png(f"{work}/{UP}/{g}_a/{key}.png")[p:-p, p:-p, 0] if has_alpha(a) else a[0, 0, 3]
        d, q = np.abs(o.reshape(h, 4, w, 4, 4).astype(np.float32).mean((1, 3)) - a), a[:, :, 3:] / 255
        colour, alpha = float((d[:, :, :3] * q).sum() / 3 / max(q.sum(), 1)), float(d[:, :, 3].mean())
        if colour > (12 if effect(v) else 22) or alpha > (6 if effect(v) else 16):
            out.append(key)
        else:
            write_tga(f"{work}/new/{key}.tga", o)
    with cf.ThreadPoolExecutor(4) as ex:
        list(ex.map(one, todo.items()))
    print(f"  {len(todo) - len(out)} good, {len(out)} left as they are")
    return [k for k in todo if k not in set(out)]


# ---- the skies: 8x, on the joined panorama ----------------------------------

def panorama(pictures):
    """[(key, RGB)]: 4 horizon and 4 ground pictures of 256x128, found by their edges. -> two rows of 4, or None"""
    side = [a.astype(int) for _, a in pictures]
    nxt = [min((j for j in range(8) if j != i), key=lambda j: np.abs(side[i][:, -1] - side[j][:, 0]).mean()) for i in range(8)]

    def ring(i):
        r = [i]
        while len(r) < 4:
            r.append(nxt[r[-1]])
        return r if nxt[r[3]] == i and len(set(r)) == 4 else None
    a = ring(0)
    b = a and ring(next(i for i in range(8) if i not in a))
    if not b or set(a) & set(b):
        return None
    # the sky's top rows are smooth, the ground's are not
    a, b = sorted((a, b), key=lambda r: np.mean([np.abs(np.diff(side[i][:12], axis=1)).mean() for i in r]))
    b = min((b[s:] + b[:s] for s in range(4)), key=lambda q: sum(np.abs(side[i][-1] - side[j][0]).mean() for i, j in zip(a, q)))
    return [[pictures[i] for i in r] for r in (a, b)]


def skies(tool, work, found):
    """Writes the 8x skies; returns the keys it could not make, which then become 4x like the rest."""
    sets, plan, rest = {}, {}, []
    for key, v in found.items():
        if group(v) == "sky" and wanted(v):
            sets.setdefault(v[3][0].split("|")[1].split(":")[0], []).append((key, read_tga(f"{work}/original/{key}.tga")[:, :, 2::-1]))
    os.makedirs(f"{work}/in/sky", exist_ok=True)
    for name, pics in sets.items():
        sides, tops = [p for p in pics if p[1].shape == (128, 256, 3)], [p for p in pics if p[1].shape == (256, 256, 3)]
        rows = panorama(sides) if len(sides) == 8 else None
        if not rows or len(sides) + len(tops) != len(pics):
            rest += [k for k, _ in pics]
            continue
        plan[name] = rows
        for key, a in tops:
            plan[f"{name}_{key}"] = [[(key, a)]]
    strips = {}
    for name, rows in plan.items():
        a = np.concatenate([np.concatenate([p for _, p in r], 1) for r in rows])
        a = np.pad(a, ((0, 0), (STRIP, STRIP), (0, 0)), "wrap" if len(rows) == 2 else "edge")
        strips[name] = np.pad(a, ((STRIP, STRIP), (0, 0), (0, 0)), "edge")
        write_png(f"{work}/in/sky/{name}.png", strips[name])
    esrgan(tool, PHOTO, f"{work}/in/sky", f"{work}/{UP}/sky")
    for name, rows in plan.items():
        p, y = STRIP * 8, 0
        new = natural(enlarge(read_png(f"{work}/{UP}/sky/{name}.png")[:, :, :3].astype(np.float32), 2, True), strips[name], 3, plain=0)[p:-p, p:-p]
        for r in rows:
            x, h = 0, r[0][1].shape[0] * 8
            for key, q in r:
                w = q.shape[1] * 8
                o = np.full((h, w, 4), 255, np.uint8)
                o[:, :, :3] = new[y:y + h, x:x + w, ::-1]
                write_tga(f"{work}/new/{key}.tga", o)
                x += w
            y += h
    print(f"  {sum(len(r) for rows in plan.values() for r in rows)} sky pictures at 8x, {len(rest)} left for 4x")
    return rest


# ---- the mod ---------------------------------------------------------------

def pack(texconv, work, found, keys, mod):
    """BC7 with mips. Alpha is resized apart from colour (-sepalpha): see upscale_pack.sh."""
    new, old = mod + "/textures.new", mod + "/textures.old"
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(new)
    lists = {}
    for key in keys:
        w, h = found[key][1:3]
        lists.setdefault("FANT" if w & w - 1 or h & h - 1 else "BOX", []).append(os.path.abspath(f"{work}/new/{key}.tga"))
    jobs = [(f"{f}{i}", f, files[i::4]) for f, files in lists.items() for i in range(4) if files[i::4]]

    def run(job):
        name, flt, files = job
        with open(f"{work}/{name}.txt", "w") as f:
            f.write("\n".join(files))
        return subprocess.run([texconv, "-nologo", "-flist", f"{work}/{name}.txt", "-f", "BC7_UNORM", "-dx10", "-m", "0", "-sepalpha",
                               "-tgazeroalpha", "-if", flt, "-y", "-o", new], capture_output=True, text=True, creationflags=LOW)
    with cf.ThreadPoolExecutor(4) as ex:
        logs = list(ex.map(run, jobs))
    with open(new + "/ssx3_map.txt", "w", newline="\n") as f:
        f.write("# Real-ESRGAN upscales of the game's own textures (tools/upscale_pack.py)\n")
        for key in keys:
            path = f"{new}/{key}.dds"
            head = open(path, "rb").read(148) if os.path.exists(path) else b""
            if head[84:88] != b"DX10" or head[128] != 98:
                sys.exit(f"texconv made no good {key}.dds:\n" + "\n".join(r.stdout[-500:] + r.stderr[-500:] for r in logs if r.returncode))
            f.write(f"{key} {key}.dds\n")
    if os.path.exists(mod + "/textures"):                       # only a whole set replaces the old one
        shutil.rmtree(old, ignore_errors=True)
        os.rename(mod + "/textures", old)
    os.rename(new, mod + "/textures")
    shutil.rmtree(old, ignore_errors=True)
    with open(mod + "/mod.txt", "w", newline="\n") as f:
        f.write("Upscaled textures\nThe game's own textures at 4x, skies at 8x (made locally with Real-ESRGAN, not shared)\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dump", metavar="DUMP_DIR")
    ap.add_argument("mod", metavar="MOD_DIR")
    ap.add_argument("model", metavar="MODEL", nargs="?")
    ap.add_argument("--game", default=os.path.join(ROOT, "game", "data"))
    ap.add_argument("--work", default=os.path.join(ROOT, "work", "upscale"))
    o = ap.parse_args()
    esr, texconv = os.environ.get("REALESRGAN", ""), os.environ.get("TEXCONV", "")
    if not shutil.which(os.path.join(esr, "realesrgan-ncnn-vulkan")) or not os.path.isdir(os.path.join(esr, "models")):
        sys.exit(f"no realesrgan-ncnn-vulkan with models/ in REALESRGAN={esr}")
    if not os.path.isfile(texconv):
        sys.exit(f"no texconv at TEXCONV={texconv}")
    if o.dump != "-" and not os.path.isdir(o.dump):
        sys.exit(f"no dump folder {o.dump} (- for none)")
    if o.model:
        if not os.path.isfile(os.path.join(esr, "models", o.model + ".param")):
            sys.exit(f"no model {o.model} in {esr}/models")
        global PHOTO, DRAWN, UP
        PHOTO = DRAWN = o.model
        UP = "up-" + o.model                                    # another model's results are not reused
    work, mod = os.path.abspath(o.work).replace("\\", "/"), os.path.abspath(o.mod).replace("\\", "/")
    stopped = os.path.exists(mod + "/textures.new") and not os.path.exists(mod + "/textures")
    if os.path.exists(mod) and not stopped and not os.path.exists(mod + "/textures/ssx3_map.txt"):
        sys.exit(f"{mod} exists and is not a texture mod: choose another folder")
    os.makedirs(work + "/new", exist_ok=True)
    os.makedirs(f"{work}/{UP}", exist_ok=True)
    compile_helpers(work)
    print("1/5 read the textures", flush=True)
    found = extract(o.game, [] if o.dump == "-" else [o.dump], work + "/original")
    if not found:
        sys.exit(f"no textures in {o.game}")
    with open(work + "/found.json", "w") as f:
        json.dump(found, f)
    for key in FAULTY:
        found.pop(key, None)
    print("2/5 the skies, 8x", flush=True)
    rest = set(skies(esr, work, found))
    todo = {k: v for k, v in found.items() if wanted(v) and (group(v) != "sky" or k in rest)}
    print("3/5 everything else, 4x", flush=True)
    upscale(esr, work, todo)
    print("4/5 check and join", flush=True)
    keys = merge(work, todo) + [k for k, v in found.items() if group(v) == "sky" and wanted(v) and k not in rest]
    print("5/5 pack", flush=True)
    pack(texconv, work, found, keys, mod)
    size = sum(e.stat().st_size for e in os.scandir(mod + "/textures"))
    print(f"done: {len(keys)} textures, {size / 1e9:.1f} GB in {mod}. Turn it on in mods/load-order.txt (docs/MODS.md).")


if __name__ == "__main__":
    main()
