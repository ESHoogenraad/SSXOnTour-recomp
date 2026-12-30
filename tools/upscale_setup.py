#!/usr/bin/env python3
"""Make the upscaled textures without separate steps, on Windows (docs/MODS.md). tools\\build.bat runs this once.

    python tools\\upscale_setup.py [DUMP_DIR]

Fetches what tools/upscale_pack.py needs (numpy, Real-ESRGAN, texconv) into work\\upscale-tools, checks it, times your
graphics card, makes mods\\upscaled from your own game files and turns it on. A stopped run goes on where it was.
DUMP_DIR: a RECOMP_TEX_DUMP folder, to add the riders' outfits.
--yes: also when it will take long. --auto: how build.bat calls it: only when there is no pack yet, once, and it never
fails the build. SSXOT_UPSCALE=0 turns that off.
"""
import argparse
import hashlib
import http.client
import os
import random
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
AGAIN = "python tools\\upscale_setup.py"
# Fixed versions from the makers' own releases: address, size, SHA-256.
ESRGAN = ("https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip",
          45474481, "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d")
TEXCONV = ("https://github.com/microsoft/DirectXTex/releases/download/dec2026/texconv.exe",
           969536, "0b45ededa2cd2ef99e90bdbbc4c201ed96e1cf6497ce188c8a6aedca91f7fa3c")
SPACE = 15                                                      # GB free while it works
PIXELS = 117                                                 # million pixels that go through the models, about
REST = 5                                                        # minutes for the work around them
LONG = 90                                                       # minutes: longer is not started without --yes


class Stop(Exception):
    pass


def fetch(what, path):
    url, size, want = what

    def good():
        if not os.path.isfile(path) or os.path.getsize(path) != size:
            return False
        with open(path, "rb") as f:
            return hashlib.sha256(f.read()).hexdigest() == want
    if good():
        return
    print(f"  downloading {url} ({size / 1e6:.0f} MB)", flush=True)
    part = path + ".part"
    try:
        with urllib.request.urlopen(url, timeout=60) as r, open(part, "wb") as f:
            shutil.copyfileobj(r, f)
        os.replace(part, path)
    except (OSError, http.client.HTTPException) as e:
        raise Stop(f"the download failed: {e}")
    if not good():
        os.remove(path)
        raise Stop(f"{url} is not the file this script knows (its SHA-256 differs): not used")


def programs(folder):
    """-> (Real-ESRGAN's folder, texconv.exe): your own with REALESRGAN and TEXCONV, else fetched"""
    esr, tex = os.environ.get("REALESRGAN"), os.environ.get("TEXCONV")
    os.makedirs(folder, exist_ok=True)
    if not esr:
        esr = os.path.join(folder, "realesrgan")
        if not os.path.isdir(esr):
            pack = os.path.join(folder, "realesrgan.zip")
            fetch(ESRGAN, pack)
            shutil.rmtree(esr + ".new", ignore_errors=True)
            with zipfile.ZipFile(pack) as z:
                z.extractall(esr + ".new")
            os.rename(esr + ".new", esr)
            os.remove(pack)
    if not tex:
        tex = os.path.join(folder, "texconv.exe")
        fetch(TEXCONV, tex)
    return esr, tex


def numpy():
    try:
        import numpy  # noqa: F401
        return
    except ImportError:
        pass
    print("  installing numpy", flush=True)
    r = subprocess.run([sys.executable, "-m", "pip", "install", "-q", "--disable-pip-version-check", "numpy"])
    if r.returncode:
        raise Stop("numpy could not be installed: python -m pip install numpy")


def png(path, w, h, seed):
    r = random.Random(seed)
    rows = b"".join(b"\0" + r.randbytes(w * 3) for _ in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def minutes(esr, work):
    """How long the whole pack takes on this graphics card, about: a few pictures through the slowest model."""
    src, dst = os.path.join(work, "try"), os.path.join(work, "try4x")
    took = []
    for n in (1, 5):                                            # the difference leaves out the start
        for d in (src, dst):
            shutil.rmtree(d, ignore_errors=True)
            os.makedirs(d)
        for i in range(n):
            png(os.path.join(src, f"{i}.png"), 272, 272, i)
        t = time.time()
        try:
            r = subprocess.run([os.path.join(esr, "realesrgan-ncnn-vulkan"), "-i", src, "-o", dst, "-m", os.path.join(esr, "models"),
                                "-n", "realesrgan-x4plus", "-s", "4", "-f", "png"], capture_output=True, text=True, errors="replace", timeout=600)
        except subprocess.TimeoutExpired:
            return 9999
        except OSError as e:
            raise Stop(f"Real-ESRGAN does not start: {e}")
        took.append(time.time() - t)
        if r.returncode or len(os.listdir(dst)) != n:
            raise Stop("Real-ESRGAN does not work with this graphics card:\n" + r.stderr[-600:])
    for d in (src, dst):
        shutil.rmtree(d, ignore_errors=True)
    return max(took[1] - took[0], .01) / (4 * .272 * .272) * PIXELS / 60 + REST


def turn_on(mods, name):
    """Lists a new mod first, so that every other mod still wins from it. One that is listed, on or off, stays so."""
    path = os.path.join(mods, "load-order.txt")
    lines = []
    if os.path.exists(path):
        with open(path, encoding="utf-8", errors="surrogateescape") as f:
            lines = f.read().splitlines()
    if any(n.strip().lower() in (name, "#off " + name) for n in lines):
        return
    at = next((i for i, n in enumerate(lines) if n.strip() and (not n.strip().startswith("#") or n.strip().startswith("#off "))), len(lines))
    with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="\n") as f:
        f.write("\n".join(lines[:at] + [name] + lines[at:]) + "\n")


def skipped(seconds=15):
    """Someone at the keyboard can still say no."""
    if os.name != "nt" or not sys.stdin or not sys.stdin.isatty():
        return False
    import msvcrt
    print(f"Press S within {seconds} seconds to skip this.", flush=True)
    end = time.time() + seconds
    while time.time() < end:
        if msvcrt.kbhit() and msvcrt.getwch().lower() == "s":
            return True
        time.sleep(.1)
    return False


def make(o):
    mod, work, tools = (os.path.join(o.mods, "upscaled"), os.path.join(o.work, "upscale"), os.path.join(o.work, "upscale-tools"))
    os.makedirs(work, exist_ok=True)
    free = shutil.disk_usage(work).free / 1e9
    if free < SPACE:
        raise Stop(f"it needs {SPACE} GB of free disk space while it works, there is {free:.0f} GB")
    numpy()
    esr, tex = programs(tools)
    m = minutes(esr, work)
    print(f"  about {m:.0f} minutes on this graphics card" if m < 9999 else "  this graphics card is very slow at it", flush=True)
    if m > LONG and not o.yes:
        raise Stop(f"that is long, so it did not start. To make them anyway: {AGAIN} --yes")
    r = subprocess.run([sys.executable, os.path.join(HERE, "upscale_pack.py"), o.dump or "-", mod, "--game", o.game, "--work", work],
                       env=dict(os.environ, REALESRGAN=esr, TEXCONV=tex))
    if r.returncode:
        raise Stop("upscale_pack.py stopped, see above")
    turn_on(o.mods, "upscaled")
    print("The upscaled textures are in the launcher's Asset mods list.")
    for d in ("original", "new", "in"):                         # the models' results stay: outfits added later need only their own
        shutil.rmtree(os.path.join(work, d), ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dump", metavar="DUMP_DIR", nargs="?")
    ap.add_argument("--auto", action="store_true")
    ap.add_argument("--yes", action="store_true")
    ap.add_argument("--game", default=os.path.join(ROOT, "game", "data"))
    ap.add_argument("--mods", default=os.path.join(ROOT, "mods"))
    ap.add_argument("--work", default=os.path.join(ROOT, "work"))
    o = ap.parse_args()
    tried = os.path.join(o.work, "upscale", "tried")
    if o.auto:
        if os.environ.get("SSXOT_UPSCALE") == "0" or os.path.exists(os.path.join(o.mods, "upscaled", "textures")) or not os.path.isdir(o.game):
            return 0
        if os.path.exists(tried):
            print(f"No upscaled textures yet. To make them: {AGAIN}")
            return 0
        os.makedirs(os.path.dirname(tried), exist_ok=True)
        open(tried, "w").close()
        print("\nThe game is built. Now the upscaled textures, once: this downloads 47 MB (Real-ESRGAN, texconv, and numpy if\n"
              f"it is missing), uses the graphics card and needs {SPACE} GB of disk space, of which 4 GB stays in use.", flush=True)
        if skipped():
            print(f"Skipped. To make them later: {AGAIN}")
            return 0
    try:
        make(o)
    except (Stop, OSError, zipfile.BadZipFile) as e:
        print(f"No upscaled textures: {e}", file=sys.stderr)
        if o.auto:
            print(f"The game itself is built and works without them. To try again: {AGAIN}", file=sys.stderr)
        return 0 if o.auto else 1
    except KeyboardInterrupt:
        print(f"\nStopped. To go on where it was: {AGAIN}", file=sys.stderr)
        return 0 if o.auto else 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
