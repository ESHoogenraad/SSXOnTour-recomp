# Frame rates above 60 (Windows)

SSX On Tour runs at a fixed 60 steps a second: its physics, animation and timers all advance by them.
Running it faster would make the game itself faster, so that is not what this does. The game keeps its 60 steps and
the renderer draws more images between two of its frames, each with every object part of the way from its last position to
its next. The game's speed, timers and records are unchanged.

Launcher: "Frame rate" (it also has the console's 30 in events). Without the launcher: `RECOMP_FPS=<n>`, with `n` from
90 to 240, or `0` for as many images as the PC can draw, up to 240. Anything below 90 is 60, which is the default: then
no images are added, though a few other things did change ("What changes at 60 too"). With vsync on, the monitor's own
rate is the most that makes sense: a higher one shows no more images and still costs the game some of its frames. The
launcher never asks for more than the fastest monitor shows, unless `RECOMP_VSYNC=0` is set.

It needs the Vulkan renderer, a resolution above 480p in 4:3, and one graphics chip for both the game and its window; the
log says so when it cannot work (`[HFPS]`).

## What it costs

- One game frame of extra delay (17 ms, or 33 ms when the game draws fewer than 60) plus `RECOMP_HF_LEAD`: an image
  between two frames can only be drawn once the second one exists.
- GPU time: every image is a full render at the chosen resolution and MSAA.
- Processor time, for matching the draws and sending them again.
- On a PC that is too slow for the chosen rate, images come too late to be shown, or the game loses its own frames to
  them. When that is too much (over a second or two 30% of the images, or 15% of the game's frames), the rate goes down
  to the next multiple of 60 (from 240: 180, 120), and in the end to the game's own frames only, as without this setting.
  Each step down costs a second or two of slower play. A higher rate is tried again after 10 seconds, and after up to 160
  when that keeps failing (`hf_load_rate` in `hf_time.c`; `RECOMP_FPS_STATS=1` logs each change).
- Video memory for the shared images: about 400 MB at 3440x1440.
- Memory for the frames that are kept for their images: about 200 MB.
- Ink & Color and motion blur are off above 60. The images between would not have them, which flickers.

## What stays at the game's own rate

2D draws (HUD, menus, text), draws with no counterpart in the previous frame, and everything on a camera cut. The moon is
a 2D draw too, but in widescreen it moves with the world behind it; at 4:3 it does not.

## How it works

1. `vkr_backend.c` records each game frame's draws, and `hf_pair.c` pairs them with the previous frame's: the same
   mesh, and among copies of it the one that stood closest. Fixed things are compared by their place in the world,
   things that move with the camera by their place seen from it; both places come from a draw's first vertex and the
   frame's camera (`hf_places`; in split screen each half has its own). In a frame without a camera the transform in
   the vertex attributes or the program's constants decides. Two equal parts of one rider can stand as far apart as
   they move in a step; the draw order and the parts around them tell those apart (`hf_uncross`). The snow around a
   rider is one mesh that the game rebuilds as they go: points of it that went to another place are not blended
   (`hf_mesh_jumps`). `tests/hf_pair_test.c` tests all this.
2. The frame's Vulkan commands are recorded once and replayed for each image (`vkr_hf_capture`, `vkr_hf_replay`). The
   vertex shader blends the vertices and constants of both frames at the image's time. The moon has no vertex shader
   left to run: its four corners are moved in the vertex buffer. Draws to helper images (shadow maps, the boost's glow
   and blur) are not run again. When a frame draws to such an image again after showing it, the first picture is set
   aside for the images between (`off_renew` in `vkr.c`). `src/vk/vkr_replay_test.c` tests all of this, with no display
   needed.
3. The images go to the window's D3D11 device as shared textures, without a copy through the CPU.
4. `hf_time.c` gives each frame an even 60 Hz time from the game's flips and places the images on the display's own
   refreshes, which `RECOMP_VBLANK_SYNC=measure` measures without changing the game's vertical blank.
   `tests/hf_time_test.c` tests that part.

The game may draw every step (60 frames a second), every second one (30, the console's rate in events:
`RECOMP_FPS30=1`), or, on a PC that is too slow for all of them, a mix. Each image shows the game as it was a fixed time
ago, so the motion is even at any of these. That time is one step at a steady 60. It becomes two when frames come late
more than once in a few seconds, and goes back after four seconds at 60; each change is one step in which the picture
stands still or jumps.

In a mix the renderer has to know how many steps lie between two frames. The game's code tells it, from its own thread
(`src/ssxot_overrides.c`): `ssxot_HfStep()` once per logic step of an event and `ssxot_HfPresent()` once per frame,
before the game draws it. Without these calls it guesses from the time, which is right at 60 and 30 but leaves about 3 in
10 images uneven at 45. A frame that is late once (the renderer made a pipeline, a slow disc read) does not end the use of
the count; a game that keeps running slower than its steps does.

Apart from those calls it uses no addresses in the game, except the terrain shader that `vkr_backend.c` already
recognised for the camera.

## What changes at 60 too

On Windows the window has a newer kind of swap chain (flip model), whatever the rate (`RECOMP_PRESENT_FLIP=0` goes back to
the old one), and the two threads that answer the game in the graphics chip's place have a high priority. On every system
DXT textures are decoded a block at a time, which is faster and gives the same pixels (`RECOMP_DXT_BLOCK_DECODE=0`: as
before), and the 60 Hz vertical blank has a file of its own (`vblank_grid.c`), with the same times as before.

Some short pauses are gone, on every system. Textures and helper images that are no longer needed are used again or freed
a few at a time, instead of all at once every two seconds. The general pipelines, which draw while an optimised one is
still being made, are made at the start on three threads. On Windows what the driver compiled is kept in
`ssxot-pipelines.bin` next to the saves (`RECOMP_PIPELINE_CACHE=<file>`, or `0` for none); it can be deleted at any time.

## Settings

| Setting | |
| --- | --- |
| `RECOMP_FPS` | 90 to 240, or 0 = as many as the PC can draw, up to 240 |
| `RECOMP_HF_LEAD` | milliseconds between an image's time and showing it (8). Raise it if images arrive late |
| `RECOMP_FPS_STATS=1` | once a second: `[FPS]` game frames and presented images, `[HFPS]` how the frames came, `[HFTIME]` where the time goes |
| `RECOMP_HF_GUARD=0` | keep the rate on a PC that is too slow for it (for tests: the game then draws far fewer frames) |
| `RECOMP_HF_REUSE=0` | draw every image from scratch instead of replaying commands |
| `RECOMP_HF_PAIRLOG=1` | how many draws found their counterpart |
| `RECOMP_HF_CHECK=1` | compare the images with the game's frames; `RECOMP_HF_DUMP=<frame>,...` writes them as `.ppm` |

## Origin

The method and most of the code are from [SSX3-recomp](https://github.com/koenhendriks/SSX3-recomp). Changed here: the
60 Hz clock comes from the flips instead of a hook on SSX 3's frame timer, and the parts tied to SSX 3's addresses are
left out. New here: frame rates below 60, and matching copies of a mesh by shader constants as well. The second idea came
from [AmarilloNL's ssx3-recomp](https://github.com/AmarilloNL/ssx3-recomp), whose own version draws one image between
frames. The toolkit's measuring of the display (`dxgi_vblank`, `present_cadence`) is from
[xenophobentx/xboxrecomp](https://github.com/xenophobentx/xboxrecomp) (MIT), by way of SSX3-recomp.
