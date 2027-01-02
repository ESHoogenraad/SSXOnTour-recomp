/* High frame rates (docs/HIGH-FPS.md): when each image is shown, from when
 * the game flips its frames. Plain arithmetic on milliseconds: no clock and
 * no renderer in here (tests/hf_time_test.c). */
#ifndef HF_TIME_H
#define HF_TIME_H

#define HF_TICK_MS (1000.0 / 60.0)      /* the game's step */

enum { HF_TIMES_MAX = 10 };             /* 240 a second over two ticks: 8, one more when the grid drifts */

/* Set to all zeroes to begin with. */
typedef struct {
    double tick;        /* the newest frame's tick */
    int dist;           /* ticks from the frame before to it; 0: none before it */
    int delay;          /* ticks from a frame to the time it is shown: 1 or 2 */
    int late, calm;     /* frames over a tick apart lately, and those since that were not */
    double steps;       /* the game's own count at that frame; 0 unknown */
    int counted;        /* dist is from the game's count */
    int behind;         /* frames in a row that came later than the game's count says */
    int slip;           /* frames for which another such row is one too many */
    int doubt;          /* frames the game's count is still left alone for */
    double last;        /* the last image's time; 0 none */
    double grid;        /* a point of the session's own grid; 0 none */
} HfClock;

/* The images for one game frame: n between it and the frame before, at t of
 * the way (0..1), shown at at[]; then, with on_frame, the frame itself at
 * frame_at. Neither when the time is taken already (the delay went back to one tick). */
typedef struct {
    int n, on_frame;
    float t[HF_TIMES_MAX];
    double at[HF_TIMES_MAX], frame_at;
} HfPlan;

/* A game frame was flipped at now. steps: how many steps the game had made
 * when it drew it, counted from anywhere; 0 when that is not known. */
void hf_clock_frame(HfClock *c, double now, double steps);

/* Its images: target a second, or per_tick each tick when target is 0. A
 * display that refreshes every disp_ms (0 unknown), once at disp_at, gives
 * the times when that is the target rate. */
void hf_clock_plan(HfClock *c, int target, int per_tick, double disp_ms, double disp_at, HfPlan *p);

/* What the PC keeps up with. Set to all zeroes to begin with. */
typedef struct {
    int cut;            /* steps below the rate asked for */
    double late;        /* the part of the images that came too late, lately */
    double n, ms;       /* the game's frames lately and the time they took, ... */
    double cost, lost;  /* ... what of it went to their images, and what the game lost by that */
    double step;        /* the step of those frames */
    double at, since;   /* the last frame, and the last change of cut */
    double settle;      /* ms after that change for what was on its way already */
    double hold[4];     /* for each cut: ms it is left alone for since it was not enough; 0 it was */
} HfLoad;

/* The rate to plan a game frame at now with, for `target` images a second:
 * that, or less (120 at least) when images came too late (late of the images
 * done since the frame before) or when they cost the game its own frames
 * (cost: the ms the renderer spent on images, or waited for the graphics card,
 * since the frame before; step: ms between two frames of a game that is not
 * held back); 0 = none between the game's frames. */
int hf_load_rate(HfLoad *l, int target, double now, int images, int late, double cost, double step);

/* The part of its frames the game loses to the images, lately (0..1). */
double hf_load_loss(const HfLoad *l, double step);

#endif
