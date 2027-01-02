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

To play, start `build\launcher.exe`. Saves go to `%LOCALAPPDATA%\xboxrecomp\UDATA\45410082\`.

Different from Linux: the launcher starts the game in `build\`, so your own `keys.ini` goes there. "Fullscreen" is off by
default. The launcher shows its list of mods ([docs/MODS.md](MODS.md)) when there is a folder in `mods\`.

Controllers are read through SDL2. If a remapper such as DS4Windows is running, the game may see both the real
controller and the remapper's virtual one, as two players (from reading the code, not tried): close the remapper, or hide
the real controller from other programs.

If you have a disc image (`.iso`) instead, unpack it first: `python -I tools\xiso_extract.py <your.iso> game`. It reads a
full disc image and one with only the game partition (an XISO). Turn a compressed image (`.cci`, `.cso`, `.chd`) into an
`.iso` first.

The Windows version is the work of [ESHoogenraad](https://github.com/ESHoogenraad). The scripts and the launcher come
from [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp).
