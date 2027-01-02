# Bring-up: how SSX On Tour was made to run

What it took to get SSX On Tour (Xbox, NTSC-U) from a fresh lift to a playable game, for anyone porting another
build or another game. Each fact says how it is known: **Verified** (checked by a test or a run), **Observed**
(seen in a trace, a log or the disassembly) or **Unknown**.

## The disc

- Title ID `45410082`, "SSX™ On Tour", region NTSC-U, built 2005-09-02, XDK 5849 for every library. Entry point
  `0x001A2C40`. `.text` at `0x11000`, `0x2A0310` bytes, FNV-1a 64 hash `0xB8FA3A4C454898A5` (`src/main.c` and
  `scripts/linux-setup.sh` check it). Observed.
- A softmodded console's `default.xbe` has 4 header bytes patched; `default.xbe_orig` beside it is the original.
  Use the original. Observed.
- Another build (PAL, another region) has other addresses: everything below that names an address is this
  build's. Unknown whether the PAL disc differs in code; SSX 3's PAL and NTSC discs did.

## Starting point

- The project is a copy of SSX3-recomp (its runtime, Vulkan renderer, launcher, logging) with SSX 3's game code
  removed. `src/game_hooks.c` answers the renderer's game-state questions neutrally. Observed.
- The toolkit is xboxrecomp at 193e299 (v0.13.1) with `patches/xboxrecomp-local.patch`: SSX 3's toolkit changes
  plus this game's, and upstream v0.19.0's pipeline (`tools/`, `templates/`) with the runtime calls its lifter
  emits (MXCSR, EFLAGS, cpuid, port I/O). The runtime is otherwise still v0.13.1's. `scripts/setup.sh` checks it
  out next to this repo as `../xboxrecomp-ssxot`. Observed.
- XDK library fixes SSX 3 needed carry over by byte match with addresses masked (`tools/match_funcs.py`): CRT
  `exp` `0x00286B50` and `fmod` `0x00286C84`, DirectSound effects download `0x002E2AA1`, D3D gamma ramp
  `0x002C0886`, D3D PGRAPH interrupt `0x002C2730`. The D3D device pointer is at `0x002D1DE8`, the D3D section's
  most-read global. Observed. There is no XAPI media check in this build (no test of cert+0x1D8). Observed.

## Seeds (functions reached only through pointers)

- `scripts/seed_loop.sh`: regen, build, a headless run, then feed `[ICALL] Failed to resolve VA` targets and
  thread starts back into `analysis/icall_seeds.json`. Verified (the game runs with no unresolved calls).
- Some callbacks are set as immediates in code (XPP's driver tables, APT natives), so they only appear when the
  game reaches that code (the pad, the menus). `tools/imm_code_refs.py` lists them; keep only callback-shaped
  uses (`push imm`, `mov [mem], imm`) and drop constants (round numbers such as `0x000F4240`): a seed in the
  middle of an instruction splits a real function. Observed (a careless filter crashed boot).

## Problems found and their fixes (all in the toolkit patch unless noted)

| Symptom | Cause | Fix | How known |
|---|---|---|---|
| Crash 0.2 s in, every register `0xA1A1A1A1` | EA's heap setup probes the largest contiguous block, frees it, allocates it less 1.375 MB, fills it with `0xA1`; frees did nothing, so the fill went through a NULL pointer | `RECOMP_HEAP_RECLAIM=1` (default in `src/main.c`) | Verified |
| Pad never enumerates | XPP's OHCI HCCA was allocated at physical `0x00202000`, inside the image's range, and the USB model read `.text` as the table | `RECOMP_CONTIG_AVOID_IMAGE=1` (default): contiguous memory starts above the image | Verified |
| Hang after the legal screen in a D3D loop at `0x002BB570` | D3D 5849 reads its GPU progress marker from `PGRAPH_PATT_COLOR0` (0x400B10), written by NV044 `SET_MONOCHROME_COLOR0` (method 0x0310, subchannel 5), which the executor dropped | the executor emulates it for the subchannel whose object (from the title's RAMHT) is class 0x44 | Verified |
| Intro movie stuck on its first frame; "Saving Options" never ends | `NtSetTimerEx` was a stub: the game's 60 Hz clock (thread `0x00222E71`, counter `0x003EBFD4`) waits on a waitable timer and never ticked; the movie player and the save screen's 3 s minimum use it | `NtSetTimerEx` arms the timer; `NtCreateTimer` honours the timer type; POSIX periodic timers (`tests/win32_waitable_timer`) | Verified |
| Crash ~5 s into the first tour race | D3D's `EndVisibilityTest` asks for report pages below 16 MB (`GET_REPORT` offsets are 24 bits); the range was ignored, and the report writes landed on a game object | `MmAllocateContiguousMemoryEx` honours its range and 15-16 MB is kept for such requests (as upstream 13d9637) | Verified |
| Music is noise | voices played at 48 kHz whatever their pitch (upstream 148431d); DirectSound turns the APU setup engine off and on about every 10 ms, a microsecond window on the console that takes 5-10 ms here, and the frame thread emitted silence through it | resampler backport; an off window under 50 ms counts as running; upstream 7fe4d49 | Verified (recorded output; the player confirmed) |
| A short freeze at the first race start with a texture pack, music distorted | the pack's BC7 textures share the 32 MB per-frame upload buffer with the draws; a race start loading many filled it, and ~800 draws were dropped (`[VKR] upload buffer full`). Most of the freeze was first-time shader compiles (451 ms), which RADV keeps on disk | a full buffer submits what is recorded, waits, and starts again (`buf_room` in `vkr.c`) | Verified (`vkr_selftest`: four 16 MB textures and a draw in one frame) |
| Rider smeared and washed out with Ink on | the scene pass ran SSX 3's radial speed blur whenever it ran, also with motion blur off; it keeps only a tagged player 1 sharp, and the rider tags use SSX 3's rider programs | the speed blur runs only with motion blur on | Verified (headless race screenshots, Ink on, before and after) |
| Ink outlined the mohawk as a straight-edged hull, not the hair | the hair card is blended, writes depth and keeps alpha above 0; with MSAA the alpha-test ramp gave alpha-0 pixels half the samples, and at an angle the small mips spread faint alpha over the card, so the card's depth edge was outlined | an alpha-0 pixel the test rejects gets no coverage; with Ink lines on, blended depth-writing draws with "alpha above" a ref under 32 use 32 (`alpha_ref` in `vkr.c`) | Verified (headless race, MSAA 8x, 16x aniso, Ink on: old build hull, new build on the spikes) |
| Windows: the "problem with the disc" screen | the game probes names such as `speech.big\|data\...`; Windows forbids the bar in a name, and its `ERROR_INVALID_NAME` became `STATUS_UNSUCCESSFUL` instead of a missing file | `ERROR_INVALID_NAME` gives `STATUS_OBJECT_NAME_NOT_FOUND`, as on Linux (`kernel_file.c`) | Observed (played on two Windows PCs by the author of #42) |
| The game froze a few seconds after quitting a race (Pause > Quit > Yes), sometimes on the first quit, sometimes the fifth | the function at `0x0018BF30`, reached only through a pointer, was not lifted (`[ICALL] Failed to resolve VA 0x0018BF30`, also in the user's play logs) | seeded in `analysis/icall_seeds.json` (`tools.seed_from_log`), regenerated | Verified (headless Quick Play, six races each quit: no unresolved call, frames kept coming) |
| Text missing on the map's event cards and the Shortcuts page after a few events | probably the function at `0x0028B108`, which was not lifted (`[ICALL] Failed to resolve VA 0x0028B108`, 20 times 12 s before the first screenshot without text): the C library's `fmod` for x = 0. Without it `fmod(0, 1)` gives 1, and the menu's script engine turns the number 0 into "0.000000" | seeded, with the ten other missing entries of the same kind in the tables of `exp`, `sinh`, `cosh` and `tanh`; needs a full `scripts/regen.sh` | `fmod`, `exp` and `sinh` verified in a small test of the generated functions; two rides on Windows without the unresolved call, text not missing since |
| Text still missing on the map ("Map", "Select", "Back") after quitting a race, now and then, with no `[ICALL]` line | the font's texture was loaded at the address of one of the race's shadow maps (`0x823AEF00`); the renderer knew its offscreen targets by address only, so it drew the old shadow map, and each use kept that alive | an offscreen target is sampled only by a texture of its size in a 32-bit swizzled format (`vkr_offscreen_tex`) | Verified for the cause (memory of a run without the text: the font intact, the old target in use in that frame) and by `vkr_offscreen_test` |

Ink & Color (`RECOMP_INK`, the scene pass inherited from SSX 3) needs the frame's camera, fitted from the terrain's
vertex program. This game's terrain is `BF72911C`: drawn in every race frame, all its draws giving one camera; it
is the default for `RECOMP_SCENE_VSH`. `C4F7A68E` looks plausible but draws objects with their own model matrices: each draw
gives a different camera, and the ink lines came and went. Verified with `RECOMP_CAMFIT_TRACE=1` and
`tools/camfit_score.py` in a headless race (other programs agree too, but appear in fewer frames), and screenshots with Ink on.
The pass runs before the first 2D draw. In a monster trick that is not the HUD: the game draws a colour-corrected copy of
the screen, an untextured full-screen quad blended with ONE / CONSTANT_COLOR, and then the rider and board, so the rider
had no outline. `scene_overlay` skips those two. Seen in the drawing order of a monster trick on Windows.
In frames without a usable slope (high in the air, around a jump's photo) the fit gives no camera, and the lines went
away for 0.7 to 0.9 s in a recorded ride. The ink then uses the last camera of the ride, up to 300 frames old and without
motion blur: it only needs distances between pixels, which a turned camera doesn't change. Checked in a hidden race with
the camera left out now and then; not yet seen at a photo.

`RECOMP_SKIP_INTRO` (default on) skips the EA logo and intro movie through `RECOMP_EMPTY_FILES`, which serves
matching game files as empty (`tests/kernel_mods`). Verified.

## Frame rate in events

- The menus draw 60 frames a second and events 30, as on the console, with the logic at 60 in both. Cause: the main loop
  (`0x001BC310`, object at `0x003E29D0`) runs the logic in fixed steps of 1/60 s, all that are due (at most 12), and then
  draws once; while the byte at + `0x38` is set it waits for at least two steps before it draws. The race's update
  (`0x000DE4F0`) sets it on every step; leaving the race (`0x000DD930`) clears it. SSX 3 has the same byte, and SSX3-recomp
  clears it the same way (its `sub_000CC8F0`).
- `src/ssxot_overrides.c` clears it after the update, so events draw at 60 with the logic unchanged; `RECOMP_FPS30=1` keeps
  the original rate. The race's draw takes its time step from the steps since the last draw (race + `0x78`), so it needs no
  change. A computer that cannot draw 60 draws fewer frames, less evenly spaced; the game does not slow down.
- Verified by recording the rider on every step with a fixed random seed: without button presses the same ride at 30 and at
  60 is equal in every one of 2,665 steps, at 59.99 steps a second (`RECOMP_LOOP_TRACE=1` logs steps and draws per second).
  With the same button presses the first jump came one step apart, probably from when the game reads the controller. Split
  screen ran for half a minute. Not checked: a run to the finish, the start countdown, the results, replays, a whole Tour,
  motion blur in motion, and by ear whether the sound stays in step.

## Widescreen

- `D3DXMatrixPerspectiveFovLH` is `0x002D5733` (stores +1.0 at +0x2C; the RH variant `0x002D569F` stores -1.0).
  Its only caller is the race camera `sub_001E4930`; fovy at esp+8, aspect at esp+12, as in SSX 3's `0x0024EA13`.
  Never called in the title or menus. In a race, `sub_000DDEF0` builds two projections every frame into the same
  matrix (`0x81214E90` in one run), both 4:3: fovy 1.4192 zn 25 (call returning to `0x000DE04C`), then, after an
  indirect draw call, fovy 1.2565 zn 30 (`0x000DE0BE`). Both draw to the screen, so both are widened. Leaving the
  second at 4:3 stretches the whole world sideways (trees, slope, rider), so it draws the main scene. Leaving the
  first at 4:3 changes only a small patch of distant scenery, so it most likely draws the far backdrop. Observed:
  a trace override in a headless race, then paused frames with each projection in turn left at 4:3.
- `src/ssxot_overrides.c` widens a 4:3 aspect to the target's when `RECOMP_WIDESCREEN` is on and the game is in
  an event (`src/game_hooks.c`). Menus stay 4:3 with side bars. Verified in headless races at 16:9 and at 4:3
  (`RECOMP_WIDESCREEN=0` matches the previous build). The software renderer (`RECOMP_GPU=sw`) stays 4:3 in events too:
  its picture is 640x480 at any window shape. In split screen each half has a 2:3 camera, which is widened in the same
  way; left at 2:3, the picture was a third too wide at 16:9.
- Culling follows the widened camera by itself. Every world caller of the box test `sub_001D84F0` passes the race
  camera's matrix: aspect 1.778 at 16:9, 2.389 at 43:18, 3.556 at 32:9, 1.333 at 4:3 (`RECOMP_CULL_TRACE=1`, Quick
  Play > Hot Dam > 4 Jump). Consecutive frames at 16:9 and 43:18 show trees, towers and the mountain backdrop
  sliding over the left and right edges, none appearing inside. No stored "horizontal factor" like SSX 3's was
  found in this path: `sub_000DDEF0` passes a constant 1.0 to both `sub_001E4930` calls.
- The moon is a flat sprite (`sub_00172FF0`, glints `sub_00172980`; projected in `sub_0016BBD0`), so the HUD layout
  squeezed it and moved it by thirds of the screen, and the game hid it when its centre left the screen
  (`sub_001D8330`, called to `0x0016BD3B`). In widescreen its sprites now carry `SPRITE_TAG` in x, `be_draw` leaves
  tagged sprites where they are, and the point test has a margin. The flat layer is 720x560 units on the 640x480
  screen (`sub_001E4B30`), so on the Xbox the moon is nearer to the middle than its place in the sky, by a ninth
  sideways and a seventh up or down; widescreen takes that out, 4:3 is left as it was.
- Visible lists: `sub_000CF6A0`, `sub_000C6D50` and the functions after it append to fixed arrays in one block
  (capacities in `ssxot_overrides.c`, worked out from the offsets); only the list at +0x8F80 is checked by the
  game. Overflowing them crashed a test that kept every box. The wrappers drop what does not fit and say so once
  (`[LISTS]`); `RECOMP_CULL_TRACE=1` logs the peaks. Read in the code: a single object goes to one of two lists or to
  neither (`sub_000C6D50`, `sub_000C6EC0`, `sub_000C7010`); of a cell's chains `sub_000C72A0` adds what has
  (flags & 7) == 7, `sub_000C7320` everything, `sub_000C7380` what has flags 7 exactly, all minus what
  `sub_0001EED0` finds hidden. Near the end of a list an object can still be left out. Fullest in seven Windows
  sessions: 446 of 640, 312 of 512, 34 of 128 and 44 of 64.
- GPU visibility tests (`sub_001EC060` queues, `sub_001D48F0` reads) always answer 0 pixels with the Vulkan
  renderer, read in the code, so lamp halos that ask for one probably stay hidden. Not fixed, at any aspect.
- Game state, found by diffing `.data` snapshots labelled by screenshot (`tools/snap_data.py`) and then reading
  the code that writes the words. Observed in headless runs (front end, loading, briefing, countdown, racing,
  pause, quit dialog, quit to the map):
  - `0x0036E71C`: 1 while an event runs, from the briefing through the loading screen after it; 0 in the front
    end and on the loading screen before it. Set by `sub_000C8380`, cleared by `sub_000D7390` and
    `sub_000D4E70`, always together with `0x003859EC` and `0x00385A28`.
  - `0x003A4078`: depth of the in-race overlay stack (entries from `0x3A4034`, current value at `0x3A4074`);
    push `sub_000C9070`, replace top `sub_000C4470`, clear `sub_000C4490`. 1 under the briefing, pause and
    quit dialog (state 15), 0 while racing and in the front end.
  - Not yet seen: the results screen, The Tour's events, freeride, multiplayer, replays.
- Linux game window: the toolkit's SDL window opened at 640x480 and stayed there under gamescope (Steam's Game
  Mode), so a widescreen frame was letterboxed into a 4:3 window and `RECOMP_WIDESCREEN=auto` followed it to 4:3.
  It now opens borderless fullscreen with `RECOMP_FULLSCREEN=1` (the Linux launcher's default) and toggles on F11
  / Alt+Enter (toolkit patch, `fb_present_sdl.c`). Seen in Steam Deck logs (`[FBWIN] framebuffer window open
  (640x480)`, `window 640x480: frame aspect 1.333`); verified on a desktop: `[FBWIN] window 1920x1080`, frame 1.778.
- Widescreen HUD in Collection Agency (#20): the clock, drawn a glyph at a time across the centre line, joined the
  progress bar a word space to its left and the song notification drawn over its last digit. The row was one
  element as wide as the screen and stayed in the middle while a song was shown, then went to the left edge,
  clock included. Text across the centre line is now a centred element that joins only a piece holding it whole
  (`src/vk/vkr_hud.c`, `tests/hud_layout_test.c`). Seen with `RECOMP_HUD_TRACE=1`; headless runs need
  `RECOMP_WIDESCREEN=1`, since `auto` follows the 640x480 dummy window to 4:3.
- Widescreen HUD, a prompt and split screen: "MOVE & HOLD!" lost the ring of its stick to the left edge in 24 of 71
  frames, and in split screen "2ND" came within a pixel of player 2's boost meter and took both meters and the
  divider to the right. A small picture that touches a line of text across the centre now belongs to it, each player's
  elements are placed in their own half, and the 2D draws wait until something else is drawn or the frame ends, so that
  their pieces are known; a draw used to take the place of last frame's element. Text drawn after a panel goes with the panel, not with the line of text it
  starts beside. The tint of each half keeps its outer edge. (Boxes in
  `tests/hud_layout_test.c` from `RECOMP_HUD_TRACE=2` runs.)
- Widescreen HUD, the progress bar: it is two pieces, what is done and what is left. From about 87% on what is left is
  as small as a letter, a word space from the clock, so it counted as text of the clock and went to the middle with the
  marker's rays and the goal's text (seen at the end of a 300 m rail mission). A piece end to end with a longer one of
  the same height is now part of that bar, and text right under the bar goes with it: a short goal such as "Find 15"
  stood by the clock for the first 60%.
- The boost blur and the glow sample the surface the frame is drawn into, before the HUD is drawn. Guest memory only
  gets finished frames, so they had an earlier frame with its HUD: score, place and boost meter were smeared while
  boosting. A draw that samples that surface now gets the picture so far (`vkr_screen_tex`); `RECOMP_SCREEN_TEX=0` gives the
  old behaviour.
- Everything but the rider and the HUD went black during a monster trick. The game darkens the scene then with a colour
  correction: it samples the screen and looks its red, green and blue up in tables, with the texture modes DEPENDENT_AR
  and DEPENDENT_GB, which the fragment shader didn't have and read as black. The postcard uses one of them too. The
  picture of the screen has the target's size for such a draw, so the scene stays sharp.

## Tools that found these

- gdb on the running game: guest memory is at `0x100000000000 + VA`; thread samples
  (`thread apply all bt`); hardware watchpoints on a guest word (`watch *(unsigned int*)0x1000…`) with
  `handle SIGSEGV nostop noprint pass` (the runtime uses SIGSEGV for MMIO).
- `RECOMP_PEEK=0x…` + `RECOMP_PEEK_EVERY_MS=…` at `RECOMP_LOG_LEVEL=trace` to watch a variable.
- rizin reads XBEs: `rizin -2 -qc 'pD 0x80 @ 0x…' game/default.xbe`.
- `RECOMP_PAD_SCRIPT` (button presses at times) and `RECOMP_SNAP_TRIGGER` (screenshots) for headless runs.
- Audio: `SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=out.raw` records what is played; `RECOMP_APU_VOICE_TRACE=<file>`
  (`_V=<voice>` for one voice every frame) shows voice formats and play positions.
- `RECOMP_CAMFIT_TRACE=1` + `tools/camfit_score.py`: which vertex program draws the world, for the scene pass.
- `RECOMP_FS_TRACE=1` (EA archive opens), `RECOMP_SAVE_TRACE=1` (save natives and the storage thread's results).
