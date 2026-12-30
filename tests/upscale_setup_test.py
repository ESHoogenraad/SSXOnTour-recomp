"""tools/upscale_setup.py: when it runs, what it accepts, and that a failure never fails the build. No network, no game data."""
import hashlib
import os
import pathlib
import subprocess
import sys
import tempfile

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools')
sys.path.insert(0, TOOLS)
import upscale_setup as up

fails = 0


def check(ok, what):
    global fails
    if not ok:
        print('FAIL', what)
        fails += 1


def run(t, *args, **env):
    e = {k: v for k, v in os.environ.items() if k != 'SSXOT_UPSCALE'}
    return subprocess.run([sys.executable, '-B', os.path.join(TOOLS, 'upscale_setup.py'), '--game', t + '/game', '--mods', t + '/mods',
                           '--work', t + '/work', *args], env=dict(e, **env), stdin=subprocess.DEVNULL, capture_output=True, text=True)


def test_auto():
    with tempfile.TemporaryDirectory() as t:
        broken = dict(REALESRGAN=t + '/none', TEXCONV=t + '/none')
        r = run(t, '--auto', **broken)
        check(r.returncode == 0 and not r.stdout + r.stderr and not os.path.exists(t + '/work'), 'no game files: nothing')
        os.mkdir(t + '/game')
        r = run(t, '--auto', SSXOT_UPSCALE='0', **broken)
        check(r.returncode == 0 and not r.stdout + r.stderr, 'SSXOT_UPSCALE=0: nothing')
        r = run(t, '--auto', **broken)
        check(r.returncode == 0 and 'No upscaled textures' in r.stderr and 'works without them' in r.stderr, 'a failure does not fail the build: %r' % r)
        r = run(t, '--auto', **broken)
        check(r.returncode == 0 and r.stdout.startswith('No upscaled textures yet') and r.stdout.count('\n') == 1, 'the second build: one line: %r' % r.stdout)
        r = run(t, **broken)
        check(r.returncode == 1, 'by hand, a failure is an error')
        os.makedirs(t + '/mods/upscaled/textures')
        r = run(t, '--auto', **broken)
        check(r.returncode == 0 and not r.stdout + r.stderr, 'there is a pack: nothing')


def test_fetch():
    with tempfile.TemporaryDirectory() as t:
        src, out = pathlib.Path(t, 'src'), t + '/out'
        src.write_bytes(b'program')
        want = hashlib.sha256(b'program').hexdigest()
        up.fetch((src.as_uri(), 7, want), out)
        check(open(out, 'rb').read() == b'program', 'fetch')
        src.unlink()
        up.fetch((src.as_uri(), 7, want), out)                  # there already: not fetched again
        os.remove(out)
        for data, what in ((b'pr0gram', 'another file'), (None, 'no file')):
            if data:
                src.write_bytes(data)
            elif src.exists():
                src.unlink()
            try:
                up.fetch((src.as_uri(), 7, want), out)
                check(False, what + ' is accepted')
            except up.Stop:
                check(not os.path.exists(out), what + ' is left behind')


def test_turn_on():
    with tempfile.TemporaryDirectory() as t:
        p = pathlib.Path(t, 'load-order.txt')
        for old, new in ((None, 'upscaled\n'), ('# note\nshop-preview\n#off icons\n', '# note\nupscaled\nshop-preview\n#off icons\n'),
                         ('# note\n#off icons\nb\n', '# note\nupscaled\n#off icons\nb\n'), ('a\n#off upscaled\n', 'a\n#off upscaled\n'),
                         ('a\nupscaled\n', 'a\nupscaled\n')):
            if old is not None:
                p.write_text(old)
            up.turn_on(t, 'upscaled')
            check(p.read_text() == new, 'load-order.txt %r: %r' % (old, p.read_text()))


for name, fn in list(globals().items()):
    if name.startswith('test_'):
        fn()
sys.exit(1 if fails else 0)
