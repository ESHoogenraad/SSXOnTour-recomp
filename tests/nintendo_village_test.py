"""tools/nintendo_village.py: discs (.iso and .rvz), RefPack, pictures and BC7, on data built here (no game data)."""
import os
import struct
import sys
import tempfile

try:
    import numpy as np
except ImportError:
    print('skipped: no numpy')
    sys.exit(0)

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import nintendo_village as nv

fails = 0
CHUNK = 0x20000


def check(ok, what):
    global fails
    if not ok:
        print('FAIL', what)
        fails += 1


def record(kind, number, data):
    return struct.pack('>II', kind << 24 | 3 << 22 | len(data), number) + data


def picture(number):
    """A CMPR picture: every block red to blue, the four colours in its four columns."""
    w, h = nv.PICTURES[number][0]
    block = struct.pack('>HH4B', 0xF800, 0x001F, *[0b00011011] * 4)
    return struct.pack('>B23xII', 0x1E, w, h) + block * (w * h // 16)


def build_disc(numbers):
    s = b''.join(record(9, n, picture(n)) for n in numbers)
    blocks = [s[i:i + 0x7FF4] for i in range(0, len(s), 0x7FF4)]
    gsb = b''.join((b'CEND' if i == len(blocks) - 1 else b'CBXS') + bytes(4) + b'\x08\0\0\0' + b.ljust(0x7FF4, b'\0')
                   for i, b in enumerate(blocks))
    big = (b'BIGF' + struct.pack('>III', 0, 1, 0) + struct.pack('>II', 0x4000, len(gsb)) + b'data/worlds/BAM.gsb\0').ljust(0x4000, b'\0') + gsb
    names = b'\0data\0worlds\0BAM.big\0'
    fst = struct.pack('>12I', 1 << 24, 0, 4, 1 << 24 | 1, 0, 4, 1 << 24 | 6, 1, 4, 13, 0x8000, len(big)) + names
    disc = bytearray(0x8000)
    disc[:6], disc[0x1C:0x20], disc[0x20:0x2B] = b'GXOX69', b'\xC2\x33\x9F\x3D', b'SSX On Tour'
    disc[0x424:0x42C] = struct.pack('>II', 0x1000, len(fst))
    disc[0x1000:0x1000 + len(fst)] = fst
    return bytes(disc) + big


def build_rvz(disc):
    """Unpacked chunks; the second as runs, with a run of padding at its end."""
    out, groups, at = b'', [], 0x400
    for i in range(0, len(disc), CHUNK):
        c, packed = disc[i:i + CHUNK], 0
        if i == CHUNK:
            c = struct.pack('>I', len(c) - 4096) + c[:-4096] + struct.pack('>I', 1 << 31 | 4096) + b'\x55' * 68
            packed = len(c)
        c += bytes(-len(c) % 4)
        groups.append(struct.pack('>III', (at + len(out)) // 4, len(c), packed))
        out += c
    raw, g = struct.pack('>QQII', 0x80, len(disc) - 0x80, 0, len(groups)), b''.join(groups)
    d = struct.pack('>IIiI', 1, 0, 0, CHUNK) + disc[:0x80] + struct.pack('>IIQ20x', 0, 0x30, 0)
    d += struct.pack('>IQIIQI', 1, at + len(out), len(raw), len(groups), at + len(out) + len(raw), len(g))
    return (b'RVZ\x01' + bytes(8) + struct.pack('>I', len(d))).ljust(0x48, b'\0') + d.ljust(at - 0x48, b'\0') + out + raw + g


def unpack_mode6(b):
    v = int.from_bytes(b, 'little')
    take = lambda at, n: v >> at & (1 << n) - 1
    p = take(63, 1), take(64, 1)
    ends = [[take(7 + 14 * c + 7 * e, 7) * 2 + p[e] for c in range(4)] for e in (0, 1)]
    index = [take(65, 3)] + [take(68 + 4 * k, 4) for k in range(15)]
    weights = (nv.WEIGHTS * 64).astype(int)
    return take(0, 7), np.array([[(x * (64 - weights[i]) + y * weights[i] + 32) >> 6 for x, y in zip(*ends)] for i in index])


def test_discs():
    numbers = sorted(nv.PICTURES)
    disc = build_disc(numbers)
    disc = disc[:2 * CHUNK - 4096] + bytes(4096) + disc[2 * CHUNK:]    # what the .rvz holds as padding
    want = None
    with tempfile.TemporaryDirectory() as t:
        for name, data in (('a.iso', disc), ('a.rvz', build_rvz(disc))):
            path = os.path.join(t, name)
            with open(path, 'wb') as f:
                f.write(data)
            d = nv.open_disc(path)
            check(d.read(0, len(disc)) == disc, name + ': the whole disc')
            check(d.read(CHUNK - 5, 11) == disc[CHUNK - 5:CHUNK + 6], name + ': across two chunks')
            found = nv.find_pictures(d)
            check(sorted(found) == numbers, name + ': pictures')
            want = want or found
            check(found == want, name + ': the same pictures')
            d.f.close()


def test_refpack():
    d = b'\x10\xfb\x00\x00\x0c' + bytes([0b00010110, 1]) + b'ab' + b'\xff' + b'xyz'    # ab, 8 more of it, xyz: too long
    try:
        nv.refpack(d)
        check(False, 'RefPack: a wrong length is an error')
    except ValueError:
        pass
    check(nv.refpack(d[:4] + b'\x0d' + d[5:]) == b'ababababab' + b'xyz', 'RefPack: a run that repeats itself')


def test_pictures():
    a = nv.decode(picture(808), (128, 64))
    check(a.shape == (64, 128, 4) and a[5, :4].tolist() == [[255, 0, 0, 255], [0, 0, 255, 255], [170, 0, 85, 255], [85, 0, 170, 255]],
          'CMPR: %r' % a[5, :4].tolist())
    c = nv.rgb5a3(np.array([0xFFFF, 0x8000, 0x0F00, 0x7F00]))
    check(c.tolist() == [[255, 255, 255, 255], [0, 0, 0, 255], [255, 0, 0, 0], [255, 0, 0, 255]], 'RGB5A3: %r' % c.tolist())


def test_bc7():
    y, x = np.mgrid[:16, :32]
    a = np.stack([x * 8, 255 - x * 8, y * 0 + 40, y * 16], -1).astype(np.uint8)
    d = nv.dds(a)
    levels = [(32, 16), (16, 8), (8, 4), (4, 2), (2, 1), (1, 1)]
    check(d[:4] == b'DDS ' and d[84:88] == b'DX10' and struct.unpack_from('<I', d, 128)[0] == 98, 'DDS: header')
    check(struct.unpack_from('<II', d, 12) == (16, 32) and struct.unpack_from('<I', d, 28)[0] == len(levels), 'DDS: size')
    check(len(d) == 148 + sum((w + 3) // 4 * ((h + 3) // 4) * 16 for w, h in levels), 'DDS: length')
    worst = 0
    for i in range(32):
        mode, p = unpack_mode6(d[148 + i * 16:164 + i * 16])
        check(mode == 64, 'BC7: mode 6')
        by, bx = i // 8 * 4, i % 8 * 4
        worst = max(worst, np.abs(p.reshape(4, 4, 4) - a[by:by + 4, bx:bx + 4]).max())
    check(worst <= 14, 'BC7: worst difference %d' % worst)
    flat = np.full((4, 4, 4), (200, 30, 90, 255), np.uint8)
    check(np.abs(unpack_mode6(nv.bc7(flat))[1] - flat[0, 0]).max() <= 1, 'BC7: one colour')


def test_table():
    keys = [k for _, ks in nv.PICTURES.values() for k in ks]
    check(len(set(keys)) == len(keys) == 15 and len(set(nv.MARKS)) == 72 and set(nv.SEEN) == set(nv.PICTURES), 'tables')


for name, fn in list(globals().items()):
    if name.startswith('test_'):
        fn()
sys.exit(1 if fails else 0)
