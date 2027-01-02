# Asset mods

A mod is a folder in `mods/`, next to `hd-textures/` (the game's working directory; `RECOMP_MODS_DIR` points
elsewhere). Turn mods on and order them in the launcher's **Asset mods** list, or by hand in
`mods/load-order.txt`: one folder name per line, `#` starts a comment, and a **later line wins** when two mods
change the same file. A mod that is not listed is off; the launcher writes one you turn off as `#off name`, so
that it keeps its place. The launcher rewrites this file, so other comments in it do not survive.

```text
mods/
├── load-order.txt
└── my-mod/
    ├── mod.txt              # line 1: the mod's name; line 2: what it does (shown in the launcher)
    ├── data/...             # replaces the game file at the same path under game/data/
    └── textures/            # a texture pack, same format as hd-textures/
        ├── ssx3_map.txt     # <texture key> <file.dds> [a2]
        └── *.dds            # BC7 (DXGI 98/99), DX10 header
```

- **Files**: whole files only. When the game opens `data/char/anm.big`, it gets `mods/my-mod/data/char/anm.big`
  if an enabled mod has it, else the game's own. Names match without regard to case. SSX 3 does not write to its
  game folder, so mod files are only read; the layer itself does not block a write.
  The SSX modding community's tools (for example SSXModding/SSXTools) read and write SSX 3's formats.
- **Files inside an archive**: the game asks for some as `screens.viv|data/...`. Name the mod's file with `@` for the
  `|`: `data/fe/screens/screens.viv@data/...`. exFAT, FAT32 and NTFS refuse `|` in a name, so a mod copied on a USB
  stick or SD card lost those files. A name with `|` still works where the disk allows it.
- **Textures**: a texture key is the hash of the original texture's pixels. `RECOMP_TEX_DUMP=<dir>` writes every
  texture the game decodes as `<key>_<w>x<h>_f<format>.tga`, so you can find the key of the one you want to change.
  A surface redrawn every frame is written for its first 8 frames only: from an address's 9th new set of pixels, each
  less than a second after the last, nothing more is written. Up to 8 palettes of one texture are all kept; a texture
  first drawn at such an address within that second is missed. **Verified**
  (`tests/hdtex_dump_test.c`; before it, a 23-minute play wrote 17,794 files, 4 GB, about 15,300 of them the rider's
  shadow, the pillarbox frame and other surfaces redrawn every frame, **Observed** in the user's collect run).
  The enabled mods' packs come before the HD pack, in the same order as the files; `RECOMP_HDTEX=0` turns off only
  the HD pack.
- **While playing** (Windows): the F1 menu lists the same mods, On or Off. A mod with only `textures/` changes at
  once, in a race too: the maps are read again and every texture is made anew. A mod with a `data/` folder changes
  after a restart, with its textures, since the game has already read its files. The order is the launcher's. Closing
  the menu writes `load-order.txt`.
- The session log says which mods are on (`[SETTINGS] asset mods: ...`); `xbox_kernel.log` names each file a mod
  replaced, once.

Mods ship only their own work: no files from the game.

## Making the included mods

The setup AppImage makes `graphics-menu` and `shop-preview` by itself. In a clone, make them from your own game files,
then turn them on in the launcher:

```bash
python3 tools/graphics_menu_mod.py game mods
python3 tools/shop_preview_mod.py game mods
```

## Upscaled textures

`tools/upscale_pack.sh DUMP MOD [MODEL]` turns a `RECOMP_TEX_DUMP` folder into a texture mod: Real-ESRGAN
(ncnn-vulkan, x4) on each texture, then BC7 with bc7enc (bc7enc_rdo) and a full mip chain. `MODEL` is
`realesrgan-x4plus-anime` (default, sharpest on menus and text) or `realesrgan-x4plus` (the general model). Each
mip level is resized one channel at a time: ImageMagick's alpha-weighted resize turned the colour of a glow texture
with near-zero alpha black, which showed as a black block. A texture that is not opaque also has its alpha run
through the model as a grey image: Real-ESRGAN ncnn upscales alpha softly, and font pages keep their glyphs only in
alpha (flat white colour), so every menu word stayed blurry. **Observed** (one font page, old and new alpha side by
side, 2026-10-26). Dump while playing every mode you want covered; the
pack covers only the textures in the dump. A pack is made from your copy's art: keep it to yourself.

On Windows, the first `tools\build.bat` makes the pack by itself ([docs/WINDOWS.md](WINDOWS.md)), all but the riders' outfits.
To add those, collect them while you play, in a PowerShell window in the repository's folder, and run the setup again:

```powershell
$env:RECOMP_TEX_DUMP = "$PWD\texdump"; build\launcher.exe
```

Show every outfit you want covered, close the game, and then:

```powershell
python tools\upscale_setup.py texdump
```

As long as `work\upscale` is still there, only the new pictures are upscaled.

The setup calls `tools/upscale_pack.py DUMP MOD [MODEL]`, which you can also run yourself. It reads most textures straight from the game's
archives (`.big`, `.viv`, `.xsh`, `.ffn`, and the streamed `.xsb` courses inside them) and computes each key as the renderer
does. The dump only has to hold the riders' outfits, which the game puts together while it runs; `-` means no dump.

```powershell
$env:REALESRGAN = "C:\tools\realesrgan"; $env:TEXCONV = "C:\tools\texconv.exe"
python tools\upscale_pack.py texdump mods\upscaled
```

It needs numpy (`python -m pip install numpy`), the C compiler that builds the game,
[Real-ESRGAN ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0) (the Windows zip with the models)
and [texconv](https://github.com/microsoft/DirectXTex/releases). Without `MODEL`, courses and riders go through the general
model, menus and drawings through the anime model. Everything becomes 4x, except:

- the skies, 8x: a side is only 256 pixels wide. The eight side pictures are joined to one panorama first, so their edges
  stay continuous. They go through the model once, are enlarged from 4x to 8x plainly (a second pass looks painted), get the
  original's colours back and a little grain. Courses and the menus' paper stay 4x and are mixed half and half with a
  plain enlargement, because the model draws hard cracks in the snow. Signs, buildings and wood get three quarters of the
  model: it makes those crisper (`tools/upscale_bolder.txt` lists them).
- light maps (many small smooth patches in one picture), pictures of 8 pixels or less, and results that do not look like the
  original when shrunk back (film grain, dust), and three pictures the model draws faults into: the game keeps its own.

In `mods/load-order.txt` put `upscaled` above mods that change single pictures, such as other button icons: a later line
wins, and the pack holds those pictures too.

## Nintendo Village

On the GameCube, Last Call is Nintendo Village: the same course with Nintendo pictures on its signs, screens and snow.
`tools/nintendo_village.py GAMECUBE_DISC MODS_DIR` makes that a mod for your Xbox game, from your own GameCube disc of
SSX On Tour:

```powershell
python tools\nintendo_village.py "C:\discs\SSX On Tour.rvz" mods
```

- The disc is an `.iso` (or `.gcm`) or Dolphin's `.rvz`; Dolphin converts other formats (right-click the game, Convert
  File). The script needs numpy (`python -m pip install numpy`), and for an `.rvz` also Python 3.14 or the package
  `zstandard`. It also reads your extracted Xbox game (`--game`, default `game/data`), which it leaves as it is.
- The pictures become 4x larger with Real-ESRGAN: the one that the Windows build fetched for the upscaled textures, or the
  folder in `REALESRGAN` (see above). Without it they stay as they are on the disc.
- Turn on **Nintendo Village** in the launcher's list, below `upscaled` if you have that. It has a `data/` folder, so
  it changes after a restart.
- Seven of the pictures it replaces also hang on other courses, and a texture mod knows a picture only by its pixels. The
  mod therefore holds a copy of `data/worlds/BAM.big` (182 MB) in which Last Call's own 72 copies differ by one pixel.
  The game streams that file, so replacing one member of it does nothing.
- **Verified** (2026-12-30): the American disc (`.rvz`) and a European one (`.iso` and `.rvz`) give the same pictures, and
  the signs show in the first 35 seconds of a free ride. `tests/nintendo_village_test.py` checks the readers and the BC7
  encoder on made-up data.

The mod holds pictures from your disc: keep it to yourself.

## SSX Blur sunset sky

`tools/blur_sky.py WII_DISC MODS_DIR` puts the sunset mountains of SSX Blur (Wii) behind Roadkill, B & E and Last Call, in
place of their day sky. It takes them from your own disc of SSX Blur:

```powershell
python tools\blur_sky.py "C:\discs\SSX Blur.rvz" mods
```

- The disc has to be Dolphin's `.rvz`. An `.iso` of a Wii disc is encrypted: convert it in Dolphin first (right-click the
  game, Convert File, RVZ). The script needs numpy, and Python 3.14 or the package `zstandard`.
- With Real-ESRGAN (as for Nintendo Village) the sky is made like the other upscaled skies, 8x. Without it, it is enlarged
  plainly, which is softer.
- It is a texture mod of 28 MB: turn on **SSX Blur sunset sky** in the launcher, below `upscaled`, or in the F1 menu while you
  play.
- Blur hangs its pictures lower than On Tour does, on a dome of another height. The script fits them, so the mountains keep
  their shape. Above them the sky is the colour of Blur's top picture at that height.
- **Verified** (2027-01-02): the European disc gives the same sky as the mod that was checked in Roadkill and Last Call. No
  other edition was tried. `tests/blur_sky_test.py` checks the reader and the fitting on made-up data.

The mod holds pictures from your disc: keep it to yourself.

## Shop preview on highlight

`tools/shop_preview_mod.py GAME_DIR MODS_DIR` makes `shop-preview` from your own `screens.viv`. On, highlighting a
shop menu entry (Barber Shop > Hair Style: Mohawk, Caesar, ...; Clothing Shop: Boots; Gear Shop: Tricks) shows that
entry's first item on the rider, as A does on entering it; nothing is bought or equipped, and B puts the old look
back. The shipped game already previews inside an item list (Facial Hair, a style's colours). Off, the game plays
as shipped. **Verified** (headless on save copies, mod on and off, 2026-10-27: Hair Style Down shows Caesar, Short
Shaved, Dyed, B restores the mohawk; Boots shows its first boots; money unchanged; leaving and coming back shows
the equipped look; `tests/shop_preview_mod_test.py`).
- The game opens `screens.viv|<member>` as a loose file before the archive, so a mod file at
  `data/fe/screens/screens.viv@data/fe/screens/ssx/fe/shops/<shop>.big` replaces that member. **Verified** (the
  kernel log's "asset mod shop-preview replaces ...", and the patched screen ran).
- The shop screens are EA APT: RefPack-compressed, Flash-like bytecode with a constant pool. The loader relocates
  each code stream in order, so a patch is made in place, the same size: here the input handler's dead debug branch
  (`extern.Debug` + CIRCLE) and its default call. A jump from the handler into another function's dead body never
  ran. **Observed** (headless, natives traced).
- In a menu the patch calls `FEShops.BrowseItem(0, GetEntries(child).link)` for an entry whose
  `GetNumEntries(child).type` is 1 (an item list); B always calls `FECac.CachePolicy(kClearCache)`, as the shipped
  game did only when leaving an item list. The tool checks each shop's bytes and leaves out one it does not know.
- The tool builds the mod beside the old one and swaps it in whole; a run that makes nothing (no shop matched,
  an unreadable archive) leaves no mod, so no screen made from other game files stays live. **Verified**
  (`tests/shop_preview_mod_test.py`, which fails on the tool before this).

## Graphics menu

`tools/graphics_menu_mod.py GAME_DIR MODS_DIR` makes `graphics-menu` from your own `screens.viv`. On, the game's
Options menu ends with GRAPHICS, a page with resolution, aspect ratio, fullscreen, HUD at the edges, anti-aliasing and
texture filter; its last row, EFFECTS, opens a page with CRT, Ink & Color and its three strengths. Left and Right step
a value and stop at its ends, A steps and wraps round. Off, the game plays as shipped. The portable folder
(`tools/portable/make_bundle.sh`) turns it on the first time it is made; after that your choice stays.
**Verified** (headless, 2026-12-10: every row stepped, all values back after a new start from the launcher, the five
shipped entries as before; `tests/graphics_menu_mod_test.py`, `tests/gfx_menu_test.c`).
- The mod holds three screens: Options with one more entry, and two copies of it for the pages. The tool knows the
  Options screen by its SHA-256 and refuses any other; as with the shop preview, a failed run leaves no mod.
- The pages hold no settings. They call three functions that the port adds to the menus' `Options` object
  (`src/gfx_menu.c`): `GfxState(page)` gives the rows' texts, `GfxStep(page, row, how)` changes one, `GfxSave()` writes
  `launcher.ini`. The rows and their limits are in `src/gfx_rows.c`; a value the graphics card does not support is
  skipped.
- The renderer takes a change between two frames, about 50 ms after the last step (`src/live_settings.h`). One it
  refuses goes back to the old value and is not saved.
- Started without the launcher (no `RECOMP_SETTINGS_INI`), changes last until the game ends; the log says so.
- `tools/apt.py` reads and edits the menu movies. The loader rewrites records in place, so nothing may be shared
  between two users; `Movie.check()` looks for that.
