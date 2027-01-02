# SSX On Tour for Linux and Windows

Play SSX On Tour (Xbox, 2005) as a native Linux or Windows program, at up to 4K, with smooth edges and sharp textures. It is
not an emulator: the game's own code is translated to C on your machine and built into a normal program.

![A race on Windows at 3440x1440 with the upscaled textures](docs/screenshots/race-windows.jpg)

**You need your own copy of the game: the North American (NTSC-U) Xbox version**
([how to check yours](#which-version-of-the-game)). This repository contains no game code or data. Everything made from your
copy (the translated code, the program, texture packs) stays on your machine; please don't share it.

## This fork

This is [fedetammaro's SSX On Tour project](https://github.com/fedetammaro/SSXOnTour-recomp) with a Windows version and
some extras. All credit for the port itself goes there. I offer the parts back as pull requests
([#42](https://github.com/fedetammaro/SSXOnTour-recomp/pull/42),
[#43](https://github.com/fedetammaro/SSXOnTour-recomp/pull/43), more to follow), so this fork is just a bit ahead.

What it adds:

- **Windows version:** build scripts, a launcher, and controllers (tested with a DualSense over USB).
- **60 frames a second in events** instead of 30, with fewer dips. On Windows up to 240, by interpolation.
- **Widescreen and picture fixes:** the HUD stays together, the moon stays in the sky, and the boost blur no longer smears
  the score.
- **Settings menu in the game** (Windows): F1, or Back + Start on a controller. Change draw distance, detail distance (LOD)
  and soft player shadows, and switch mods, while you play.
- **Mods list in the Windows launcher.**
- **Upscaled textures on Windows, made as part of the build,** from your own copy of the game. See
  [docs/WINDOWS.md](docs/WINDOWS.md).
- **A script for the sunset sky of SSX Blur** behind Roadkill, B & E and Last Call, made from your own Wii disc (`.rvz`). See
  [docs/MODS.md](docs/MODS.md#ssx-blur-sunset-sky).
- **A script for Nintendo Village**, the GameCube version of Last Call, made from your own GameCube disc (`.iso` or `.rvz`). See
  [docs/MODS.md](docs/MODS.md#nintendo-village).

![The same view with the game's own textures and with the upscaled textures](docs/screenshots/compare-sky.jpg)

![A rider's shadow with hard edges and with soft player shadows](docs/screenshots/compare-player-shadow.jpg)

The settings menu, over a race that waits:

![The settings menu during a race: draw distance, detail distance, soft player shadows and the mods](docs/screenshots/settings-menu.jpg)

**To play on Windows** you build the game yourself, from your own North American Xbox copy. Get this branch, then follow
[docs/WINDOWS.md](docs/WINDOWS.md):

    git clone -b everything https://github.com/ESHoogenraad/SSXOnTour-recomp.git ssxot-recomp

On Linux the new parts compile and pass the tests, but I have not played them there yet.

**Working already, scripts to follow.** These run on my own PC, but others can't make them yet:

- PlayStation button icons, from your own PlayStation 2 disc.
- Softer course shadows and a softer mountain map, next to the upscaled textures.

**Ideas for later,** no promises:

- Mirror mode: every course mirrored left to right.
- Frame rates above 60 and the settings menu on Linux.

Thanks to fedetammaro and Raajik for the port this fork is based on, to [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp) for most of the Windows parts, to
[xenophobentx/xboxrecomp](https://github.com/xenophobentx/xboxrecomp) for the frame timing, and to AmarilloNL's
[ssx3-recomp](https://github.com/AmarilloNL/ssx3-recomp) for ideas. Made with [Claude Code](https://claude.com/claude-code).

## What you get

- **Sharp at any resolution:** 480p up to 4K, with up to 8x anti-aliasing and 16x anisotropic filtering.
- **Widescreen races:** 16:9, 21:9 or 32:9, with more of the mountain on the sides and the HUD at the screen's
  edges (text across the middle, such as the event clock, stays in the middle). Menus stay 4:3 between side bars,
  as they were drawn.
- **Ink & Color** (optional): richer colours and black ink outlines on the 3D world, for a comic-book look.
- **CRT TV shader** (optional), for the old-television look.
- **Upscaled textures** (optional): an AI-upscaled copy of the game's textures, made from your own copy.
- **Shop preview** (optional): in the shops, highlighting an entry shows it on your rider without pressing A.
- Up to 4 controllers (any controller SDL knows), or the keyboard. Saving and loading work as on the Xbox.
- Fullscreen, including Steam Deck's Game Mode.
- A settings window (the launcher) for all of the above.
- **Graphics menu in the game** (optional): change the resolution, aspect ratio, anti-aliasing, texture filter and
  effects from the game's own Options menu, without a restart.
- **60 frames a second in events,** twice as many as on the Xbox. On Windows up to 240, by interpolation: the game stays at 60
  and the renderer draws extra images in between.
- **Draw distance and detail distance (LOD) sliders** (Windows): from 50%, for a slow PC, to 350%. In the launcher, and in the
  settings menu (F1) while you play.
- **Soft player shadows** (Windows): softer edges on the riders' shadows.
- **Mods on and off while you play** (Windows): texture mods change at once, other mods after a restart.
- **Nintendo Village** (optional): the GameCube version of Last Call, made from your own GameCube disc.

![The rider up close: blocky at 480p, smooth at 1080p, and with ink outlines](docs/screenshots/zoom-rider.jpg)

### Ink & Color

![A race start with Ink & Color off and on](docs/screenshots/compare-ink.jpg)

### Widescreen

![The same moment of a race at 4:3, as on the Xbox, and at 16:9 with more on both sides and the HUD at the edges](docs/screenshots/compare-widescreen.jpg)

### Upscaled textures

![The title logo with the original textures and with the upscaled textures mod, both at 1080p](docs/screenshots/compare-textures.jpg)

### The graphics menu

![The Graphics and Effects pages in the game's Options menu](docs/screenshots/graphics-menu.jpg)

### The launcher

<img src="docs/screenshots/launcher-windows.png" alt="The launcher on Windows: game files, display settings, controllers and the list of mods" width="600">

This is the one on Windows. The one on Linux looks different, but has most of the same settings.

## What works

The menus, The Tour, Quick Play races and events, the shops, controllers and keyboard, music and sound, saving and
loading. Tested on:

- **Steam Deck**: in Game Mode, fullscreen on its 16:10 screen and on an external monitor.
- **Fedora 44** with an AMD RX 6800 XT.

The crash while a level loads, the clicks in the sound and the wrong Trick-Off results of earlier builds are fixed.

Not supported yet:

- **Other regions.** Only the North American (NTSC-U) version works. Another version has its code at other addresses
  and is refused; [docs/BRINGUP.md](docs/BRINGUP.md) explains what a port to it involves.
- **macOS, browser.** (The WebAssembly build this project inherited has not been tried with this game.)

Windows (x64) works, but is new, tried on two computers so far, and only built from the source code: see
[docs/WINDOWS.md](docs/WINDOWS.md).

## Get started

First check that you have the [right version of the game](#which-version-of-the-game). Then pick one of two ways:

- [Steam Deck and beginners](#steam-deck-and-beginners): download one file and press Build.
- [From the source code](#from-the-source-code): for those who have, or want, the build tools.

### Which version of the game

| | |
| --- | --- |
| Game | SSX On Tour for the original **Xbox** (not PlayStation 2, GameCube or PSP) |
| Region | **North America (NTSC-U)**. PAL (European) discs do not work |
| Title ID | `45410082`, also written `EA-130` |

Copy it off your own disc, as one of:

- a disc image (`.iso`), either the full disc or only its game partition (often called an XISO);
- a folder with `default.xbe` and `data/`. If your copy came from a softmodded Xbox and has a `default.xbe_orig` beside
  `default.xbe`, keep it there: that is the untouched file, and the setup uses it.

The setup checks the version before it builds anything, and tells you if yours is a different one. To check it yourself,
compare your file with the ones this project was made from (`sha256sum <file>` prints the SHA-256):

| File | Size in bytes | Hashes |
| --- | --- | --- |
| Full disc image (`.iso`) | 7,825,162,240 | SHA-256 `ab2b6b81d1ec5fc975daa77076919b91eca741bfbba483b5844d5f4b0ded3391`<br>SHA-1 `8671ec6451de1be4216b668346efb6a5345daded`<br>MD5 `2ab6dd52d87911fd38f6212cc0319b08` |
| `default.xbe` | 3,739,648 | SHA-256 `09ddf99e8dc6a0ad1b63853103f0aa22ac1e1b5e24aa8bdf114af18285c82903`<br>SHA-1 `4c13bad4ef9c0e30442287ba591c03a1299aa6bb`<br>MD5 `4d96ab8abddd7d587406c6903b13a77a` |

**A different hash does not mean that your copy won't work.** A game-partition image or a softmodded `default.xbe` has
other hashes and is fine: the setup compares only the game's code, not the whole file.

### Steam Deck and beginners

<img src="docs/screenshots/setup.png" alt="The setup page: your game files, the folder to install to, and the Build button" width="420">

The setup builds the game on your own computer, from your own game files. It needs about 10 GB of free space and an
internet connection: the first time, it downloads 3.9 GB of build tools. On a Steam Deck the first build took about
14 minutes.

1. On a Steam Deck, switch to Desktop Mode and keep it plugged in.
2. Download `SSX_On_Tour-setup-...-x86_64.AppImage` from the
   [latest release](https://github.com/fedetammaro/SSXOnTour-recomp/releases/latest).
3. Allow it to run: right-click it > Properties > Permissions > tick "Allow executing file as program" (the words
   differ a little between desktops). Then open it.
4. Under "Game files", choose your disc image or folder, then press **Build**. You can close the window to stop; the
   next time, it goes on from the last finished step.
5. Press **Play**.

**To play in Game Mode:** in Desktop Mode, open Steam, choose Games > Add a Non-Steam Game > Browse, and pick
`Play SSX On Tour.sh` in the folder you installed to (`Games/SSX On Tour` in your home folder, unless you changed it).

**Settings and updates:** open the AppImage again for the settings. When a new version is out, open the new AppImage and
press **Update**: your settings, mod order and saves stay.

**On another Linux computer** you also need:

- podman and Python 3. A Steam Deck has both; elsewhere, install them with your package manager, for example
  `sudo apt install podman python3` on Ubuntu and Mint. The setup tells you if something is missing.
- A graphics card and driver with Vulkan 1.3.

**To free space afterwards,** you can delete `~/.cache/ssxot-setup` and run
`podman rmi registry.gitlab.steamos.cloud/steamrt/sniper/sdk`. The next update downloads the build tools again.

### From the source code

```bash
git clone https://github.com/fedetammaro/SSXOnTour-recomp.git ssxot-recomp
cd ssxot-recomp
scripts/linux-setup.sh /path/to/your/game      # the folder, or the .iso file
```

The script checks that your system has the build tools (and tells you which packages to install for your
distribution), checks your game files, translates the game (about 5 minutes) and builds it. It needs the Vulkan headers
1.4 or newer: Ubuntu 24.04 and Mint 22 have older ones, so use the setup AppImage there. Then:

```bash
build-linux/launcher      # the settings window, then press Play
tools/play.sh             # or start the game straight away
```

## Playing

**Controllers:** plug them in before you press Play. Any controller SDL supports works.

**Keyboard** (player 1; the game window must have focus):

| Key | Button | Key | Button |
| --- | --- | --- | --- |
| Enter | Start | Backspace | Back |
| Z / X / A / S | A / B / X / Y | Q / E | White / Black |
| 1 / 3 | Left / right trigger | Arrow keys | D-pad |
| Numpad 8 4 2 6 | Left stick | I J K L | Right stick |
| F11 or Alt+Enter | Fullscreen | F1 (Windows) | Settings menu |

**Saves** go to `~/.local/share/xboxrecomp/UDATA/45410082/`.

**Fullscreen:** on by default in the launcher ("Fullscreen"); F11 or Alt+Enter switches in the game. `tools/play.sh`
starts in a window unless you set `RECOMP_FULLSCREEN=1`.

**Widescreen:** "Aspect ratio" in the launcher. Auto follows your monitor, then the window's shape when you resize
it; "4:3 (original)" turns it off. Without the launcher: `RECOMP_WIDESCREEN=16:9 tools/play.sh` (or `21:9`, `32:9`,
`0`). Untick "HUD at the screen edges" to keep the HUD in the middle 4:3.

**Soft player shadows** (Windows): softer edges on the riders' shadows, in the launcher and the F1 menu. Without the launcher:
`RECOMP_SOFT_SHADOWS=1`.

**Draw distance and LOD** (Windows): two sliders in the launcher, and in the game with F1 or Back + Start. 100% is the
game's own; down to 50% helps a slow PC, and from the red line on you pay a lot for little. A race waits while the menu is
open. Closing it saves the values for the next start. Without the launcher: `RECOMP_DRAW_DIST=125`, `RECOMP_LOD=150`.

**Frame rate:** events draw 60 frames a second, like the menus; on the Xbox they draw 30. The game's speed is the same.
A computer that cannot keep up draws fewer frames, less evenly. `RECOMP_FPS30=1` gives the Xbox's 30 back:
`RECOMP_FPS30=1 tools/play.sh`, in the folder the setup installed `RECOMP_FPS30=1 "./Play SSX On Tour.sh"`, or in Steam the
launch options `RECOMP_FPS30=1 %command%`.

On Windows, "Frame rate" in the launcher draws up to 240 images a second, by adding images between the game's own
frames. Without the launcher: `RECOMP_FPS=144`. See [docs/HIGH-FPS.md](docs/HIGH-FPS.md).

**Intro movies** are skipped. To watch them, untick "Skip the intro movies" in the launcher, or run
`RECOMP_SKIP_INTRO=0 tools/play.sh`.

**Something wrong?** The launcher's **Open logs** button opens the log folder. Set "Log detail" to "Detailed" and
include the newest log when you report a problem.

## Optional mods

Mods are folders in `mods/`. Turn them on and set their order in the launcher's **Asset mods** list. On Windows the
F1 menu switches them too: textures at once while you play, other mods after a restart.
[docs/MODS.md](docs/MODS.md) has the details, and how to make your own.

The setup AppImage makes the first two from your game files, and turns the graphics menu on. If you built from the
source code, make them with the two commands in [docs/MODS.md](docs/MODS.md#making-the-included-mods).

- **Graphics menu**: adds GRAPHICS to the game's Options menu, with the launcher's graphics settings and a second page
  for CRT and Ink & Color. A change shows at once and is saved for the launcher too.
- **Shop preview**: in the Barber, Clothing and Gear shops, highlighting an entry shows its first item on your rider
  straight away. Nothing is bought or equipped, and B puts your old look back.
- **Upscaled textures**: the game's textures, upscaled 4x with Real-ESRGAN. You make the pack yourself, from your own
  copy, and you need this repository for it:
  1. Collect the textures: start `Play and collect textures.sh` in the installed folder (or
     `RECOMP_TEX_DUMP=texdump/ tools/play.sh` in this repository) and visit everything you want covered (menus,
     courses, riders). Each texture the game shows is saved to `texdump/`.
  2. Install [Real-ESRGAN ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan),
     [bc7enc_rdo](https://github.com/richgel999/bc7enc_rdo) and ImageMagick.
  3. Run `REALESRGAN=<Real-ESRGAN folder> BC7ENC=<bc7enc binary> tools/upscale_pack.sh texdump mods/upscaled`, with
     the paths of your `texdump` and `mods` folders. Add `realesrgan-x4plus` at the end for the general model; the
     default anime model is sharpest on menus and text.

  On Windows, the first build makes the pack by itself, straight from your game files, and turns it on. You can skip that:
  see [docs/WINDOWS.md](docs/WINDOWS.md). Only the riders' outfits have to be collected while you play:
  see [docs/MODS.md](docs/MODS.md#upscaled-textures).

- **Nintendo Village**: Last Call with the Nintendo signs of the GameCube version. You make it from your own GameCube disc
  of SSX On Tour (`.iso` or `.rvz`): `python3 tools/nintendo_village.py <disc> mods`. See
  [docs/MODS.md](docs/MODS.md#nintendo-village).

- **SSX Blur sunset sky**: the mountains of SSX Blur behind Roadkill, B & E and Last Call. You make it from your own Wii disc
  of SSX Blur (`.rvz`): `python3 tools/blur_sky.py <disc> mods`. See [docs/MODS.md](docs/MODS.md#ssx-blur-sunset-sky).

## Play on another computer

The easiest way is to run the setup AppImage there too. You can also copy the folder it installed: it holds the game,
its libraries and the start scripts, and needs only glibc 2.29 or newer and a Vulkan 1.3 driver. It holds your game files as well, so keep it to
yourself. To make the same folder from the source code, see
[docs/LINUX.md](docs/LINUX.md#one-folder-for-another-linux-machine).

## Building by hand

`scripts/linux-setup.sh` does the following:

1. `scripts/setup.sh` fetches the xboxrecomp toolkit at the pinned version into `../xboxrecomp-ssxot` and applies
   `patches/xboxrecomp-local.patch`.
2. It copies `default.xbe` into `game/` and links `data/`.
3. `scripts/regen.sh` translates the game to C.
4. `cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C build-linux` builds it.

The build needs a C compiler, CMake, Ninja, SDL2, the Vulkan headers and glslc.

## How it was done

The game's x86 code (`default.xbe`) is translated to C with
[sp00nznet/xboxrecomp](https://github.com/sp00nznet/xboxrecomp), then built with the runtime from
[koenhendriks/SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp): the Xbox kernel and libraries, audio,
input, and a Vulkan renderer for the Xbox GPU.

[docs/BRINGUP.md](docs/BRINGUP.md) lists every problem found on the way (memory layout, GPU, timers, USB, audio),
its cause and its fix, and the tools that found them. The toolkit fixes are in `patches/xboxrecomp-local.patch`;
the timer fixes are now in xboxrecomp itself ([#265](https://github.com/sp00nznet/xboxrecomp/pull/265)), and the audio
fixes are offered to it ([#266](https://github.com/sp00nznet/xboxrecomp/pull/266)).

## Credits

- [fedetammaro/SSXOnTour-recomp](https://github.com/fedetammaro/SSXOnTour-recomp): the project this fork is based on, and
  the port itself. Thank you!
- [Raajik/SSXOnTour-recomp](https://github.com/Raajik/SSXOnTour-recomp): got SSX On Tour running first. That work is in the
  project above. Thank you too!
- [sp00nznet/xboxrecomp](https://github.com/sp00nznet/xboxrecomp): the recompiler and runtime this rests on.
- [koenhendriks/SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp) and its contributors: the project this
  one was copied from, with its renderer, launcher and toolkit work.
- [xemu](https://github.com/xemu-project/xemu): the reference for the Xbox GPU and audio hardware.
- [xenophobentx/xboxrecomp](https://github.com/xenophobentx/xboxrecomp): the frame timing in this fork.
- [AmarilloNL/ssx3-recomp](https://github.com/AmarilloNL/ssx3-recomp): ideas for widescreen and the frame rates above 60.

## License

GPL-2.0-or-later, as SSX3-recomp (see [LICENSE](LICENSE)). The xboxrecomp toolkit, fetched separately, is under its
own licenses (MIT, and LGPL-2.1 for parts from xemu).

Screenshots are of the game running in this port. SSX On Tour is © 2005 Electronic Arts Inc.
