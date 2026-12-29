/* High frame rates (docs/HIGH-FPS.md): the images' times. See hf_time.h. */
#include "hf_time.h"

#include <math.h>

/* A tick longer than one before frames are shown a tick later (2: one late
 * frame is not a rate), and as many frames in time as take it back: every
 * change is a tick in which the picture stands still or jumps. */
enum { LATES = 2, CALM = 240, DOUBT = 600, BEHIND = 8, SLIP = 60 };

/* The 60 Hz tick a game frame belongs to, from when it was flipped: ticks
 * 1/60 s apart that follow the flips slowly, so a frame that took a little
 * longer does not move the images around it. After a longer pause (a load)
 * it starts over.
 *
 * A PC that cannot draw every step draws the newest one when it is done:
 * frames come one and two steps apart in turn. How many steps lie between
 * two of them cannot be told for certain from when they were flipped (at 45
 * a second every fourth image or so is then a step off), so the game's own
 * count is used when there is one -- unless it runs away from the time: a
 * game that slows down instead, or frames and counts that do not pair up.
 *
 * Each image shows the game as it was a fixed time ago, however far apart
 * the frames are. That time has to cover the longest usual distance, as the
 * next frame must be there: one tick at a steady 60, two otherwise. */
void hf_clock_frame(HfClock *c, double now, double steps)
{
    const double T = HF_TICK_MS;
    double n = floor((now - c->tick) / T + 0.5), own = steps > 0.0 && c->steps > 0.0 ? steps - c->steps : 0.0;
    int slip = 0;
    if (n < 1.0) n = 1.0;
    if (c->slip) c->slip--;
    if (!c->delay) c->delay = 1;
    c->steps = steps;
    c->counted = 0;
    if (c->tick <= 0.0 || n > 6.0) {
        c->tick = now;
        c->dist = c->behind = 0;
        return;
    }
    if (c->doubt)
        c->doubt--;
    else if (own >= 1.0 && own <= 6.0) {
        double off = now - (c->tick + own * T);
        n = own;
        c->counted = 1;
        if (off <= 1.5 * T) c->behind = 0;
        else if (++c->behind > BEHIND) {
            c->behind = 0;
            if (!c->slip) slip = 1;                         /* the game lost time: on from here */
            else {                                          /* and again: it runs slower */
                c->counted = 0;
                c->doubt = DOUBT;
                n = floor((now - c->tick) / T + 0.5);
            }
            c->slip = SLIP;
        }
    }
    if (slip || c->tick + n * T - now > 1.5 * T) {
        c->tick = now;
        c->dist = c->counted ? (int)n : 0;
    } else {
        c->tick += n * T;
        c->tick += (now - c->tick) * 0.08;
        c->dist = (int)n;
    }
    if (c->dist >= 2) {
        c->calm = 0;
        if (c->delay == 1 && ++c->late >= LATES) c->delay = 2;
    } else if (++c->calm >= CALM) {
        c->calm = c->late = 0;
        c->delay = 1;
    }
}

/* An image between two frames costs the graphics card as much as a frame. A
 * PC that cannot draw them all falls behind, and the further apart the game's
 * frames then are, the more images go between them: at 1080p a laptop whose
 * processor and graphics share their power went from 54 game frames a second
 * to 20 that way, showing 40 images. So when images come too late to be
 * shown, or cost the game too many of its own frames, the rate goes down to
 * the next multiple of 60, and in the end to nothing but the game's own
 * frames, as without all this. Both signs are needed: a frame that waits for
 * the images before it moves the clock (hf_clock_frame), and then none of
 * them is late. A higher rate is tried after some seconds, and one that
 * failed after longer each time.
 *
 * What the images cost the game is not the time they take: a frame that is
 * ready early waits for the next step anyway. Nor is every long frame their
 * fault: a hitch of the game's own is as much shorter without them as the
 * time they took in it, no more. */
double hf_load_loss(const HfLoad *l, double step)
{
    double least = l->n * step * 1.02, without = l->ms - l->cost, lost;
    if (l->n <= 0.0) return 0.0;
    lost = l->ms - (without > least ? without : least);     /* a late frame and one that catches up even out */
    if (lost > l->lost) lost = l->lost;                     /* added up frame by frame */
    return lost > 0.0 ? lost / l->ms : 0.0;
}

int hf_load_rate(HfLoad *l, int target, double now, int images, int late, double cost, double step)
{
    const double BUSY = 0.3, IDLE = 0.05, LOSS = 0.15, LATELY = 1500.0, SETTLE = 500.0;
    const double HOLD = 10000.0, HOLD_MAX = 160000.0, LASTS = 30000.0;
    double dt = l->at > 0.0 && now > l->at ? now - l->at : 0.0, loss, *hold = l->hold + l->cut;
    int below = (target - 1) / 60 * 60, rate;               /* the first multiple of 60 under it */
    int again = *hold > 0.0;                                /* a try of a rate that failed before */
    l->at = now;
    if (step != l->step || l->n <= 0.0) {                   /* a new rate, or into or out of an event at 30: ... */
        l->step = step;
        l->n = LATELY / step; l->ms = LATELY;               /* ... as if all was well until now */
        l->cost = l->lost = 0.0;
    }
    if (now - l->since > l->settle && dt > 0.0) {           /* until then: those of the rate before */
        double ms = dt < 100.0 ? dt : 100.0, own, keep = 1.0 - ms / LATELY;
        if (cost > ms) cost = ms;
        own = ms - cost > step * 1.02 ? ms - cost : step * 1.02;        /* without its images */
        l->n = l->n * keep + 1.0;
        l->ms = l->ms * keep + ms;
        l->cost = l->cost * keep + cost;
        l->lost = l->lost * keep + (ms > own ? ms - own : 0.0);
        if (dt > 2.5 * HF_TICK_MS) dt = 2.5 * HF_TICK_MS;   /* one long frame makes its images late: a hitch, no load */
        if (images > 0) l->late += ((double)late / images - l->late) * (dt / 1000.0);
    }
    loss = hf_load_loss(l, step);
    if ((l->late > (again ? 0.5 * BUSY : BUSY) || loss > (again ? 0.67 * LOSS : LOSS)) && l->cut < below / 60
        && l->cut < 3) {
        *hold = !again ? HOLD : *hold * 2.0 < HOLD_MAX ? *hold * 2.0 : HOLD_MAX;
        l->cut++;
        l->since = now;
        l->settle = 2.0 * SETTLE;                           /* the card is behind: it catches up first */
        l->late = l->n = 0.0;
    } else if (again && now - l->since > LASTS) {
        *hold = 0.0;                                        /* it does now */
    } else if (l->cut && l->late < IDLE && loss < 0.5 * LOSS
               && now - l->since > (hold[-1] > 0.0 ? hold[-1] : HOLD)) {
        l->cut--;
        l->since = now;
        l->settle = SETTLE;
        l->n = 0.0;
    }
    rate = l->cut ? below - (l->cut - 1) * 60 : target;
    return rate > 60 ? rate : 0;
}

void hf_clock_plan(HfClock *c, int target, int per_tick, double disp_ms, double disp_at, HfPlan *p)
{
    double span = (c->dist ? c->dist : 1) * HF_TICK_MS, P, anchor = c->tick, e;
    double end = c->tick + c->delay * HF_TICK_MS, from = end - span;    /* when the two frames are shown */
    double lo = (from > c->tick ? from : c->tick) + 0.5;                /* what is past already is left out */
    p->n = p->on_frame = 0;
    p->frame_at = 0.0;
    if (target <= 0)
        P = HF_TICK_MS / (per_tick > 0 ? per_tick : 1);         /* anchored on the tick */
    else {
        P = 1000.0 / target;
        if (disp_ms > 0.0 && fabs(disp_ms - P) < P * 0.01) {
            P = disp_ms;                                        /* the display's own refreshes */
            anchor = disp_at;
        } else if (target % 60) {
            /* one grid for the whole session, not restarted every tick:
             * 144 a second is 2 or 3 in a tick, 2.4 on average */
            if (c->grid <= 0.0) c->grid = c->tick;
            anchor = c->grid;
        }                                                       /* 120/180/240: k/K of every tick */
    }
    /* The ticks move a little against the grid: go on from the last image,
     * so no point of it is used twice or left out -- nor one before an image
     * that is already on its way, when the delay became shorter. */
    if (c->last > c->tick - P && c->last < c->tick + 4.0 * HF_TICK_MS) {
        double next = c->last + P * 0.5;
        if (anchor != c->tick) lo = next > from - P * 0.5 ? next : from - P * 0.5;
        else if (next > lo) lo = next;
    }
    for (e = anchor + ceil((lo - anchor) / P) * P; e < end + 0.5 && p->n < HF_TIMES_MAX; e += P) {
        c->last = e;
        if (e > end - 0.5) {                                    /* the frame's own time */
            p->on_frame = 1;
            p->frame_at = e;
            break;
        }
        p->t[p->n] = (float)((e - from) / span);
        if (p->t[p->n] < 0.01f) p->t[p->n] = 0.01f;             /* 0 would be the frame itself */
        p->at[p->n++] = e;
    }
}
