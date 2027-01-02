#!/usr/bin/env python3
"""Make the asset mod "Nintendo Village" from your own GameCube disc of SSX On Tour (docs/MODS.md).

    python tools/nintendo_village.py GAMECUBE_DISC MODS_DIR

GAMECUBE_DISC: your disc as .iso (or .gcm) or as Dolphin's .rvz. MODS_DIR: the game's mods folder; the mod is written
to MODS_DIR/nintendo-village. --game: the game's data folder (default game/data).
Needs numpy. An .rvz also needs Python 3.14, or the package zstandard with an older Python.
The pictures become 4x larger with Real-ESRGAN: the one that tools/upscale_setup.py fetched, or
REALESRGAN=<folder of Real-ESRGAN ncnn-vulkan, with its models>. Without it they stay as they are on the disc.

On the GameCube, Last Call is Nintendo Village: the same course with other pictures on its signs and screens. The mod
holds those pictures. Some of the pictures they replace also hang on other courses, and a texture mod knows a picture
only by its pixels. So the mod also holds a copy of data/worlds/BAM.big in which Last Call's own copies of them differ
by one pixel. This script holds nothing from either disc, only places and keys. The mod does: keep it to yourself.
"""
import argparse
import bz2
import concurrent.futures as cf
import hashlib
import os
import shutil
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# The GameCube's picture -> its size, and the keys of the Xbox pictures it replaces.
PICTURES = {
    783: ((128, 64), ["cc08c7f36447d261"]),
    786: ((128, 64), ["2e0ea7b522248b91"]),
    808: ((128, 64), ["b33ec3d23b438155"]),
    810: ((128, 64), ["dadc38353f615ec6"]),
    812: ((128, 64), ["86951bd591df7ecb", "6e77d3a0cb89488b", "1782d432dd9a6d73", "f8ab82b5267f3873"]),
    814: ((128, 128), ["3d0c42fe625ead3c"]),
    815: ((128, 64), ["70440f28efe42716"]),
    817: ((128, 128), ["131da1a2050c2722"]),
    819: ((128, 128), ["f19b2c9ec9553f4e"]),
    820: ((128, 128), ["581fd2c2cc22d848"]),
    822: ((128, 64), ["6a340ad127306d77", "c895070695e821e4"]),
}
PHOTOS = {814, 817, 819, 820}                                   # the rest are drawings and signs
TESTED = "GXOE69", "GXOX69"                                    # the American and a European disc: the same pictures
# The first 16 digits of the SHA-256 of each picture on those two, to tell another edition's pictures.
SEEN = {
    783: "f2b05642e15c103b", 786: "7ed036e6cf220b12", 808: "d5afbefce08827fa",
    810: "9ff273fc932b32d0", 812: "4f27f84c669341ce", 814: "753954a705e38b62",
    815: "ffdf913580c5e82e", 817: "553829621718ef1a", 819: "f0cd97e3fb2f74a2",
    820: "3db7b14cdf301fa8", 822: "79315137808c337c",
}

# data/worlds/BAM.big of the Xbox game (USA), and the bytes in it that get their lowest bit turned: one pixel each.
WORLD = "846ec10fc1c7fc592409165bfed7d76879c0b37da33a234a72b0e6e7e44fcc80"
MARKS = [
    167006373, 167047739, 167076216, 167102871, 168226477, 168273010, 168312237, 168321279, 168335126, 168373307,
    168944251, 168985856, 169027623, 169042837, 169501307, 169527723, 169575744, 171638277, 171692940, 171724348,
    171742448, 171781937, 172028210, 172071823, 172088892, 172092687, 172096336, 172774184, 172806010, 172825390,
    172844275, 173240626, 173280630, 173297056, 173326174, 173389748, 173840870, 173889373, 174347048, 174386554,
    174406026, 174421791, 174474690, 175042221, 175108894, 175148567, 175186049, 175242185, 175323080, 176320818,
    176374651, 176413982, 176438576, 176491360, 177332859, 177351847, 177390622, 177410008, 177436495, 177795378,
    177849826, 177886667, 177906016, 178018240, 178559562, 178714186, 179106098, 179184103, 179235030, 179271595,
    179311743, 179439192,
]


# ---- the GameCube disc -----------------------------------------------------

class Iso:
    def __init__(self, path):
        self.f = open(path, "rb")

    def read(self, at, n):
        self.f.seek(at)
        return self.f.read(n)


def zstd_decompress():
    try:
        from compression import zstd                            # Python 3.14
        return zstd.decompress
    except ImportError:
        pass
    try:
        import zstandard
        return lambda b: zstandard.ZstdDecompressor().decompressobj().decompress(b)
    except ImportError:
        sys.exit("reading this .rvz needs Python 3.14 or later, or: python -m pip install zstandard\n"
                 "Or convert the disc to .iso in Dolphin (right-click the game, Convert File).")


def unpack_runs(b):
    """Runs of data and of the disc's padding"""
    out, p = [], 0
    while p < len(b):
        m = struct.unpack(">I", b[p:p + 4])[0]
        p += 4
        if m >> 31:                                             # padding is made from a seed; no file holds any
            out.append(bytes(m & 0x7FFFFFFF))
            p += 68
        else:
            out.append(b[p:p + m])
            p += m
    return b"".join(out)


class Rvz:
    """Dolphin's compressed disc: https://github.com/dolphin-emu/dolphin/blob/master/docs/WiaAndRvz.md"""

    def __init__(self, path):
        self.f = open(path, "rb")
        size = struct.unpack(">I", self.f.read(0x48)[12:16])[0]
        d = self.f.read(size)
        kind, packing, _, self.chunk = struct.unpack(">IIiI", d[:16])
        if packing not in (0, 2, 5):
            sys.exit("this .rvz is packed with LZMA: convert it to .iso in Dolphin (right-click the game, Convert File)")
        self.unpack = {0: bytes, 2: bz2.decompress}.get(packing) or zstd_decompress()
        self.head = d[16:0x90]
        n, at, raw, groups, group_at, group_size = struct.unpack(">IQIIQI", d[0xB4:0xD4])
        r = self.unpack(self.at(at, raw))
        self.raw = [struct.unpack(">QQII", r[i * 24:i * 24 + 24]) for i in range(n)]
        g = self.unpack(self.at(group_at, group_size))
        self.groups = [struct.unpack(">III", g[i * 12:i * 12 + 12]) for i in range(groups)]
        self.last = None, b""

    def at(self, at, n):
        self.f.seek(at)
        return self.f.read(n)

    def group(self, i, size):
        if self.last[0] != i:
            at, n, packed = self.groups[i]
            b = self.at(at * 4, n & 0x7FFFFFFF)
            if n >> 31:
                b = self.unpack(b)
            if packed:
                b = unpack_runs(b)
            self.last = i, b or bytes(size)
        return self.last[1]

    def read(self, at, n):
        out = []
        while n > 0:
            for start, size, first, _ in self.raw:
                end = start + size
                start -= start % 0x8000
                if start <= at < end:
                    break
            else:
                break
            i = (at - start) // self.chunk
            b = self.group(first + i, min(self.chunk, end - start - i * self.chunk))[(at - start) % self.chunk:][:n]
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
        head = f.read(0x60)
    if head[:4] == b"RVZ\x01":
        disc = Rvz(path)
    elif head[0x1C:0x20] == b"\xC2\x33\x9F\x3D":
        disc = Iso(path)
    else:
        sys.exit(f"{path} is not a GameCube disc as .iso or .rvz (Dolphin can convert other formats)")
    head = disc.read(0, 0x60)
    game, name = head[:6].decode("latin1"), head[0x20:].split(b"\0")[0].decode("latin1")
    if head[0x1C:0x20] != b"\xC2\x33\x9F\x3D" or not game.startswith("GXO"):
        sys.exit(f"this is another disc: {game} {name}. Needed: SSX On Tour for the GameCube")
    print(f"disc: {name} ({game})")
    if game not in TESTED:
        print(f"  not a disc this script was tested with ({', '.join(TESTED)}): look at the course before you trust it")
    return disc


def disc_file(disc, want, unit=1):
    """-> (offset, size) of a file, from the disc's file table. unit: 4 on the Wii, which counts offsets in fours"""
    at, size = struct.unpack(">II", disc.read(0x424, 8))
    t = disc.read(at * unit, size * unit)
    n = struct.unpack(">I", t[8:12])[0]
    folders = [(n, "")]
    for i in range(1, n):
        while i >= folders[-1][0]:
            folders.pop()
        name, a, b = struct.unpack(">III", t[i * 12:i * 12 + 12])
        s = n * 12 + (name & 0xFFFFFF)
        path = folders[-1][1] + "/" + t[s:t.index(0, s)].decode("latin1")
        if name >> 24:
            folders.append((b, path))
        elif path.lower() == want:
            return a * unit, b
    sys.exit(f"no {want} on this disc")


# ---- the course's pictures -------------------------------------------------

def refpack(d):
    """EA's compression"""
    if d[:2] != b"\x10\xfb":
        raise ValueError("not RefPack")
    out, p = bytearray(), 5
    while True:
        a, n = d[p], 0
        if a < 0x80:
            k, n, back = a & 3, (a >> 2 & 7) + 3, ((a & 0x60) << 3) + d[p + 1] + 1
            p += 2
        elif a < 0xC0:
            k, n, back = d[p + 1] >> 6, (a & 0x3F) + 4, ((d[p + 1] & 0x3F) << 8) + d[p + 2] + 1
            p += 3
        elif a < 0xE0:
            k, n, back = a & 3, ((a & 0xC) << 6) + d[p + 3] + 5, ((a & 0x10) << 12) + (d[p + 1] << 8) + d[p + 2] + 1
            p += 4
        else:
            k = a & 3 if a >= 0xFC else ((a & 0x1F) + 1) * 4
            p += 1
        out += d[p:p + k]
        p += k
        if n:
            s = len(out) - back
            if back >= n:
                out += out[s:s + n]
            else:                                               # the run repeats itself
                out += (out[s:] * (n // back + 1))[:n]
        if a >= 0xFC:
            break
    if len(out) != int.from_bytes(d[2:5], "big"):
        raise ValueError("RefPack: wrong length")
    return bytes(out)


def member(disc, base, want):
    """-> (offset, size) of a file in the .big at base"""
    head, p = disc.read(base, 0x4000), 16
    for _ in range(struct.unpack(">I", head[8:12])[0]):
        a, n = struct.unpack(">II", head[p:p + 8])
        e = head.index(0, p + 8)
        if head[p + 8:e].lower().endswith(want):
            return base + a, n
        p = e + 1
    sys.exit(f"no {want.decode()} on this disc")


def pictures_in(s):
    """(number, record) of each picture in an unpacked group"""
    p = 0
    while p + 8 <= len(s):
        n, i = struct.unpack(">II", s[p:p + 8])
        kind, n = n >> 24, n & 0x3FFFFF
        if kind == 0 and n == 0 or p + 8 + n > len(s):
            break
        if kind == 9:
            yield i & 0xFFFF, s[p + 8:p + 8 + n]
        p += 8 + n


def find_pictures(disc):
    """{number: record} from the GameCube's streamed courses: 32 KB blocks, each packed by itself, up to a CEND."""
    base, _ = disc_file(disc, "/data/worlds/bam.big")
    at, size = member(disc, base, b"/bam.gsb")
    groups, first = [], 0
    for i in range(size // 0x8000):
        kind = disc.read(at + i * 0x8000, 4)
        if kind == b"CEND":
            groups.append((first, i))
            first = i + 1
        elif kind != b"CBXS":
            break
    found = {}
    for first, last in reversed(groups):                        # Last Call comes last
        s = b""
        for i in range(first, last + 1):
            c = disc.read(at + i * 0x8000, 0x8000)
            s += c[12:] if c[8] & 8 else refpack(c[12:])
        for i, b in pictures_in(s):
            if i in PICTURES:
                found.setdefault(i, b)
        if len(found) == len(PICTURES):
            return found
    sys.exit(f"pictures not found on this disc: {sorted(set(PICTURES) - set(found))}")


def rgb565(c):
    c = c.astype(int)
    return np.stack([(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31, np.full(c.shape, 255.)], -1)


def rgb5a3(c):
    c = c.astype(int)
    a = [np.where(c >> 15, (c >> s & 31) * 255 / 31, (c >> t & 15) * 17) for s, t in ((10, 8), (5, 4), (0, 0))]
    return np.stack(a + [np.where(c >> 15, 255, (c >> 12 & 7) * 255 / 7)], -1)


def decode(b, size):
    """A GameCube picture -> RGBA"""
    w, h = struct.unpack_from(">II", b, 24)
    if (w, h) != size or b[0] not in (0x19, 0x1E):
        sys.exit(f"a picture on this disc is another one: type {b[0]:02x}, {w}x{h} instead of {size[0]}x{size[1]}")
    if b[0] == 0x19:                                            # 256 colours, in tiles of 8x4
        i = np.frombuffer(b, np.uint8, w * h, 32).reshape(h // 4, w // 8, 4, 8).transpose(0, 2, 1, 3).reshape(h, w)
        at = struct.unpack_from(">I", b, 4)[0] + 32
        n = min(256, (len(b) - at) // 2)
        a = np.concatenate([rgb5a3(np.frombuffer(b, ">u2", n, at)), np.zeros((256 - n, 4))])[i]
    else:                                                       # CMPR: DXT1 in tiles of 2x2 blocks
        n = w * h // 16
        q = np.frombuffer(b, ">u2", n * 4, 32).reshape(-1, 4)
        c, d, more = rgb565(q[:, 0]), rgb565(q[:, 1]), (q[:, 0] > q[:, 1])[:, None]
        half = (c + d) / 2
        t = np.stack([c, d, np.where(more, (2 * c + d) / 3, half), np.where(more, (c + 2 * d) / 3, half * [1, 1, 1, 0])], 1)
        i = (q[:, 2].astype(np.int64) << 16 | q[:, 3])[:, None] >> (30 - 2 * np.arange(16)) & 3
        a = t[np.arange(n)[:, None], i].reshape(h // 8, w // 8, 2, 2, 4, 4, 4).transpose(0, 2, 4, 1, 3, 5, 6).reshape(h, w, 4)
    return a.round().astype(np.uint8)


# ---- 4x, with Real-ESRGAN --------------------------------------------------

def read_png(path):
    import zlib
    d, p, z = open(path, "rb").read(), 8, b""
    while p < len(d):
        n, kind = struct.unpack(">I4s", d[p:p + 8])
        if kind == b"IHDR":
            w, h, depth, colour = struct.unpack(">IIBB", d[p + 8:p + 18])
        elif kind == b"IDAT":
            z += d[p + 8:p + 8 + n]
        p += n + 12
    c = {0: 1, 2: 3, 6: 4}[colour]
    if depth != 8:
        raise ValueError(f"{path}: {depth} bits")
    raw, old, rows = zlib.decompress(z), bytearray(w * c), []
    for y in range(h):
        f, r = raw[y * (w * c + 1)], bytearray(raw[y * (w * c + 1) + 1:(y + 1) * (w * c + 1)])
        if f == 1:
            for i in range(c, w * c):
                r[i] = r[i] + r[i - c] & 255
        elif f == 2:
            r = bytearray((np.frombuffer(r, np.uint8) + np.frombuffer(old, np.uint8)).tobytes())
        elif f == 3:
            for i in range(w * c):
                r[i] = r[i] + ((r[i - c] if i >= c else 0) + old[i] >> 1) & 255
        elif f == 4:
            for i in range(w * c):
                a, b, q = r[i - c] if i >= c else 0, old[i], old[i - c] if i >= c else 0
                x, y_, v = abs(b - q), abs(a - q), abs(a + b - 2 * q)
                r[i] = r[i] + (a if x <= y_ and x <= v else b if y_ <= v else q) & 255
        rows.append(r)
        old = r
    return np.frombuffer(b"".join(rows), np.uint8).reshape(h, w, c)


def model_folder():
    """Real-ESRGAN: your own, or the one tools/upscale_setup.py fetched. "" without either."""
    fetched = os.path.join(ROOT, "work", "upscale-tools", "realesrgan")
    return os.environ.get("REALESRGAN") or (fetched if os.path.isdir(fetched) else "")


def upscale(pictures, tool, work):
    import upscale_pack as U
    exe = shutil.which(os.path.join(tool, "realesrgan-ncnn-vulkan"))
    if not exe or not os.path.isdir(os.path.join(tool, "models")):
        sys.exit(f"no realesrgan-ncnn-vulkan with models/ in REALESRGAN={tool}")
    out, pad = {}, 16
    for model, photo in ((U.PHOTO, True), (U.DRAWN, False)):
        src, dst = f"{work}/{model}", f"{work}/{model}-4x"
        os.makedirs(src)
        os.makedirs(dst)
        padded = {n: np.pad(a, ((pad, pad), (pad, pad), (0, 0)), "edge") for n, a in pictures.items() if (n in PHOTOS) == photo}
        for n, a in padded.items():
            U.write_png(f"{src}/{n}.png", np.ascontiguousarray(a[:, :, :3]))
            if a[:, :, 3].min() < 255:
                U.write_png(f"{src}/{n}a.png", np.repeat(a[:, :, 3:], 3, 2))
        r = subprocess.run([exe, "-i", src, "-o", dst, "-m", os.path.join(tool, "models"), "-n", model, "-s", "4", "-f", "png"],
                           capture_output=True, text=True, errors="replace")
        for n, a in padded.items():
            if not os.path.isfile(f"{dst}/{n}.png"):
                sys.exit(f"Real-ESRGAN made no picture {n}:\n{r.stdout[-500:]}{r.stderr[-1500:]}")
            c = U.natural(read_png(f"{dst}/{n}.png")[:, :, :3].astype(np.float32), a[:, :, :3], 2 if photo else 1, n)
            alpha = read_png(f"{dst}/{n}a.png")[:, :, :1] if a[:, :, 3].min() < 255 else np.full(c.shape[:2] + (1,), 255, np.uint8)
            out[n] = np.concatenate([c, alpha], 2)[pad * 4:-pad * 4, pad * 4:-pad * 4]
    return out


# ---- BC7 -------------------------------------------------------------------

WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64]) / 64


def bc7(a):
    """RGBA -> BC7 blocks, some rows of them at a time"""
    with cf.ThreadPoolExecutor() as ex:
        return b"".join(ex.map(lambda y: blocks(a[y:y + 16]), range(0, a.shape[0], 16)))


def blocks(a):
    """RGBA -> BC7 blocks, all of mode 6: one line of 16 colours through each 4x4 block. The game takes only BC7."""
    h, w = a.shape[:2]
    a = np.pad(a, ((0, -h % 4), (0, -w % 4), (0, 0)), "edge").astype(np.float64)
    x = a.reshape(a.shape[0] // 4, 4, -1, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4)
    mean = x.mean(1, keepdims=True)
    _, axes = np.linalg.eigh(np.einsum("nki,nkj->nij", x - mean, x - mean))
    along = np.einsum("nki,ni->nk", x - mean, axes[:, :, 3])
    ends = np.stack([mean[:, 0] + axes[:, :, 3] * along.min(1)[:, None], mean[:, 0] + axes[:, :, 3] * along.max(1)[:, None]], 1)
    best = np.full(len(x), np.inf)
    keep_e, keep_p, keep_i = np.zeros((len(x), 2, 4), int), np.zeros((len(x), 2), int), np.zeros((len(x), 16), int)
    for _ in range(4):
        for p0 in (0, 1):
            for p1 in (0, 1):                                   # each end: 7 bits a channel, and one last bit for all four
                p = np.array([p0, p1])
                e = np.clip(((ends - p[:, None]) / 2).round(), 0, 127).astype(int)
                full = e * 2 + p[:, None]
                t = np.floor(full[:, :1] + (full[:, 1:] - full[:, :1]) * WEIGHTS[:, None] + .5)
                d = ((x[:, :, None] - t[:, None]) ** 2).sum(-1)
                i = d.argmin(2)
                err = d.min(2).sum(1)
                m = err < best
                best[m], keep_e[m], keep_p[m], keep_i[m] = err[m], e[m], p, i[m]
        v = WEIGHTS[keep_i]                                     # better ends for these weights: least squares
        aa, ab, bb = ((1 - v) ** 2).sum(1), ((1 - v) * v).sum(1), (v * v).sum(1)
        det = aa * bb - ab * ab
        ax, bx = np.einsum("nk,nki->ni", 1 - v, x), np.einsum("nk,nki->ni", v, x)
        ok = det > 1e-6
        det = np.where(ok, det, 1)[:, None]
        new = np.stack([(bb[:, None] * ax - ab[:, None] * bx) / det, (aa[:, None] * bx - ab[:, None] * ax) / det], 1)
        ends = np.where(ok[:, None, None], np.clip(new, 0, 255), ends)
    flip = keep_i[:, 0] > 7                                     # the first pixel's highest bit is not stored: it must be 0
    keep_i[flip] = 15 - keep_i[flip]
    keep_e[flip], keep_p[flip] = keep_e[flip][:, ::-1], keep_p[flip][:, ::-1]
    bits = [np.broadcast_to([0, 0, 0, 0, 0, 0, 1], (len(x), 7))]
    field = lambda v, n: v[:, None] >> np.arange(n) & 1
    for c in range(4):
        bits += [field(keep_e[:, 0, c], 7), field(keep_e[:, 1, c], 7)]
    bits += [keep_p, field(keep_i[:, 0], 3)] + [field(keep_i[:, k], 4) for k in range(1, 16)]
    return np.packbits(np.concatenate(bits, 1).astype(np.uint8), axis=1, bitorder="little").tobytes()


def dds(a):
    """RGBA -> a BC7 DDS file with all its smaller sizes"""
    h, w = a.shape[:2]
    levels, a = [], a.astype(np.float64)
    while True:
        levels.append(bc7(a))
        if a.shape[:2] == (1, 1):
            break
        if a.shape[0] > 1:
            a = (a[::2] + a[1::2]) / 2
        if a.shape[1] > 1:
            a = (a[:, ::2] + a[:, 1::2]) / 2
    head = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, h, w, len(levels[0]), 1, len(levels))
    head += struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    return head + struct.pack("<5I", 98, 3, 0, 1, 0) + b"".join(levels)


# ---- the mod ---------------------------------------------------------------

def world(data, out):
    """The game's BAM.big, with Last Call's copies of the shared pictures marked."""
    path = os.path.join(data, "worlds", "BAM.big")
    if not os.path.isfile(path):
        sys.exit(f"no {path}: extract your Xbox game first, or give its data folder with --game")
    with open(path, "rb") as f:
        b = bytearray(f.read())
    if hashlib.sha256(b).hexdigest() != WORLD:
        sys.exit(f"{path} is not the one from the USA Xbox disc: without that, the places in this script are wrong")
    for i in MARKS:
        b[i] ^= 1
    os.makedirs(os.path.dirname(out))
    with open(out, "wb") as f:
        f.write(b)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("disc", metavar="GAMECUBE_DISC")
    ap.add_argument("mods", metavar="MODS_DIR")
    ap.add_argument("--game", default=os.path.join(ROOT, "game", "data"))
    o = ap.parse_args()
    mod = os.path.join(os.path.abspath(o.mods), "nintendo-village")
    new, old = mod + ".new", mod + ".old"
    if os.path.exists(mod) and not os.path.exists(mod + "/textures/ssx3_map.txt"):
        sys.exit(f"{mod} exists and is not this mod: move it away first")
    disc = open_disc(o.disc)
    print("1/3 the pictures, from the GameCube disc", flush=True)
    records = find_pictures(disc)
    pictures = {n: decode(records[n], PICTURES[n][0]) for n in sorted(records)}
    other = [n for n, b in records.items() if hashlib.sha256(b).hexdigest()[:16] != SEEN.get(n)]
    if other:
        print(f"  not the pictures this script was tested with: {sorted(other)}. Look at them in the game.")
    for d in (new, old):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(new + "/textures")
    try:
        tool = model_folder()
        print("2/3 " + ("4x with Real-ESRGAN" if tool else "as they are on the disc (set REALESRGAN for 4x)"), flush=True)
        if tool:
            pictures = upscale(pictures, tool, new + "/work")
            shutil.rmtree(new + "/work")
        with open(new + "/textures/ssx3_map.txt", "w", newline="\n") as f:
            f.write("# GameCube pictures of Nintendo Village on the Last Call course (tools/nintendo_village.py)\n")
            for n, a in pictures.items():
                with open(f"{new}/textures/gc{n}.dds", "wb") as g:
                    g.write(dds(a))
                f.writelines(f"{k} gc{n}.dds\n" for k in PICTURES[n][1])
        print("3/3 the course, from your Xbox game", flush=True)
        world(o.game, new + "/data/worlds/BAM.big")
        with open(new + "/mod.txt", "w", newline="\n") as f:
            f.write("Nintendo Village\nLast Call with the pictures of the GameCube version\n")
        if os.path.exists(mod):                                 # only a whole mod replaces the old one
            os.rename(mod, old)
        os.rename(new, mod)
        shutil.rmtree(old, ignore_errors=True)
    finally:
        shutil.rmtree(new, ignore_errors=True)
    print(f"done: {mod}\nTurn on Nintendo Village in the launcher's Asset mods list, then ride Last Call.")


if __name__ == "__main__":
    main()
