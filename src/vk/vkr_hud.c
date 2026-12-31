/* HUD at the screen edges: the layout rules (see vkr_backend.c, hud_draw_held,
 * for how the renderer uses them). */
#include "vkr_hud.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The part of the guest screen a box is laid out in: all of it, or in split
 * screen its player's half. */
static float part_x(const HudBox *b, float gw) { return b->half == 2 ? gw * 0.5f : 0.0f; }
static float part_w(const HudBox *b, float gw) { return b->half ? gw * 0.5f : gw; }

int hud_near(const HudBox *a, const HudBox *b, float dx)
{
    return a->x0 <= b->x1 + dx && a->x1 >= b->x0 - dx
        && a->y0 <= b->y1 + HUD_TOUCH_PX && a->y1 >= b->y0 - HUD_TOUCH_PX;
}

/* One element: touching, or on the same text line with no more than a word
 * space between them (gap <= HUD_LINE_GAP x the line's height, vertical
 * overlap >= 60% of the lower box) -- a label and its value drawn apart,
 * like the "$" and the amount of Conquer the Mountain's money counter, which
 * sit on both sides of the two-thirds line and were placed apart. Not what is
 * drawn before and after a pass over the whole screen (layer): the name of an
 * event, fading out over the clock and the song notification, took the clock
 * to the right edge with it. */
#define HUD_LINE_GAP 1.5f
int hud_touch(const HudBox *a, const HudBox *b)
{
    float ha = a->y1 - a->y0, hb = b->y1 - b->y0, h = ha < hb ? ha : hb;
    float ov = (a->y1 < b->y1 ? a->y1 : b->y1) - (a->y0 > b->y0 ? a->y0 : b->y0);
    float gap = a->x0 > b->x1 ? a->x0 - b->x1 : b->x0 > a->x1 ? b->x0 - a->x1 : 0.0f;
    float hmax = ha > hb ? ha : hb;
    if (a->half != b->half || a->layer != b->layer)
        return 0;
    if (gap <= HUD_TOUCH_PX && ov >= -HUD_TOUCH_PX)
        return 1;
    /* Text only: both pieces at most a line high (24 px) and of similar
     * height. Without that, two tall pieces -- the progress meter on the
     * left, the boost meter on the right, ~300 px each -- got a 450 px
     * allowance and chained the whole HUD into one element, which then sat
     * in the middle. */
    if (hmax > 24.0f || hmax > 1.5f * h)
        return 0;
    return h > 2.0f && ov >= 0.6f * h && gap <= HUD_LINE_GAP * h;
}

/* The NDC x offset of an edge of the part (side -1 or 1) or its middle (0).
 * Each half of a split screen covers half of the wide frame: its outer edge
 * moves with the frame's, the other lies on the middle line, which stays, and
 * its middle is half-way between the two. */
static float hud_side(const HudBox *b, float side, float sq, float margin)
{
    if (b->half)
        side = b->half == 1 ? (side - 1.0f) * 0.5f : (side + 1.0f) * 0.5f;
    return side * (1.0f - sq) * (1.0f - margin);
}

/* A box of a player's half: at the middle line if it reaches it (the boost
 * meter, drawn against it), else at the outer edge if it starts near that (the
 * progress bar takes up nearly all of the half), else by thirds. slack: how
 * much further out an element may go that is there already. */
#define HUD_INNER_PX 16.0f
#define HUD_OUTER_PX 80.0f
static float hud_half_side(const HudBox *b, float gw, float slack, int *inner, int *outer)
{
    float w = gw * 0.5f, x0 = b->x0 - part_x(b, gw), x1 = b->x1 - part_x(b, gw);
    float in = b->half == 1 ? w - x1 : x0, out = b->half == 1 ? x0 : w - x1;
    float cx = (x0 + x1) * 0.5f, o = b->half == 1 ? -1.0f : 1.0f;
    *inner = in < HUD_INNER_PX + slack;
    *outer = out < HUD_OUTER_PX + slack;
    return *inner && out >= in ? -o : *outer ? o : cx < w / 3.0f ? -1.0f : cx > w * 2.0f / 3.0f ? 1.0f : 0.0f;
}

/* The NDC x offset for a box of the guest screen, by its centre. */
float hud_place(const HudBox *b, float gw, float sq, float margin)
{
    float cx = (b->x0 + b->x1) * 0.5f;
    int in, out;
    if (b->half)
        return hud_side(b, hud_half_side(b, gw, 0.0f, &in, &out), sq, margin);
    /* A box that starts at an edge (within 15%) and does not reach the
     * other belongs to that edge, whatever its width: the radio box with a
     * long song title (53-380) has its centre in the middle third. */
    if (b->x0 < gw * 0.15f && b->x1 <= gw * 0.85f)
        cx = 0.0f;
    else if (b->x1 > gw * 0.85f && b->x0 >= gw * 0.15f)
        cx = gw;
    return hud_side(b, cx < gw / 3.0f ? -1.0f : cx > gw * 2.0f / 3.0f ? 1.0f : 0.0f, sq, margin);
}

/* hud_place for an element already at an edge: its centre must pass the
 * third's line by HUD_BAND of the width before it leaves that edge. A text
 * box whose centre sits near the line (the freestyle tip panel, 53-349 px,
 * plus a prompt reaching to 388 for ~0.7 s) otherwise crossed it whenever a
 * piece came or went. Only the edges hold: held in the middle, the radio
 * box that slides in from the left stayed there. */
#define HUD_BAND 0.05f
float hud_place_kept(const HudBox *b, float cur, float gw, float sq, float margin)
{
    float band = gw * HUD_BAND, cx = (b->x0 + b->x1) * 0.5f;
    float left = hud_side(b, -1.0f, sq, margin), right = hud_side(b, 1.0f, sq, margin);
    if (b->half) {
        int in, out;
        hud_half_side(b, gw, 16.0f, &in, &out);
        if ((in && cur == (b->half == 1 ? right : left)) || (out && cur == (b->half == 1 ? left : right)))
            return cur;
    } else if ((cur == left && (cx < gw / 3.0f + band || b->x0 < gw * 0.15f))
               || (cur == right && (cx > gw * 2.0f / 3.0f - band || b->x1 > gw * 0.85f)))
        return cur;
    return hud_place(b, gw, sq, margin);
}

static float hud_width(const HudBox *b) { return b->x1 - b->x0; }
static float hud_height(const HudBox *b) { return b->y1 - b->y0; }

/* One character of text: about as wide as it is high, a line high at most, or
 * a full stop. */
static int hud_glyph(const HudBox *b)
{
    float w = hud_width(b), h = hud_height(b);
    return (h > 2.0f && h <= 24.0f && w <= 1.5f * h) || (h > 0.5f && h <= 6.0f && w > 0.5f && w <= 6.0f);
}

/* A picture, not a full stop or a flat piece. */
static int hud_picture(const HudBox *b) { return !hud_glyph(b) && (hud_width(b) > 24.0f || hud_height(b) > 24.0f); }

static int hud_inside(const HudBox *in, const HudBox *out)
{
    return in->x0 >= out->x0 && in->x1 <= out->x1 && in->y0 >= out->y0 && in->y1 <= out->y1;
}

/* Across the centre line of the screen, or of the player's half. */
static int hud_across(const HudBox *b, float gw)
{
    float c = part_x(b, gw) + part_w(b, gw) * 0.5f;
    return b->x0 < c && b->x1 > c;
}

/* A line of text next to a piece that crosses the centre line; a long one may
 * reach a little over its end. */
static int hud_beside(const HudBox *text, const HudBox *piece, float gw)
{
    float cx = (text->x0 + text->x1) * 0.5f;
    return hud_across(piece, gw) && (cx > piece->x1 || cx < piece->x0);
}

/* In a player's half: one element at the outer edge, the other at the middle
 * line. They stay two, however close they come: "2ND" ends a pixel from the
 * boost meter's face, and joined they moved together. */
static int hud_both(const HudBox *a, const HudBox *b, float gw)
{
    int in[2], out[2];
    if (!a->half || a->half != b->half)
        return 0;
    hud_half_side(a, gw, 0.0f, &in[0], &out[0]);
    hud_half_side(b, gw, 0.0f, &in[1], &out[1]);
    return (in[0] && !out[0] && out[1] && !in[1]) || (in[1] && !out[1] && out[0] && !in[0]);
}

static int hud_root(int *parent, int a)
{
    while (parent[a] != a)
        a = parent[a] = parent[parent[a]];
    return a;
}

static void hud_join(int *parent, int a, int b)
{
    a = hud_root(parent, a);
    b = hud_root(parent, b);
    if (a != b)
        parent[b] = a;
}

static const HudBox *s_sort;
static int by_x0(const void *a, const void *b)
{
    float x = s_sort[*(const int *)a].x0, y = s_sort[*(const int *)b].x0;
    return x < y ? -1 : x > y ? 1 : *(const int *)a - *(const int *)b;
}

/* The pieces from left to right: one can only touch those that start before
 * its end plus HUD_REACH, so the walks over all pairs stop there. */
#define HUD_REACH (HUD_LINE_GAP * 24.0f + HUD_TOUCH_PX)
static void hud_sort(const HudBox *box, int n, int *order)
{
    int i;
    for (i = 0; i < n; i++)
        order[i] = i;
    s_sort = box;
    qsort(order, (size_t)n, sizeof order[0], by_x0);
}
#define EACH_PAIR(p, q, i, j) \
    for (p = 0; p < n; p++) \
        for (q = p + 1; q < n && (i = order[p], j = order[q], box[j].x0 <= box[i].x1 + HUD_REACH); q++)

static void hud_add(HudBox *to, const HudBox *b)
{
    if (b->x0 < to->x0) to->x0 = b->x0;
    if (b->x1 > to->x1) to->x1 = b->x1;
    if (b->y0 < to->y0) to->y0 = b->y0;
    if (b->y1 > to->y1) to->y1 = b->y1;
}

/* A letter higher than a line ("GO!"): drawn more than once, a few pixels
 * apart. */
static int hud_big_letter(const HudBox *box, int n, int i)
{
    int j;
    if (hud_height(&box[i]) <= 24.0f || hud_width(&box[i]) > 1.5f * hud_height(&box[i]))
        return 0;
    for (j = i > 0 ? i - 1 : 1; j <= i + 1 && j < n; j += 2) {
        float dx = fabsf(box[i].x0 - box[j].x0), dy = fabsf(box[i].y0 - box[j].y0);
        if (dx <= 8.0f && dy <= 8.0f && dx + dy >= 0.5f     /* (a picture may be drawn twice in one place) */
            && fabsf(hud_width(&box[i]) - hud_width(&box[j])) <= 1.0f
            && fabsf(hud_height(&box[i]) - hud_height(&box[j])) <= 1.0f)
            return 1;
    }
    return 0;
}

/* Part of a bar, however short: end to end with a longer piece as high as
 * itself. The progress bar is what is done and what is left; near the end of
 * an event what is left is as small as a letter, a word space from the clock,
 * and took the marker's rays and the goal's text to the middle with it. */
static int hud_bar_end(const HudBox *b, const HudBox *bar)
{
    return fabsf(bar->y0 - b->y0) <= 0.5f && fabsf(bar->y1 - b->y1) <= 0.5f
        && (fabsf(bar->x1 - b->x0) <= 1.0f || fabsf(bar->x0 - b->x1) <= 1.0f);
}

/* Beside each other, not one above the other. */
static int hud_level(const HudBox *a, const HudBox *b)
{
    float ha = hud_height(a), hb = hud_height(b);
    return (a->y1 < b->y1 ? a->y1 : b->y1) - (a->y0 > b->y0 ? a->y0 : b->y0) > 0.25f * (ha < hb ? ha : hb);
}

/* Which edge of the screen, or of the player's half, it starts at: hud_place's
 * 15%. */
static int hud_edge(const HudBox *b, float gw)
{
    float w = part_w(b, gw), x = part_x(b, gw);
    return b->x0 - x < 0.15f * w ? 1 : b->x1 - x > 0.85f * w ? 2 : 0;
}

/* Glyphs joined into lines of text: each line's box, at its root. The pieces
 * are in the order they are drawn: text on a panel comes after it, and is no
 * line with what was drawn before the panel, however close (the song's name
 * and "Lead by ..."). split: nor is what only touches a picture, or what is
 * drawn right after a small one and over its edges: the rays of a player's
 * marker, which pass under the clock, itself drawn before and after them.
 * Lines above each other are one (a title), but not one from the screen's edge
 * with one that does not start there: the name of a long trick ends right over
 * the last letters of "MOVE & HOLD!", which run up to the right, and took the
 * prompt to the edge with it. */
static void hud_lines(const HudBox *box, int n, const int *order, float gw, int split,
                      unsigned char *glyph, int *run, HudBox *runbox)
{
    static int after[HUD_MAX_BOXES];    /* the last picture before a glyph that it lies on, -1 none */
    static int ray_of[HUD_MAX_BOXES];   /* the small picture it is a ray of, -1 none */
    static int row[HUD_MAX_BOXES];      /* its letters beside each other */
    int i, j, p, q, above;
    for (i = 0; i < n; i++) {
        run[i] = i;
        runbox[i] = box[i];
        glyph[i] = (unsigned char)(hud_glyph(&box[i]) || hud_big_letter(box, n, i));
        after[i] = ray_of[i] = -1;
    }
    for (i = 0; i < n; i++)
        if (hud_width(&box[i]) > 3.0f * hud_height(&box[i]))
            for (j = 0; j < n; j++)
                if (glyph[j] && hud_bar_end(&box[j], &box[i]))
                    glyph[j] = 0;
    for (i = 0; i < n; i++)
        if (!glyph[i] && hud_picture(&box[i]) && hud_width(&box[i]) <= 48.0f && hud_height(&box[i]) <= 48.0f)
            for (j = i + 1; j < n && !hud_picture(&box[j]) && hud_near(&box[j], &box[i], -1.0f); j++)
                ray_of[j] = i;
    EACH_PAIR(p, q, i, j)
        if (glyph[i] != glyph[j]) {
            int t = glyph[i] ? i : j, o = glyph[i] ? j : i;
            if (o < t && o > after[t] && hud_picture(&box[o])
                && (split ? hud_near(&box[t], &box[o], HUD_TOUCH_PX) : hud_inside(&box[t], &box[o])))
                after[t] = o;
        }
    for (above = 0; above < 2; above++) {
        EACH_PAIR(p, q, i, j)
            if (glyph[i] && glyph[j] && ray_of[i] == ray_of[j] && after[i < j ? j : i] <= (i < j ? i : j)
                && hud_touch(&box[i], &box[j])
                && (above ? hud_edge(&runbox[row[i]], gw) == hud_edge(&runbox[row[j]], gw)
                          : hud_level(&box[i], &box[j])))
                hud_join(run, i, j);
        for (i = 0; i < n; i++) {
            row[i] = hud_root(run, i);
            hud_add(&runbox[row[i]], &box[i]);
        }
    }
}

/* Split screen: whose half each piece lies in. Of both: what lies across the
 * middle line (the divider), and a line of text over it, from close to it on
 * both sides -- the clock, "Lead by ...". Not the strokes of the two boost
 * meters, as small as glyphs and only a few pixels apart there: those are
 * drawn on a picture, their bar. */
#define HUD_MIDDLE_PX 12.0f
void hud_halves(HudBox *box, int n, float gw)
{
    static int order[HUD_MAX_BOXES], run[HUD_MAX_BOXES], all[HUD_MAX_BOXES], on[HUD_MAX_BOXES];
    static HudBox runbox[HUD_MAX_BOXES];
    static unsigned char glyph[HUD_MAX_BOXES], pic[HUD_MAX_BOXES], l[HUD_MAX_BOXES], r[HUD_MAX_BOXES];
    float mid = gw * 0.5f;
    int i, j, p, q;
    for (i = 0; i < n; i++) {
        box[i].half = 0;
        all[i] = on[i] = pic[i] = l[i] = r[i] = 0;
    }
    hud_sort(box, n, order);
    hud_lines(box, n, order, gw, 1, glyph, run, runbox);
#define ACROSS(b) ((b)->x0 < mid - 1.0f && (b)->x1 > mid + 1.0f)
    EACH_PAIR(p, q, i, j)
        if (glyph[i] != glyph[j] && hud_near(&box[i], &box[j], HUD_TOUCH_PX)) {
            int t = glyph[i] ? i : j, o = glyph[i] ? j : i;
            /* A meter is drawn before its strokes. A notification drawn later
             * over the clock must not take half the digits to the edge. */
            if (o < t && !ACROSS(&box[o]) && hud_picture(&box[o]))
                pic[t] = 1;
        }
    for (i = 0; i < n; i++) {
        int k = hud_root(run, i);
        all[k]++;
        on[k] += pic[i];
        l[k] |= box[i].x0 < mid && box[i].x1 > mid - HUD_MIDDLE_PX;
        r[k] |= box[i].x1 > mid && box[i].x0 < mid + HUD_MIDDLE_PX;
    }
    for (i = 0; i < n; i++) {
        int k = hud_root(run, i);
        if (!ACROSS(&box[i]) && !(glyph[i] && l[k] && r[k] && 2 * on[k] < all[k]))
            box[i].half = box[i].x0 + box[i].x1 > gw ? 2 : 1;
    }
#undef ACROSS
}

/* Text right under a bar at the side is the bar's: the goal under the progress
 * bar, a little further from it than what touches. A short one ("Find 15")
 * has its centre in the middle third, and stood by the clock until the
 * rider's marker came over it. */
static int hud_under(const HudBox *text, const HudBox *bar, float gw)
{
    return text->half == bar->half && text->layer == bar->layer && hud_height(bar) <= 24.0f && hud_width(bar) > 3.0f * hud_height(bar)
        && !hud_across(bar, gw) && text->x0 >= bar->x0 && text->x1 <= bar->x1
        && text->y0 >= bar->y1 && text->y0 <= bar->y1 + 2.0f * HUD_TOUCH_PX;
}

/* Side by side, a little further apart than touching: with a full boost meter
 * the stick of "MOVE & HOLD!", its text and the meter shake, each on its own,
 * and the stick went to the edge for a frame when it touched neither. */
static int hud_next_to(const HudBox *a, const HudBox *b)
{
    float gap = a->x0 > b->x1 ? a->x0 - b->x1 : b->x0 - a->x1;
    return a->half == b->half && a->layer == b->layer && a->y0 < b->y1 && a->y1 > b->y0 && gap <= 3.0f * HUD_TOUCH_PX;
}

/* The pieces joined into elements (union-find over touching boxes), each with
 * its union box.
 *
 * Text across the screen's centre line (Collection Agency's clock, drawn a
 * glyph at a time) is a centred element of its own: it joins only a piece
 * that holds it whole, like the panel it is written on. The game draws the
 * progress bar a word space from the clock and the song notification over
 * its last digit; joined, the three were one element as wide as the screen,
 * left in the middle, and without the notification the clock went to the
 * left edge with the bar. So glyphs are joined into lines of text first.
 *
 * What touches such a line and is no wider than half of it is a picture that
 * belongs to it: the stick of "MOVE & HOLD!", in a ring that starts left of
 * the text. On its own it went to the left edge.
 *
 * The other way round, a line of text beside a piece that crosses the centre
 * line is not part of it: Trick-Off's score grows a digit at a time towards
 * the boost meter, and from six digits on took it to the right edge. */
int hud_group(const HudBox *box, int n, float gw, HudBox *group, int *of)
{
    static int order[HUD_MAX_BOXES], parent[HUD_MAX_BOXES], run[HUD_MAX_BOXES], held[HUD_MAX_BOXES];
    static HudBox runbox[HUD_MAX_BOXES], wide[HUD_MAX_BOXES];
    static unsigned char glyph[HUD_MAX_BOXES], centred[HUD_MAX_BOXES];
    int i, j, p, q, meet, ng = 0;
    hud_sort(box, n, order);
    hud_lines(box, n, order, gw, 0, glyph, run, runbox);
    for (i = 0; i < n; i++) {
        centred[i] = (unsigned char)(glyph[i] && hud_across(&runbox[hud_root(run, i)], gw));
        parent[i] = i;
    }
    for (i = 0; i < n; i++)
        wide[i] = box[i];
    /* What meets first, then what is only close. */
    for (meet = 1; meet >= 0; meet--)
        EACH_PAIR(p, q, i, j) {
            int a, b;
            if (!(hud_touch(&box[i], &box[j]) || (glyph[i] && !glyph[j] && hud_under(&box[i], &box[j], gw))
                  || (glyph[j] && !glyph[i] && hud_under(&box[j], &box[i], gw)))
                || meet != hud_near(&box[i], &box[j], 0.0f)
                || (a = hud_root(parent, i)) == (b = hud_root(parent, j)))
                continue;
            if ((centred[i] || centred[j]) && hud_root(run, i) != hud_root(run, j)
                && !(centred[i] && !centred[j] && hud_inside(&runbox[hud_root(run, i)], &box[j]))
                && !(centred[j] && !centred[i] && hud_inside(&runbox[hud_root(run, j)], &box[i])))
                continue;
            if ((glyph[i] && !glyph[j] && hud_beside(&runbox[hud_root(run, i)], &box[j], gw))
                || (glyph[j] && !glyph[i] && hud_beside(&runbox[hud_root(run, j)], &box[i], gw)))
                continue;
            if (!(glyph[i] && glyph[j]) && hud_both(&wide[a], &wide[b], gw))
                continue;
            hud_join(parent, a, b);
            hud_add(&wide[hud_root(parent, a)], &wide[a]);
            hud_add(&wide[hud_root(parent, a)], &wide[b]);
        }
    for (i = 0; i < n; i++)
        held[i] = hud_root(parent, i);
    EACH_PAIR(p, q, i, j) {
        int c = centred[i] ? i : j, o = centred[i] ? j : i;
        if (centred[i] != centred[j] && held[i] != held[j]
            && (hud_touch(&box[i], &box[j]) || hud_next_to(&box[i], &box[j]))
            && hud_width(&wide[held[o]]) <= 0.5f * hud_width(&runbox[hud_root(run, c)]))
            hud_join(parent, c, o);
    }
    /* Roots point to themselves; each becomes a group, its entry relabelled
     * -1 - group so the walk below stops there. */
    for (i = 0; i < n; i++) {
        if (parent[i] == i) {
            int g = ng++;
            group[g] = box[i];
            parent[i] = -1 - g;
        }
    }
    for (i = 0; i < n; i++) {
        int r = i, g;
        while (parent[r] >= 0) r = parent[r];
        g = of[i] = -1 - parent[r];
        hud_add(&group[g], &box[i]);
    }
    return ng;
}

/* The element of the last frame that this one goes on from: the one at the
 * same place (overlapping, or centres within HUD_MOTION_PX), -1 if none. */
static int hud_before(const HudLayout *l, const HudBox *b, float gw)
{
    float best = 1e9f;
    int k, m = -1;
    for (k = 0; k < l->nlast; k++) {
        const HudBox *a = &l->last[k].b;
        float dx = (a->x0 + a->x1 - b->x0 - b->x1) * 0.5f;
        float dy = (a->y0 + a->y1 - b->y0 - b->y1) * 0.5f;
        float d = dx * dx + dy * dy;
        int over = a->x0 < b->x1 && a->x1 > b->x0 && a->y0 < b->y1 && a->y1 > b->y0;
        if (a->half == b->half && (over || d <= HUD_MOTION_PX * HUD_MOTION_PX) && d < best) {
            best = d;
            m = k;
        }
    }
    /* A small part of a wide element (over a third of the screen) is a new
     * element: the briefing panel fading out over the HUD, a dialog going
     * away. Inheriting the wide group's middle kept the leaderboard there for
     * HUD_CONFIRM frames. */
    if (m >= 0 && hud_width(&l->last[m].b) > part_w(b, gw) / 3.0f
        && hud_width(b) < 0.5f * hud_width(&l->last[m].b))
        return -1;
    /* In a player's half, so is what is left of an element from the outer edge
     * to the middle line: the progress bar, after a text that joined it. */
    if (m >= 0 && b->half) {
        int in, out, was_in, was_out;
        hud_half_side(&l->last[m].b, gw, 0.0f, &was_in, &was_out);
        hud_half_side(b, gw, 0.0f, &in, &out);
        if (was_in && was_out && !(in && out))
            return -1;
    }
    return m;
}

/* An element hands its placement over to the same element of the next frame,
 * and the placement changes only after the element's box has asked for another
 * one HUD_CONFIRM frames in a row. Without this, an element whose pieces join
 * and part from frame to frame (text whose width changes, glyphs that come
 * and go) moved its box centre across a third's line and back: the HUD
 * flickered between the edge and the middle. A new element is placed at once. */
static void hud_element(HudLayout *l, HudGroup *g, float gw, float sq, float margin)
{
    static int said;                    /* [HUD-FLICKER] lines */
    float want = hud_place(&g->b, gw, sq, margin);
    int m = hud_before(l, &g->b, gw);
    const HudGroup *p = &l->last[m < 0 ? 0 : m];
    g->shift = g->from = g->pending = want;
    g->pend_n = 0;
    g->changed = l->frame;
    if (m < 0)
        return;
    g->shift = p->shift; g->from = p->from; g->changed = p->changed;
    want = hud_place_kept(&g->b, g->shift, gw, sq, margin);
    if (want == g->shift) {
        if (p->pend_n > 0 && said < 50) {
            /* Asked for another placement for a few frames, then back:
             * before this rule that was a visible flicker. */
            said++;
            fprintf(stderr, "[HUD-FLICKER] held: element %.0f-%.0f x %.0f-%.0f asked %+.3f for %d frame(s), kept %+.3f\n",
                    g->b.x0, g->b.x1, g->b.y0, g->b.y1, p->pending, p->pend_n, g->shift);
        }
    } else {
        g->pend_n = p->pending == want ? p->pend_n + 1 : 1;
        if (g->pend_n >= HUD_CONFIRM) {
            if (want == g->from && l->frame - g->changed < HUD_FLICKER && said < 50) {
                said++;
                fprintf(stderr, "[HUD-FLICKER] element %.0f-%.0f x %.0f-%.0f went %+.3f -> %+.3f -> %+.3f within %u frames\n",
                        g->b.x0, g->b.x1, g->b.y0, g->b.y1, g->from, g->shift, want, l->frame - g->changed);
            }
            g->from = g->shift; g->shift = want; g->changed = l->frame; g->pend_n = 0;
        }
    }
    g->pending = want;
}

/* A letter is five draws, its outline and itself, a pixel or two apart: one
 * piece here, or the walks over the pairs cost more than a millisecond. (Not
 * a big one, known by its copies: hud_big_letter.) */
static int hud_copy(const HudBox *a, const HudBox *b)
{
    return hud_height(a) <= 24.0f && fabsf(a->x0 - b->x0) <= HUD_TOUCH_PX && fabsf(a->y0 - b->y0) <= HUD_TOUCH_PX
        && fabsf(hud_width(a) - hud_width(b)) <= 0.5f && fabsf(hud_height(a) - hud_height(b)) <= 0.5f;
}

void hud_layout(HudLayout *l, HudBox *box, int n, int split, float gw, float sq, float margin, float *shift)
{
    static HudBox piece[HUD_MAX_BOXES], group[HUD_MAX_BOXES];
    static int in[HUD_MAX_BOXES], of[HUD_MAX_BOXES];
    static HudGroup el[HUD_MAX_BOXES];
    int i, ng, np = 0;
    for (i = 0; i < n; i++) {
        if (!np || !hud_copy(&piece[np - 1], &box[i]))
            piece[np++] = box[i];
        in[i] = np - 1;
    }
    for (i = 0; i < np; i++)
        piece[i].half = 0;
    if (split)
        hud_halves(piece, np, gw);
    ng = hud_group(piece, np, gw, group, of);
    for (i = 0; i < n; i++) {
        box[i].half = piece[in[i]].half;
        hud_add(&group[of[in[i]]], &box[i]);
    }
    for (i = 0; i < ng; i++) {
        el[i].b = group[i];
        hud_element(l, &el[i], gw, sq, margin);
        if (l->nnow < HUD_MAX_BOXES)
            l->now[l->nnow++] = el[i];
    }
    for (i = 0; i < n; i++)
        shift[i] = el[of[in[i]]].shift;
}

void hud_layout_flip(HudLayout *l)
{
    l->nlast = l->nnow;
    memcpy(l->last, l->now, sizeof l->now[0] * (size_t)l->nlast);
    l->nnow = 0;
    l->frame++;
}
