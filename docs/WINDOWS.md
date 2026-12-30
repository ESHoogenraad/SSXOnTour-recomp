# Building on Windows

Status: runs. Played on two PCs so far, a laptop (Ryzen 5 5500U with its built-in Radeon GPU) and a desktop (GeForce
RTX 4090): menus, Quick Play events, split screen (briefly), saving, sound, the launcher, the keyboard and a DualSense
over USB. Not tried yet: a whole Tour, Intel GPUs, Xbox controllers, controllers over Bluetooth, and rumble.

You need Windows 10 or 11 (x64), your own NTSC-U rip of the disc, and:

- Visual Studio 2022 (any edition) with the "Desktop development with C++" workload
- the [Vulkan SDK](https://vulkan.lunarg.com/), 1.4 or newer (`winget install KhronosGroup.VulkanSDK`)
- git, and Python 3.9 or newer on PATH

Put `default.xbe` and `data\` in `game\` in this repository, then run from the repository's folder:

    powershell -ExecutionPolicy Bypass -File scripts\setup.ps1
    powershell -ExecutionPolicy Bypass -File scripts\regen.ps1
    tools\build.bat

`setup.ps1` fetches the xboxrecomp toolkit into `..\xboxrecomp-ssxot`, `regen.ps1` translates the game to C, and
`build.bat` makes `build\ssxot_recomp.exe` and `build\launcher.exe`; the first time it also downloads SDL2, which reads
the controllers. After a change to `src\ssxot_overrides.c`, run `scripts\regen.ps1 lift` and build again.

After the first build, `build.bat` also makes the [upscaled textures](MODS.md#upscaled-textures) from your game files and
turns them on. That happens once, and takes about 8 minutes on a GeForce RTX 4090 and much longer on a slower card:

- It first times your graphics card and says how long it will take. If that is more than 90 minutes, it does not start.
- Only tested on that RTX 4090. Slower cards, and AMD and Intel graphics, are untested.
- It downloads 46 MB into `work\upscale-tools`: [Real-ESRGAN ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0)
  (April 2022) and [texconv](https://github.com/microsoft/DirectXTex/releases/tag/dec2026) (December 2026), from their makers' own
  releases. A file that is not exactly the known one is not used. If the toolkit's Python has no numpy, pip installs it.
- It needs 15 GB of free disk space while it works. 4 GB stays in use, of which 2 GB (`work\upscale`) may be deleted.
- To skip it, press S when it asks, or set `SSXOT_UPSCALE=0` before you build. If it fails or you stop it, the game is built
  and works all the same. `python tools\upscale_setup.py` starts it again, and goes on where it was. Add `--yes` to start
  it on a slow graphics card.
- The riders' outfits are not in it, because the game makes those while it runs. See
  [docs/MODS.md](MODS.md#upscaled-textures) for how to add them.

To play, start `build\launcher.exe`. Saves go to `%LOCALAPPDATA%\xboxrecomp\UDATA\45410082\`.

Different from Linux: the launcher starts the game in `build\`, so your own `keys.ini` goes there. "Fullscreen" is off by
default. The launcher shows its list of mods ([docs/MODS.md](MODS.md)) when there is a folder in `mods\`.

If you have a disc image (`.iso`) instead, unpack it first: `python -I tools\xiso_extract.py <your.iso> game`. It reads a
full disc image and one with only the game partition (an XISO). Turn a compressed image (`.cci`, `.cso`, `.chd`) into an
`.iso` first.

The scripts and the launcher come from [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp).
