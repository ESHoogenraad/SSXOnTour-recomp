"""tools/blur_sky.py: a Wii disc as .rvz and the fitting of the sky, on data built here (no game data)."""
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
import blur_sky as bs

fails = 0
CHUNK = 0x20000                                                 # on the disc; 4 blocks of 0x7C00 without their hashes
STEP = CHUNK // 0x8000 * 0x7C00


def check(ok, what):
    global fails
    if not ok:
        print('FAIL', what)
        fails += 1


def build_rvz(data, game=b'RSXP69'):
    """One partition, in two pieces (16 blocks, and the rest). Groups: plain, with a hash that differs, and with runs."""
    head = bytearray(0x80)
    head[:6], head[0x18:0x1C], head[0x20:0x27] = game, b'\x5D\x1C\x9E\xA3', b'SSX Wii'
    out, groups, at = b'', [], 0x400
    for g, i in enumerate(range(0, len(data), STEP)):
        c, packed = data[i:i + STEP], 0
        if g == 1:
            c = struct.pack('>I', len(c) - 4096) + c[:-4096] + struct.pack('>I', 1 << 31 | 4096) + b'\x55' * 68
            packed = len(c)
        lists = struct.pack('>H', g % 2) + bytes(22 * (g % 2))
        c = lists + bytes(-len(lists) % 4) + c
        c += bytes(-len(c) % 4)
        groups.append(struct.pack('>III', (at + len(out)) // 4, len(c), packed))
        out += c
    blocks = len(data) // 0x7C00
    parts = bytes(16) + struct.pack('>8I', 10, 16, 0, 4, 26, blocks - 16, 4, len(groups) - 4)
    g, end = b''.join(groups), at + len(out)
    d = struct.pack('>IIiI', 2, 0, 0, CHUNK) + head + struct.pack('>IIQ20x', 1, 0x30, end)
    d += struct.pack('>IQIIQI', 0, 0, 0, len(groups), end + 0x30, len(g))
    return (b'RVZ\x01' + bytes(8) + struct.pack('>I', len(d))).ljust(0x48, b'\0') + d.ljust(at - 0x48, b'\0') + out + parts + g


def test_wii():
    data = bytearray(np.random.default_rng(1).integers(0, 256, 24 * 0x7C00, np.uint8).tobytes())
    data[2 * STEP - 4096:2 * STEP] = bytes(4096)                # what the .rvz holds as padding
    data = bytes(data)
    with tempfile.TemporaryDirectory() as t:
        path = os.path.join(t, 'a.rvz')
        with open(path, 'wb') as f:
            f.write(build_rvz(data))
        d = bs.open_disc(path)
        check(d.read(0, len(data)) == data, 'the whole partition')
        check(d.read(16 * 0x7C00 - 5, 11) == data[16 * 0x7C00 - 5:16 * 0x7C00 + 6], 'across its two pieces')
        d.f.close()
        for name, b in (('b.iso', bytes(0x18) + b'\x5D\x1C\x9E\xA3' + bytes(200)), ('c.rvz', build_rvz(data, b'RMCP01'))):
            path = os.path.join(t, name)
            with open(path, 'wb') as f:
                f.write(b)
            try:
                bs.open_disc(path)
                check(False, name + ' is refused')
            except SystemExit as e:
                check(('encrypted' if name == 'b.iso' else 'another disc') in str(e), name + ': %s' % e)


def test_fit():
    """Blur's horizon comes out on On Tour's, and a sky of one colour stays that."""
    sides, top = np.zeros((512, 1024, 3), np.float32), np.full((256, 256, 3), 200, np.float32)
    sides[:128] = 200                                           # Blur's horizon: halfway down the upper row
    out = bs.fit(sides, top)
    check([a.shape for a in out] == [(256, 256, 4)] * 9, 'sizes: %r' % [a.shape for a in out])
    column = out[2][:, 100, 0].astype(int)
    line = int(np.argmax(column < 100))
    want = (.188 + (47 / 58) * .812) * 256                      # height 0 in On Tour's upper row
    check(abs(line - want) <= 3, 'horizon at %d, not %d' % (line, want))
    check(np.abs(out[0][:, :, :3].astype(int) - 200).max() <= 6, 'the top keeps its colour')


def test_table():
    check(sorted(n for n, _ in bs.PLACES) == list(range(9)) and len({k for _, k in bs.PLACES}) == 9 and sorted(sum(bs.ROWS, ())) == list(range(1, 9)), 'places')


for name, fn in list(globals().items()):
    if name.startswith('test_'):
        fn()
sys.exit(1 if fails else 0)
