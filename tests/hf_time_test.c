/* src/vk/hf_time.c: the times of the images between the game's frames, with
 * the game drawing 60 or 30 frames a second and changing from one to the
 * other (docs/HIGH-FPS.md),
 * and with a PC that manages something in between. */
#include "../src/vk/hf_time.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

enum { MAXS = 60000 };
/* what is shown: when, and which moment of the game (in ticks) */
static double s_at[MAXS], s_game[MAXS];
static int s_n;
static HfClock s_c;
static double s_now, s_frame, s_jit;
static double s_late;           /* the most a frame came after its first image's time */

static void start(double jitter)
{
    memset(&s_c, 0, sizeof s_c);
    s_n = 0; s_now = 1000.0; s_frame = 0.0; s_jit = jitter; s_late = -1e9;
    srand(1);
}

/* n frames, each `ticks` after the one before */
static void run(int n, int ticks, int target, int per_tick, double disp_ms)
{
    while (n--) {
        HfPlan p;
        double prev = s_frame, flip;
        int k;
        s_now += ticks * HF_TICK_MS;
        s_frame += ticks;
        flip = s_now + s_jit * rand() / RAND_MAX;
        hf_clock_frame(&s_c, flip, 0.0);
        hf_clock_plan(&s_c, target, per_tick, disp_ms, 3.3, &p);
        CHECK(p.n <= HF_TIMES_MAX);
        for (k = 0; k < p.n + p.on_frame && s_n < MAXS; k++) {
            int own = k == p.n;
            s_at[s_n] = own ? p.frame_at : p.at[k];
            s_game[s_n] = own ? s_frame : prev + (s_frame - prev) * p.t[k];
            if (!own) CHECK(p.t[k] > 0.0f && p.t[k] <= 1.02f);
            if (!k && flip - s_at[s_n] > s_late) s_late = flip - s_at[s_n];
            s_n++;
        }
    }
}

/* From image a on: one every P ms, the game moving on evenly with them. */
static void even(int a, double P, double tol_ms, double tol_game, const char *what, int line)
{
    int i, bad = 0;
    double g0 = 1e9, g1 = -1e9, m0 = 1e9, m1 = -1e9;
    for (i = a + 1; i < s_n; i++) {
        double g = s_at[i] - s_at[i - 1], m = s_game[i] - s_game[i - 1];
        if (g < g0) g0 = g;
        if (g > g1) g1 = g;
        if (m < m0) m0 = m;
        if (m > m1) m1 = m;
        if (fabs(g - P) > tol_ms || fabs(m - P / HF_TICK_MS) > tol_game) bad++;
    }
    printf("%-34s %6d images, %5.2f..%5.2f ms apart (%.2f), game %.3f..%.3f ticks (%.3f)\n", what, s_n - a,
           g0, g1, P, m0, m1, P / HF_TICK_MS);
    if (bad || s_n - a < 100) { fprintf(stderr, "FAIL line %d: %s: %d uneven\n", line, what, bad); fails++; }
}
#define EVEN(a, P, tm, tg, what) even(a, P, tm, tg, what, __LINE__)

/* n frames of a PC that needs about ms for each: the game makes the steps
 * that are due (60 a second), draws the last and flips it when it is done. */
static double noise(void) { return ((double)rand() + rand() + rand()) / RAND_MAX - 1.5; }

static double s_hitch;          /* the next frame comes this much later than its steps */

static void slow(int n, double ms, int target, int counted)
{
    while (n--) {
        double due = floor(s_now / HF_TICK_MS), prev = s_frame;
        HfPlan p;
        int k;
        if (due <= s_frame) {                                   /* nothing to do yet */
            due = s_frame + 1.0;
            s_now = due * HF_TICK_MS;
        }
        s_frame = due;
        s_now += ms + 4.0 * noise() + s_hitch;
        s_hitch = 0.0;
        hf_clock_frame(&s_c, s_now, counted ? s_frame : 0.0);
        hf_clock_plan(&s_c, target, 0, 0.0, 0.0, &p);
        CHECK(p.n <= HF_TIMES_MAX);
        for (k = 0; k < p.n + p.on_frame && s_n < MAXS; k++) {
            int own = k == p.n;
            s_at[s_n] = own ? p.frame_at : p.at[k];
            s_game[s_n++] = own ? s_frame : prev + (s_frame - prev) * p.t[k];
        }
    }
}

/* At most `part` of the images from a on more than half a step of theirs off. */
static void even_mostly(int a, double P, double part, const char *what, int line)
{
    int i, bad = 0, gaps = 0;
    for (i = a + 1; i < s_n; i++) {
        gaps += s_at[i] - s_at[i - 1] > 1.5 * P;
        bad += fabs((s_game[i] - s_game[i - 1]) * HF_TICK_MS - P) > 0.5 * P || s_at[i] - s_at[i - 1] > 1.5 * P;
    }
    printf("%-34s %6d images, %.2f%% uneven, %.2f%% missing\n", what, s_n - a, 100.0 * bad / (s_n - a),
           100.0 * gaps / (s_n - a));
    if (bad > part * (s_n - a) || s_n - a < 100) { fprintf(stderr, "FAIL line %d: %s\n", line, what); fails++; }
}

/* No image before the one before it, over the whole run. */
static void ordered(void)
{
    int i;
    for (i = 1; i < s_n; i++) {
        CHECK(s_at[i] > s_at[i - 1] + 1.0);
        CHECK(s_game[i] > s_game[i - 1]);
    }
}

/* A PC in an event. The renderer's thread needs cpu ms for a frame of the
 * game, first ms more for one that has images and img ms for each of them; the
 * graphics card needs gpu ms for every image, and up to six are on their way,
 * then the thread waits. With uneven the frames of the game are not all alike:
 * easier and harder parts of the course, from frame to frame 20% up or down,
 * and one in 30 takes hitch ms longer (without it one in 120 does). every: the
 * steps between two frames of the game, 2 for events at 30. */
typedef struct { double cpu, first, img, gpu, hitch; int uneven, target, every; } Pc;

/* What part of the time the full rate was planned, and the game frames and
 * images a second, all in the second half; and how often the rate changed. */
static double load(double secs, const Pc *pc, double *fps, double *ips, int *changes)
{
    HfLoad l;
    double now = 1000.0, card = 0.0, t0 = now, steps = 0.0, full = 0.0, part = 0.0, cost = 0.0, over[64];
    int f = 0, m = 0, rate = pc->target, i = 0, flying = 0;
    unsigned dice = 1;
    memset(&l, 0, sizeof l);
    *changes = 0;
    while (now - t0 < secs * 1000.0) {
        double due = floor(now / HF_TICK_MS), d, from, hard = 1.0;
        int n, k, done = 0, late = 0, cut = l.cut;
        if (due < steps + pc->every) { due = steps + pc->every; now = due * HF_TICK_MS; }
        d = steps > 0.0 ? due - steps : 1.0;
        if (d > 5.0) d = 5.0;                                   /* HF_TIMES_MAX */
        steps = due;
        i++;
        if (pc->uneven) {
            dice = dice * 1664525u + 1013904223u;
            hard = 1.0 + 0.12 * sin((now - t0) / 3700.0);
            now += pc->cpu * hard * (0.8 + 0.4 * (dice >> 16) / 65536.0);
            dice = dice * 1664525u + 1013904223u;
            if ((dice >> 16) % 30 == 0) now += pc->hitch;
        } else
            now += pc->cpu + (i % 120 == 0 ? pc->hitch : 0.0);
        for (k = 0; k < flying; k += 2)                         /* what was finished since, and when */
            if (over[k] <= now) {
                done++;
                late += over[k] > over[k + 1] + HF_TICK_MS;
                over[k] = over[flying - 2]; over[k + 1] = over[flying - 1];
                flying -= 2; k -= 2;
            }
        rate = hf_load_rate(&l, pc->target, now, done, late, cost, pc->every * HF_TICK_MS);
        *changes += l.cut != cut;
        part += rate ? d * rate / 60.0 : 1.0;                   /* its images, the frame with them */
        n = (int)(part + 0.01);
        part -= n;
        from = now;
        if (n > 1) now += pc->first;
        for (k = 0; k < n; k++) {
            double gpu = pc->gpu * hard;
            if (k) now += pc->img;
            if (card - now > 6.0 * gpu) now = card - 6.0 * gpu;
            card = (card > now ? card : now) + gpu;
            if (flying < 64) {
                over[flying] = card;
                over[flying + 1] = now + (d > 1.0 ? 2.0 : 1.0) * HF_TICK_MS - (n - 1 - k) * d * HF_TICK_MS / n;
                flying += 2;
            }
        }
        cost = now - from;
        if (now - t0 > secs * 500.0) { f++; m += n; full += rate == pc->target; }
    }
    *fps = f / (secs * 0.5);
    *ips = m / (secs * 0.5);
    return full / f;
}

int main(void)
{
    static const struct { int target; double hz; } r[] = {
        { 100, 99.98 }, { 120, 119.88 }, { 120, 0 }, { 144, 143.97 }, { 144, 0 },
        { 165, 164.9 }, { 175, 174.96 }, { 240, 239.76 }, { 240, 0 } };
    unsigned i;
    int ticks, a;
    char what[64];

    for (ticks = 1; ticks <= 2; ticks++)
        for (i = 0; i < sizeof r / sizeof r[0]; i++) {
            double P = r[i].hz ? 1000.0 / r[i].hz : 1000.0 / r[i].target;
            snprintf(what, sizeof what, "%d from %d, display %g Hz", r[i].target, 60 / ticks, r[i].hz);
            start(1.5);
            run(10, ticks, r[i].target, 0, r[i].hz ? P : 0.0);
            a = s_n;
            run(3000 / ticks, ticks, r[i].target, 0, r[i].hz ? P : 0.0);
            EVEN(a, P, 0.5, 0.08, what);
            ordered();
            CHECK(s_c.delay == ticks);
            CHECK(s_late < 1.5);                /* RECOMP_HF_LEAD - this is left for rendering */
        }
    start(1.5);
    run(10, 2, 0, 3, 0.0);
    a = s_n;
    run(1000, 2, 0, 3, 0.0);
    EVEN(a, HF_TICK_MS / 3, 0.5, 0.08, "unlimited (3 a tick) from 30");

    /* An event starts and ends: 60, 30, 60. Even again soon -- back at 60
     * the delay stays for some seconds -- never out of order, and no pause
     * longer than two frames. */
    for (i = 0; i < sizeof r / sizeof r[0]; i++) {
        double P = r[i].hz ? 1000.0 / r[i].hz : 1000.0 / r[i].target, disp = r[i].hz ? P : 0.0, most = 0.0;
        int k, first;
        start(1.5);
        run(100, 1, r[i].target, 0, disp);
        first = s_n;
        run(4, 2, r[i].target, 0, disp);
        a = s_n;
        run(200, 2, r[i].target, 0, disp);
        CHECK(s_c.delay == 2);
        run(230, 1, r[i].target, 0, disp);
        CHECK(s_c.delay == 2);
        snprintf(what, sizeof what, "%d, %g Hz: after 60 to 30 to 60", r[i].target, r[i].hz);
        EVEN(a, P, 0.5, 0.08, what);
        run(20, 1, r[i].target, 0, disp);
        CHECK(s_c.delay == 1);
        a = s_n;
        run(200, 1, r[i].target, 0, disp);
        snprintf(what, sizeof what, "%d, %g Hz: a while later", r[i].target, r[i].hz);
        EVEN(a, P, 0.5, 0.08, what);
        ordered();
        for (k = first; k < s_n; k++)
            if (s_at[k] - s_at[k - 1] > most) most = s_at[k] - s_at[k - 1];
        CHECK(most < 2 * HF_TICK_MS + 1.0);
    }

    /* One late frame at 60 is not a rate; every second one is. */
    start(0.0);
    run(20, 1, 120, 0, 0.0);
    run(1, 2, 120, 0, 0.0);
    CHECK(s_c.delay == 1);
    run(300, 1, 120, 0, 0.0);
    run(1, 2, 120, 0, 0.0);
    CHECK(s_c.delay == 1);
    run(1, 1, 120, 0, 0.0);
    run(1, 2, 120, 0, 0.0);
    CHECK(s_c.delay == 2);
    ordered();

    /* A PC that is too slow for every step: the game catches up and draws
     * the newest one. With the game's count every image is even, between 30
     * and 60 frames a second as at them. */
    for (i = 0; i < 5; i++) {
        static const double ms[] = { 14.0, 18.0, 22.0, 25.0, 28.0 };
        static const int targets[] = { 120, 144, 240 };
        int k;
        for (k = 0; k < 3; k++) {
            int n;
            start(0.0);
            slow(400, ms[i], targets[k], 1);
            a = s_n;
            n = (int)s_frame;
            slow(3000, ms[i], targets[k], 1);
            snprintf(what, sizeof what, "%d from %.0f, counted", targets[k],
                     3000 / ((s_frame - n) / 60.0));
            even_mostly(a, 1000.0 / targets[k], 0.005, what, __LINE__);
            ordered();
        }
    }
    /* Without it no image is missing, but some are a step off. */
    start(0.0);
    slow(400, 22.0, 144, 0);
    a = s_n;
    slow(3000, 22.0, 144, 0);
    even_mostly(a, 1000.0 / 144, 0.35, "144 from 45, not counted", __LINE__);
    for (i = (unsigned)a + 1; i < (unsigned)s_n; i++) CHECK(s_at[i] - s_at[i - 1] < 1.5 * 1000.0 / 144);

    /* A count that runs away from the time (a game that slows down) is given
     * up, and the images keep coming. */
    start(0.0);
    a = 0;
    for (i = 0; i < 2000; i++) {
        HfPlan p;
        s_now += 22.0;
        hf_clock_frame(&s_c, s_now, (double)(i + 1));
        hf_clock_plan(&s_c, 120, 0, 0.0, 0.0, &p);
        a += s_c.doubt > 0;
        CHECK(fabs(s_c.tick - s_now) < 5.0 * HF_TICK_MS);
        CHECK(p.n <= HF_TIMES_MAX);
    }
    CHECK(a > 1800);

    /* One frame that comes late (the renderer made a pipeline) is not that:
     * the count goes on, also over the steps the game then catches up on. */
    start(0.0);
    slow(400, 18.0, 120, 1);
    for (i = 0; i < 20; i++) {
        s_hitch = 30.0;
        slow(100, 18.0, 120, 1);
        CHECK(!s_c.doubt && s_c.counted);
    }
    ordered();

    /* After a load the clock starts over, at once. */
    s_now += 5000.0;
    run(1, 1, 120, 0, 0.0);
    CHECK(fabs(s_c.tick - s_now) < 0.01 && s_c.dist == 0);

    /* The game's own frames go first on a PC that cannot draw every image,
     * because of its graphics card or its processor. One that can is left
     * alone, also with a hitch now and then, when the game is slow by itself,
     * or when the images take a little from it now and then (the last six: a
     * laptop that keeps 55 of its 60 frames at 120). A rate that fails is not
     * tried again and again. */
    {
        static const struct { Pc pc; double full, fps, ips; } c[] = {
            { { 10, 0, 0, 7.5, 0, 0, 120, 1 }, 1.0, 59.5, 119 }, { { 10, 0, 0, 5.5, 100, 0, 120, 1 }, 1.0, 57, 115 },
            { { 10, 0, 0, 4, 0, 0, 240, 1 }, 1.0, 59.5, 239 },   { { 10, 0, 0, 13, 0, 0, 120, 1 }, 0.0, 58, 58 },
            { { 10, 0, 0, 6, 0, 0, 240, 1 }, 0.0, 59, 119 },     { { 20, 0, 0, 13, 0, 0, 120, 1 }, 0.0, 48, 48 },
            { { 10, 0, 0, 20, 0, 0, 120, 1 }, 0.0, 48, 48 },     { { 10, 0, 0, 6.5, 0, 0, 144, 1 }, 1.0, 59.5, 143 },
            { { 13, 0, 0.7, 7.5, 0, 0, 240, 1 }, 0.0, 58.5, 119 }, { { 10, 0, 0.2, 4.4, 0, 0, 240, 1 }, 0.0, 59, 179 },
            { { 14, 0, 2, 2, 0, 0, 240, 1 }, 0.0, 53, 119 },     { { 10, 0, 3, 2, 0, 0, 240, 1 }, 0.0, 59, 179 },
            { { 15.5, 0, 4, 2, 0, 0, 120, 1 }, 0.0, 59, 59 },    { { 18, 0, 0.8, 1, 0, 0, 120, 1 }, 1.0, 52, 119 },
            { { 10, 0, 0.7, 3, 0, 0, 240, 2 }, 1.0, 29.9, 239 }, { { 10, 0, 0.7, 7.5, 0, 0, 120, 2 }, 1.0, 29.9, 119 },
            { { 15, 1.6, 0.7, 6.5, 14, 1, 120, 1 }, 1.0, 54, 119 }, { { 15, 1.6, 0.7, 6.5, 14, 1, 144, 1 }, 0.0, 54, 119 },
            { { 15, 1.6, 0.7, 6.5, 14, 1, 240, 1 }, 0.0, 54, 119 }, { { 15, 1.6, 0.7, 16, 14, 1, 120, 1 }, 0.0, 56, 56 },
            { { 6, 0.4, 0.2, 1, 40, 1, 240, 1 }, 1.0, 57, 239 },    { { 13, 1.3, 0.7, 3, 14, 1, 240, 2 }, 1.0, 29.9, 239 } };
        for (i = 0; i < sizeof c / sizeof c[0]; i++) {
            const Pc *pc = &c[i].pc;
            int changes;
            double fps, ips, full = load(300.0, pc, &fps, &ips, &changes);
            printf("%d, processor %4.1f ms a frame%s, %.1f and %.1f an image, card %4.1f: %4.1f game frames, %5.1f images, "
                   "%3.0f%% at the full rate, %d changes\n", pc->target, pc->cpu, pc->uneven ? " (uneven)" : "",
                   pc->first, pc->img, pc->gpu, fps, ips, 100.0 * full, changes);
            CHECK(full >= c[i].full);
            CHECK(fps >= c[i].fps);
            CHECK(ips >= c[i].ips);
            CHECK(changes <= 14 && (c[i].full < 1.0 || !changes));
        }
    }

    if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
    printf("hf_time_test: ok\n");
    return 0;
}
