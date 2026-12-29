/* High frame rates (docs/HIGH-FPS.md): pairing a game frame's draws with the
 * previous frame's. See hf_pair.h. */
#include "hf_pair.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* What a draw's mesh is, apart from where it stands: a hash of the vertex
 * inputs that differ from vertex to vertex (positions, normals, texture
 * coordinates...). An input that is the same on every vertex is a per-draw
 * value (the world transform rides in a2..a5 that way) and is left out: it
 * changes from frame to frame. Two draws with the same key and the same
 * shape are the same mesh, or instances of it; the same key alone is not
 * enough -- the terrain's pieces share program, counts and textures.
 * Up to 32 vertices, evenly spread (a frame's inputs are ~10 MB; the key
 * already holds the counts). *varying: the slots that differ, on those. */
enum { HF_SHAPE_VERTS = 32, HF_DIFF_VERTS = 16 };

uint64_t hf_shape(const float *in, uint32_t n, uint32_t nin, uint32_t *varying)
{
    uint64_t h[16], shape = 1469598103934665603ull;
    uint32_t vary = 0, k, at, stride, ns = n < HF_SHAPE_VERTS ? n : HF_SHAPE_VERTS;
    if (!nin) nin = 1;
    stride = nin * 4;
    if (nin > 16) nin = 16;                     /* the NV2A has 16 inputs */
    for (at = 0; at < nin; at++) h[at] = 1469598103934665603ull;
    for (k = 0; k < ns; k++) {
        const float *x = in + (size_t)((uint64_t)k * n / ns) * stride;
        for (at = 0; at < nin; at++) {
            uint64_t w[2], f[2];
            memcpy(w, x + at * 4, 16);
            memcpy(f, in + at * 4, 16);
            if ((w[0] ^ f[0]) | (w[1] ^ f[1])) vary |= 1u << at;
            h[at] = (h[at] ^ w[0]) * 1099511628211ull;
            h[at] = (h[at] ^ (h[at] >> 29) ^ w[1]) * 1099511628211ull;
        }
    }
    for (at = 0; at < nin; at++)
        if (vary & (1u << at))
            shape = (shape ^ (shape >> 31) ^ h[at] ^ at) * 1099511628211ull;
    *varying = vary;
    return shape ^ vary;
}

/* The input slots a vertex program's output position depends on (bit per
 * slot of the packed inputs): the mesh's positions, and whatever moves them
 * (a transform in vertex attributes, blend weights). Colours, normals and
 * texture coordinates are not among them. NV2A programs run straight through
 * (no branches), so one pass over the exported instructions (the layout in
 * nv2a_vsh_interp.h) is exact per register; components are not told apart.
 * consts (HF_CONST_WORDS words, a bit per register) gets the constants it
 * depends on the same way: a transform rides there in some programs, and in
 * vertex attributes in others. Registers read through a0 (bones) are not
 * among them: which ones a draw reads is not known here, and the rest of
 * the bank holds other draws' values. */
typedef struct { uint32_t in, c[HF_CONST_WORDS]; } HfDep;

static void hf_dep_add(HfDep *d, const HfDep *s)
{
    int i;
    d->in |= s->in;
    for (i = 0; i < HF_CONST_WORDS; i++) d->c[i] |= s->c[i];
}

uint32_t hf_pos_inputs(const uint32_t *ins, uint32_t nins, uint32_t hash, uint32_t *consts)
{
    static struct { uint32_t hash, nins; HfDep dep; } memo[64];
    static const HfDep none;
    static const uint8_t mac_b[16] = { 0, 0, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0 };  /* MUL MAD DP3 DPH DP4 DST MIN MAX SLT SGE */
    HfDep dep[13], a0 = none;                                    /* dep[12]: oPos */
    uint32_t q, s, slot = hash & 63;
    if (!nins || memo[slot].nins != nins || memo[slot].hash != hash) {
        memset(dep, 0, sizeof dep);
        for (q = 0; q < nins; q++) {
            const uint32_t *w = ins + (size_t)q * 8;
            uint32_t mac = w[0] & 15, ilu = w[0] >> 4 & 15, mac_mask = w[0] >> 8 & 15, ilu_mask = w[0] >> 12 & 15,
                     tdst = w[0] >> 16 & 15, omask = w[0] >> 20 & 15, from_ilu = w[0] >> 24 & 1, to_out = w[0] >> 25 & 1;
            HfDep src[3], md = none, id = none;
            for (s = 0; s < 3; s++) {
                uint32_t x = w[2 + s], mux = x & 3, reg = x >> 2 & 15, ci = x >> 20 & 255;
                src[s] = none;
                if (mux == 1 && reg <= 12) src[s] = dep[reg];
                else if (mux == 2) src[s].in = 1u << (x >> 6 & 15);
                else if (mux == 3 && (x >> 11 & 1)) src[s] = a0;
                else if (mux == 3 && ci < HF_CONST_WORDS * 32) src[s].c[ci >> 5] = 1u << (ci & 31);
            }
            if (mac) {
                hf_dep_add(&md, &src[0]);
                if (mac_b[mac]) hf_dep_add(&md, &src[1]);
                if (mac == 3 || mac == 4) hf_dep_add(&md, &src[2]);     /* ADD, MAD: c */
            }
            if (ilu) id = src[2];
            if (mac == 13) a0 = md;                              /* ARL */
            if (mac && mac != 13 && mac_mask && tdst <= 12) {
                if (mac_mask == 15) dep[tdst] = none;
                hf_dep_add(&dep[tdst], &md);
            }
            if (ilu && ilu_mask) {
                uint32_t it = mac ? 1u : tdst;                   /* beside a MAC the ILU writes R1 */
                if (it <= 12) {
                    if (ilu_mask == 15) dep[it] = none;
                    hf_dep_add(&dep[it], &id);
                }
            }
            if (omask && to_out && w[1] == 0) {                  /* oPos */
                if (omask == 15) dep[12] = none;
                hf_dep_add(&dep[12], from_ilu ? &id : &md);
            }
            if (w[0] >> 26 & 1) break;                           /* final */
        }
        memo[slot].hash = hash; memo[slot].nins = nins; memo[slot].dep = dep[12];
    }
    if (consts) memcpy(consts, memo[slot].dep.c, sizeof memo[slot].dep.c);
    return memo[slot].dep.in;
}

/* How unlike two draws' meshes are (same key, so same counts and layout),
 * for meshes that are not identical: 0 = the same, up to 1 = one mesh a
 * frame on, above 1 = another mesh. Per input that varies over the mesh:
 *  - a position input (posin, hf_pos_inputs): the two with their common
 *    shift taken out may differ by 0.15 of the mesh's own spread (a mesh
 *    animated on the CPU), and the shift itself may be up to that spread (a
 *    mesh in world space that moves: snow spray behind a rider) -- another
 *    piece of terrain is a piece's width away and shaped differently;
 *  - any other input (colours, normals, texture coordinates: blending them
 *    cannot move a vertex): 0.25 of its spread plus its size, which lets
 *    lighting and scrolling coordinates through but not coordinates that
 *    flip (the board trail's alternate every frame as it moves on a segment).
 * Returns the worst of the position inputs, *other that of the others (the
 * pairing ranks them apart: hf_pair_draws). Up to 16 vertices, evenly
 * spread; stops at the first input above lim (both are 3e38 then). */
float hf_mesh_diff(const float *a, const float *b, uint32_t n, uint32_t nin, uint32_t posin,
                   uint32_t vary, float lim, float *other)
{
    uint32_t ns = n < HF_DIFF_VERTS ? n : HF_DIFF_VERTS, at, k;
    float worst = 0.0f, rest = 0.0f;
    if (!nin) nin = 1;
    for (at = 0; at < nin && at < 16; at++) {
        float ma[4] = { 0, 0, 0, 0 }, sh[4] = { 0, 0, 0, 0 }, ext = 0, mag = 0, dif = 0, shift = 0, r;
        int cc, pos = (int)(posin >> at & 1);
        if (!(vary >> at & 1)) continue;
        for (k = 0; k < ns; k++) {
            size_t v = (size_t)((uint64_t)k * n / ns);
            const float *x = a + (v * nin + at) * 4, *y = b + (v * nin + at) * 4;
            for (cc = 0; cc < 4; cc++) { ma[cc] += x[cc]; sh[cc] += x[cc] - y[cc]; }
        }
        for (cc = 0; cc < 4; cc++) {
            ma[cc] /= (float)ns; sh[cc] /= (float)ns;
            if (!pos) sh[cc] = 0;
            shift += fabsf(sh[cc]) * (float)ns;
        }
        for (k = 0; k < ns; k++) {
            size_t v = (size_t)((uint64_t)k * n / ns);
            const float *x = a + (v * nin + at) * 4, *y = b + (v * nin + at) * 4;
            for (cc = 0; cc < 4; cc++) {
                ext += fabsf(x[cc] - ma[cc]);
                mag += fabsf(x[cc]);
                dif += fabsf(x[cc] - y[cc] - sh[cc]);
            }
        }
        if (pos) {
            float q = dif / (0.15f * ext), sr = shift / ext;
            r = ext > 0.0f ? (q > sr ? q : sr) : (dif > 0.0f || shift > 0.0f ? 3.0e38f : 0.0f);
        } else
            r = ext + mag > 0.0f ? dif / (0.25f * (ext + mag)) : 0.0f;
        if (!(r <= lim)) { *other = 3.0e38f; return 3.0e38f; }   /* also NaN */
        if (pos) { if (r > worst) worst = r; }
        else if (r > rest) rest = r;
    }
    *other = rest;
    return worst;
}

/* The vertices of a paired mesh that are not the same point a frame on. A mesh
 * the game rebuilds as it goes (the snow around a rider, 812 vertices in a
 * ring; the tracks) reuses a few of them for another place, metres away, while
 * the rest stays: blended, those stand half-way in every image between, and
 * their triangles are stretched across the mesh. Such a vertex has moved, with
 * the mesh's common shift taken out,
 *  - more than FAR_TICK (1/100 m) a tick: 36 m/s, faster than the riders, so
 *    that the tip of a trail that follows a board is blended with it;
 *  - and more than JUMP times as far as the mesh's vertices do on average. A
 *    mesh that moves, turns or bends evenly has none, however fast it goes:
 *    its furthest vertex moves twice the average when it turns about an end,
 *    and less than 4 times when it bends with the fourth power of the length.
 * With 8 vertices or fewer none can be that far from the average. */
uint32_t hf_mesh_jumps(const float *a, const float *b, uint32_t n, uint32_t nin, uint32_t slots,
                       int ticks, uint8_t *jumped)
{
    const float FAR_TICK = 60.0f, JUMP = 4.0f;
    const float least = FAR_TICK * (float)(ticks > 1 ? ticks : 1);
    uint32_t at, v, count = 0;
    int c;
    if (!nin) nin = 1;
    if (n <= 8) return 0;
    for (at = 0; at < nin && at < 16; at++) {
        float sh[3] = { 0, 0, 0 }, sum = 0.0f, most = 0.0f, lim;
        if (!(slots >> at & 1)) continue;
        for (v = 0; v < n; v++) {
            const float *x = a + ((size_t)v * nin + at) * 4, *y = b + ((size_t)v * nin + at) * 4;
            float dx = x[0] - y[0], dy = x[1] - y[1], dz = x[2] - y[2], d = dx * dx + dy * dy + dz * dz;
            sh[0] += dx; sh[1] += dy; sh[2] += dz;
            if (d > most) most = d;
        }
        if (!(most > least * least * 0.25f)) continue;      /* (taking the shift out at most doubles it) */
        for (c = 0; c < 3; c++) sh[c] /= (float)n;
        for (v = 0; v < n; v++) {
            const float *x = a + ((size_t)v * nin + at) * 4, *y = b + ((size_t)v * nin + at) * 4;
            float dx = x[0] - y[0] - sh[0], dy = x[1] - y[1] - sh[1], dz = x[2] - y[2] - sh[2];
            sum += sqrtf(dx * dx + dy * dy + dz * dz);
        }
        lim = JUMP * sum / (float)n;
        if (!(lim >= least)) lim = least;
        for (v = 0; v < n; v++) {
            const float *x = a + ((size_t)v * nin + at) * 4, *y = b + ((size_t)v * nin + at) * 4;
            float dx = x[0] - y[0] - sh[0], dy = x[1] - y[1] - sh[1], dz = x[2] - y[2] - sh[2];
            if (!(dx * dx + dy * dy + dz * dz > lim * lim)) continue;       /* also NaN: left as it is */
            if (!count) memset(jumped, 0, n);
            count += !jumped[v];
            jumped[v] = 1;
        }
    }
    return count;
}

/* A candidate pair: how far apart the two stand (at: in the world, and seen
 * from the camera), how unlike the meshes are (d), how far apart their
 * transforms are (d2), how unlike their other inputs are (d3), draw order. */
typedef struct { double d2; float d, d3, at[2]; int i, j; } HfEdge;

static int hf_edge_order(const HfEdge *a, const HfEdge *b, int by)
{
    if (a->at[by] != b->at[by]) return a->at[by] < b->at[by] ? -1 : 1;
    if (a->d != b->d) return a->d < b->d ? -1 : 1;
    if (a->d2 != b->d2) return a->d2 < b->d2 ? -1 : 1;
    if (a->d3 != b->d3) return a->d3 < b->d3 ? -1 : 1;
    if (a->i != b->i) return a->i < b->i ? -1 : 1;
    return a->j < b->j ? -1 : a->j > b->j;
}

static int hf_edge_world(const void *x, const void *y)
{
    return hf_edge_order((const HfEdge *)x, (const HfEdge *)y, 0);
}

static int hf_edge_camera(const void *x, const void *y)
{
    return hf_edge_order((const HfEdge *)x, (const HfEdge *)y, 1);
}

/* How far apart two draws stand, in steps of 5 cm (a place is not known more
 * exactly, and instances that share a vertex 0 are told apart by their
 * transforms); HF_NOWHERE when a place is not known. */
#define HF_NOWHERE 1.0e9f
static float hf_place_dist(const float *a, const float *b)
{
    float x, y, z, d;
    if (!a || !b) return HF_NOWHERE;
    x = a[0] - b[0]; y = a[1] - b[1]; z = a[2] - b[2];
    d = sqrtf(x * x + y * y + z * z);
    return d < 1.0e8f ? floorf(d / 5.0f) * 5.0f : HF_NOWHERE;       /* also NaN */
}

/* The same squared and exact, in the world and seen from the camera; 0 when a
 * place is not known. */
static int hf_place_sq(const float *a, const float *b, float d[2])
{
    int w;
    if (!a || !b) return 0;
    for (w = 0; w < 2; w++, a += 3, b += 3)
        d[w] = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
    return d[0] < 1.0e16f && d[1] < 1.0e16f;
}

/* How far apart two draws' vertex-0 inputs are (squared), over the slots in
 * mask: with the per-draw slots, how far apart two instances stand. */
static float hf_v0_dist(const float *a, const float *b, uint32_t nin, uint32_t mask)
{
    float d = 0.0f;
    uint32_t at, cc;
    if (!nin) nin = 1;
    for (at = 0; at < nin; at++) {
        if (at < 32 && !(mask >> at & 1)) continue;     /* the NV2A has 16 */
        for (cc = 0; cc < 4; cc++) {
            float x = a[at * 4 + cc] - b[at * 4 + cc];
            d += x * x;
        }
    }
    return d >= 0.0f ? d : 3.0e38f;             /* NaN last */
}

/* How far apart the transforms of two draws of one program are (squared)
 * that reach it through constants: over the registers its position is made
 * from (hf_pos_inputs). A camera there is as far apart for every candidate
 * and changes nothing; a transform of the draw's own is what tells the
 * instances of a mesh apart, whose inputs are then all the same. */
static double hf_const_dist(const float *a, const float *b, const uint8_t *reg, int nreg)
{
    double d = 0.0;
    int k;
    if (!a || !b) return 0.0;
    for (k = 0; k < nreg; k++) {
        const float *x = a + reg[k] * 4, *y = b + reg[k] * 4;
        float t0 = x[0] - y[0], t1 = x[1] - y[1], t2 = x[2] - y[2], t3 = x[3] - y[3];
        d += t0 * t0 + t1 * t1 + t2 * t2 + t3 * t3;
    }
    return d >= 0.0 ? d : 3.0e38;               /* NaN last */
}

/* How many of the other things drawn around draw a, by the pairs they have,
 * moved along in the draw order as far as a would have with partner ja. */
static int hf_votes(const HfDraw *cv, int nc, const int *match, int a, int ja)
{
    int i, n = 0;
    for (i = a > 6 ? a - 6 : 0; i < nc && i <= a + 6; i++)
        if (match[i] >= 0 && cv[i].key != cv[a].key && i - match[i] == a - ja) n++;
    return n;
}

/* Two pairs of equal draws that cross in the draw order, and would both have
 * moved clearly less far, taken together (squared, in 1/100 m), the other way
 * round:
 *  - two equal parts of one moving thing, such as a rider's bindings, of
 *    which the rear one is now about where the front one was. The closest
 *    pairs are the wrong ones then: one part that hardly moved, and one that
 *    moved twice as far. They are turned round, unless the other parts drawn
 *    around them say otherwise (hf_votes);
 *  - or one of them stood still in the world: pieces in a row, such as a
 *    track in the snow, which gets a new one in front while the oldest goes.
 *    The new one is not the oldest a frame on, and gets no partner. (Still:
 *    within 3 cm, which is what the camera's place is known to.) */
static void hf_uncross(const HfDraw *cv, int nc, const HfDraw *pv, int *match, HfPairStats *st)
{
    enum { BY = 8 };                        /* parts of one thing are drawn soon after each other */
    const float MOVED = 10.0f * 10.0f, STILL = 3.0f * 3.0f, LESS = 20.0f * 20.0f;
    int a, b;
    for (a = 0; a < nc; a++) {
        int ja = match[a], with = -1, still = 0;
        float da[2], best = LESS;
        if (ja < 0 || !hf_place_sq(cv[a].place, pv[ja].place, da) || !(da[0] > MOVED && da[1] > MOVED)) continue;
        for (b = a > BY ? a - BY : 0; b < nc && b <= a + BY; b++) {
            int jb = match[b];
            float db[2], x[2], y[2], now, turned;
            if (jb < 0 || b == a || (a < b) == (ja < jb) || abs(ja - jb) > BY || cv[b].key != cv[a].key
                || cv[b].n != cv[a].n || cv[b].nin != cv[a].nin
                || cv[b].shape != cv[a].shape || pv[jb].shape != pv[ja].shape       /* equal now, and equal before */
                || !hf_place_sq(cv[b].place, pv[jb].place, db)
                || !hf_place_sq(cv[a].place, pv[jb].place, x) || !hf_place_sq(cv[b].place, pv[ja].place, y))
                continue;
            now = da[0] + db[0] < da[1] + db[1] ? da[0] + db[0] : da[1] + db[1];
            turned = x[0] + y[0] < x[1] + y[1] ? x[0] + y[0] : x[1] + y[1];
            if (now - turned > best
                && (db[0] < STILL || hf_votes(cv, nc, match, a, jb) >= hf_votes(cv, nc, match, a, ja))) {
                best = now - turned;
                with = b;
                still = db[0] < STILL;
            }
        }
        if (with < 0) continue;
        if (still) {
            match[a] = -1;
            if (cv[a].shape == pv[ja].shape) st->same--; else st->alike--;
            st->parted++;
        } else {
            match[a] = match[with];
            match[with] = ja;
        }
    }
}

/* Each draw of this frame paired with the previous frame's draw of the same
 * thing. A pair is blended vertex by vertex, so it must be the same mesh:
 *  1. same key and same shape (hf_shape): the mesh is identical; among the
 *     instances of one mesh (trees, fence segments, which need not come in
 *     the same order every frame) the one that stood closest (below), then
 *     the closest vertex-0 inputs, i.e. the closest transform (in the
 *     constants too: hf_const_dist);
 *  2. what is left, same key only: meshes that are rebuilt every frame
 *     (animated on the CPU, relit, scrolling texture coordinates), paired
 *     by how alike the whole meshes are (hf_mesh_diff), and only when they
 *     are one mesh a frame on (mesh_lim scales what passes for that: 1 by
 *     default, 0 = identical meshes only). Ranked by how close they stood
 *     (below; a snow puff that spins looks more like its neighbour did than
 *     like itself), then by their positions; then, positions being as alike
 *     (instances of one mesh, relit: all 0), by how close their per-draw
 *     inputs are -- the instance's transform, which hf_mesh_diff does not
 *     see -- and only then by the other inputs. Without that two relit instances that swapped
 *     places in the draw order tied and were paired by that order, each
 *     blended half-way to the other's place.
 * In both the closest pairs are taken first, over the whole frame: taking
 * each draw's closest in draw order let a draw that is new this frame take
 * another's partner, and every later draw with that key then paired with
 * the wrong one -- the terrain's pieces share a key, so in-between images
 * showed pieces blended half-way to their neighbours (slabs flashing in
 * the ground whenever the set of visible pieces changed).
 * Where a draw stands (place) is known two ways: in the world, where a fixed
 * thing has not moved at all, and seen from the camera, where the rider's own
 * things have hardly moved. A transform holds the camera, so by transforms
 * alone a camera that turned made a neighbour's old place look closer than an
 * instance's own: the two light beams of a gate, drawn the other way round
 * since the previous frame, were each blended half-way to the other. So the
 * draws of a key are paired both ways, and the way that leaves them closest
 * to their partners holds, for that key: the sum over its pairs, each no more
 * than NEAR (one instance that left while another came must not decide it).
 * Partners over FAR apart both ways are two things, and not paired.
 * A draw weighs CAND (CAND2) candidates at a time, the first of its key in
 * draw order. Every draw of a key starts on the same ones, so with more
 * draws of a key than that the later candidates were out of reach of all of
 * them: a draw still without a partner goes on from where it stopped, round
 * after round, until it has one or has seen them all. Those further rounds
 * share RETRY (RETRY2) comparisons a frame: a cloud of particles that pair
 * with nothing must not cost the frame its time, and a draw left unpaired
 * is drawn as it is, not wrong. */
int hf_pair_draws(const HfDraw *cv, int nc, const HfDraw *pv, int np, float mesh_lim,
                  int *match, int *used, HfPairStats *st)
{
    enum { HB = 16384, CAND = 256, CAND2 = 32, RETRY = 32768, RETRY2 = 4096, NEAR_ = 100, FAR_ = 500 };
    static int head[HB], *next, ncap, *at, acap;
    static float cost[HB][2];                       /* per bucket: how far its pairs are apart, each way */
    static int *way[2], waycap[2], *took, tookcap;  /* the pairs of each way; whose partner is taken */
    static HfEdge *edge;
    static int ecap;
    int i, pass;
    memset(st, 0, sizeof *st);
    for (i = 0; i < nc; i++) match[i] = -1;
    if (np > 0) memset(used, 0, (size_t)np * sizeof(int));
    if (ncap < np) {
        free(next);
        next = (int *)malloc((size_t)np * sizeof(int));
        ncap = next ? np : 0;
    }
    if (acap < nc) {
        free(at);
        at = (int *)malloc((size_t)nc * sizeof(int));
        acap = at ? nc : 0;
    }
    for (i = 0; i < 2; i++)
        if (waycap[i] < nc) {
            free(way[i]);
            way[i] = (int *)malloc((size_t)nc * sizeof(int));
            waycap[i] = way[i] ? nc : 0;
        }
    if (tookcap < np) {
        free(took);
        took = (int *)malloc((size_t)np * sizeof(int));
        tookcap = took ? np : 0;
    }
    if ((np > 0 && (!next || !took)) || (nc > 0 && (!at || !way[0] || !way[1]))) return 0;
    for (pass = 0; pass < 2; pass++) {
        int cap = pass ? CAND2 : CAND, left = pass ? RETRY2 : RETRY, round, more = 1;
        for (i = 0; i < HB; i++) head[i] = -1;
        /* chains in reverse so the first occurrence comes first */
        for (i = np - 1; i >= 0; i--) {
            int b;
            if (!pv[i].in || used[i]) continue;
            b = (int)((pass ? pv[i].key : pv[i].key ^ pv[i].shape) % HB);
            next[i] = head[b];
            head[b] = i;
        }
        for (i = 0; i < nc; i++)
            at[i] = cv[i].in && match[i] < 0 ? head[(pass ? cv[i].key : cv[i].key ^ cv[i].shape) % HB] : -1;
        for (round = 0; more; round++) {
            int ne = 0, e, w;
            more = 0;
            for (i = 0; i < nc && !(round && left <= 0); i++) {
                const float *a = cv[i].in;
                uint8_t reg[HF_CONST_WORDS * 32];               /* the registers in posc */
                int j, seen = 0, nreg = 0, r;
                if (at[i] < 0 || match[i] >= 0) continue;
                for (r = 0; cv[i].consts && r < HF_CONST_WORDS * 32; r++)
                    if (cv[i].posc[r >> 5] >> (r & 31) & 1) reg[nreg++] = (uint8_t)r;
                for (j = at[i]; j >= 0 && seen < cap; j = next[j]) {
                    HfEdge x;
                    if (used[j] || pv[j].key != cv[i].key || pv[j].n != cv[i].n || pv[j].nin != cv[i].nin
                        || (!pass && pv[j].shape != cv[i].shape))
                        continue;
                    seen++;
                    x.i = i; x.j = j; x.d = x.d3 = 0.0f;
                    x.at[0] = hf_place_dist(cv[i].place, pv[j].place);
                    x.at[1] = x.at[0] < HF_NOWHERE ? hf_place_dist(cv[i].place + 3, pv[j].place + 3) : HF_NOWHERE;
                    if (x.at[0] < HF_NOWHERE && x.at[0] > FAR_ && x.at[1] > FAR_) { st->parted++; continue; }
                    if (!pass)
                        x.d2 = hf_v0_dist(a, pv[j].in, cv[i].nin, 0xFFFFFFFFu) + hf_const_dist(cv[i].consts, pv[j].consts, reg, nreg);
                    else {
                        uint32_t vary = cv[i].vary | pv[j].vary;
                        x.d = hf_mesh_diff(a, pv[j].in, cv[i].n, cv[i].nin, cv[i].posin, vary, mesh_lim, &x.d3);
                        if (!(x.d <= mesh_lim) || !(x.d3 <= mesh_lim)) continue;
                        x.d2 = hf_v0_dist(a, pv[j].in, cv[i].nin, ~vary) + hf_const_dist(cv[i].consts, pv[j].consts, reg, nreg);
                    }
                    if (ne == ecap) {
                        int nn = ecap ? ecap * 2 : 8192;
                        HfEdge *t = (HfEdge *)realloc(edge, (size_t)nn * sizeof *t);
                        if (!t) goto fail;
                        edge = t; ecap = nn;
                    }
                    edge[ne++] = x;
                }
                at[i] = j;
                if (j >= 0) more = 1;
                if (round) left -= seen;
                if ((unsigned)seen > st->most) st->most = (unsigned)seen;
            }
            if (round && left <= 0) more = 0;
            st->weighed += (unsigned)ne;
            /* most draws have one candidate, which is no one else's: nothing to choose */
            for (i = 0; i < nc; i++) way[0][i] = 0;
            for (i = 0; i < np; i++) took[i] = 0;
            for (e = 0; e < ne; e++) { way[0][edge[e].i]++; took[edge[e].j]++; }
            for (e = 0, w = 0; e < ne; e++) {
                i = edge[e].i;
                if (way[0][i] > 1 || took[edge[e].j] > 1) { edge[w++] = edge[e]; continue; }
                match[i] = edge[e].j;
                used[edge[e].j] = 1;
                if (pass) st->alike++; else st->same++;
            }
            ne = w;
            if (!ne) continue;
            /* the closest pairs first, by the world and by the camera */
            memset(cost, 0, sizeof cost);
            for (w = 0; w < 2; w++) {
                qsort(edge, (size_t)ne, sizeof *edge, w ? hf_edge_camera : hf_edge_world);
                for (i = 0; i < nc; i++) way[w][i] = -1;
                memcpy(took, used, (size_t)np * sizeof(int));
                for (e = 0; e < ne; e++) {
                    const HfEdge *x = &edge[e];
                    float d = x->at[w] < NEAR_ ? x->at[w] : (float)NEAR_;
                    if (way[w][x->i] >= 0 || took[x->j]) continue;
                    way[w][x->i] = x->j;
                    took[x->j] = 1;
                    cost[(pass ? cv[x->i].key : cv[x->i].key ^ cv[x->i].shape) % HB][w] += d * d;
                }
            }
            for (i = 0; i < nc; i++) {
                const float *c = cost[(pass ? cv[i].key : cv[i].key ^ cv[i].shape) % HB];
                int j = way[c[1] < c[0]][i];
                if (j < 0) continue;
                match[i] = j;
                used[j] = 1;
                if (pass) st->alike++; else st->same++;
            }
        }
    }
    hf_uncross(cv, nc, pv, match, st);
    return 1;
fail:
    memset(st, 0, sizeof *st);
    for (i = 0; i < nc; i++) match[i] = -1;
    if (np > 0) memset(used, 0, (size_t)np * sizeof(int));
    return 0;
}
