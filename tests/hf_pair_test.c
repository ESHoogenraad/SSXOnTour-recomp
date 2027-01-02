/* src/vk/hf_pair.c: a game frame's draws are paired with the previous frame's
 * draws of the same thing (high frame rates, docs/HIGH-FPS.md). */
#include "../src/vk/hf_pair.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* A draw as the game's programs take them: per vertex a position (slot 0)
 * and a colour (slot 1), and the instance's place in a slot that is the
 * same on every vertex (slot 2), as the terrain program's transform is. */
enum { NV = 8, NIN = 3, POSIN = 1 | 4, MAXD = 640 };

static float s_in[2][MAXD][NV * NIN * 4];
static HfDraw s_draw[2][MAXD];
static int s_match[MAXD], s_used[MAXD];
static HfPairStats s_st;

/* frame f (0 this one, 1 the previous), draw i: mesh number `mesh` (meshes
 * differ in shape and stand 1000 apart), lit by `light`, placed at x. */
static void draw(int f, int i, int mesh, float light, float x)
{
    float *in = s_in[f][i];
    HfDraw *d = &s_draw[f][i];
    int v;
    for (v = 0; v < NV; v++) {
        float *p = in + v * NIN * 4;
        p[0] = (float)mesh * 1000.0f + (float)(v % 4) * (10.0f + (float)mesh);
        p[1] = (float)(v / 4) * 10.0f + (float)((v * (mesh + 3)) % 5);
        p[2] = (float)((v * 7 + mesh) % 3);
        p[3] = 1.0f;
        p[4] = light * (0.2f + 0.1f * (float)v); p[5] = light * 0.5f; p[6] = light * (1.0f - 0.1f * (float)v); p[7] = 1.0f;
        p[8] = x; p[9] = 0.0f; p[10] = 0.0f; p[11] = 0.0f;
    }
    d->key = 0x1234; d->n = NV; d->nin = NIN; d->posin = POSIN; d->in = in;
    d->consts = NULL;
    d->place = NULL;
    d->shape = hf_shape(in, NV, NIN, &d->vary);
}

/* where it stands, on one line: in the world and seen from the camera */
static void place(int f, int i, float world, float camera)
{
    static float at[2][MAXD][6];
    float *p = at[f][i];
    p[0] = world; p[1] = 50.0f; p[2] = 7.0f;
    p[3] = camera; p[4] = -20.0f; p[5] = 900.0f;
    s_draw[f][i].place = p;
}

static int pair(int nc, int np)
{
    return hf_pair_draws(s_draw[0], nc, s_draw[1], np, 1.0f, s_match, s_used, &s_st);
}

int main(void)
{
    int i;

    /* Slot 2 is a per-draw value, and a relit mesh is not the same shape. */
    draw(1, 0, 0, 1.0f, 100.0f);
    draw(0, 0, 0, 0.9f, 100.0f);
    CHECK(s_draw[1][0].vary == 3);
    CHECK(s_draw[1][0].shape != s_draw[0][0].shape);

    /* The original fault: the terrain's pieces share a key. A piece new this
     * frame, drawn first, must not take another piece's partner. */
    for (i = 0; i < 5; i++) draw(1, i, i + 1, 1.0f, 0.0f);          /* pieces 1..5 */
    draw(0, 0, 9, 1.0f, 0.0f);                                      /* a new piece */
    for (i = 1; i < 5; i++) draw(0, i, i + 1, 1.0f, 0.0f);          /* pieces 2..5 */
    CHECK(pair(5, 5));
    CHECK(s_match[0] == -1);
    for (i = 1; i < 5; i++) CHECK(s_match[i] == i);
    CHECK(s_st.same == 4 && s_st.alike == 0);

    /* Two instances of one mesh, both relit since the previous frame (so
     * neither is "the same shape" as before) and drawn in the other order:
     * each pairs with the instance at its own place, not by draw order --
     * the mesh comparison alone cannot tell them apart. */
    draw(1, 0, 0, 1.0f, 100.0f);
    draw(1, 1, 0, 1.0f, 110.0f);
    draw(0, 0, 0, 0.9f, 110.0f);
    draw(0, 1, 0, 0.9f, 100.0f);
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 1);
    CHECK(s_match[1] == 0);
    CHECK(s_st.same == 0 && s_st.alike == 2);
    /* and with more of them, in an order of their own, each lit its own way */
    for (i = 0; i < 12; i++) draw(1, i, 0, 1.0f - 0.004f * (float)i, 100.0f + 10.0f * (float)i);
    for (i = 0; i < 12; i++) {
        int from = (i * 5 + 3) % 12;
        draw(0, i, 0, 0.93f + 0.003f * (float)((from * 7) % 12), 100.0f + 10.0f * (float)from + 0.5f);
    }
    CHECK(pair(12, 12));
    for (i = 0; i < 12; i++) CHECK(s_match[i] == (i * 5 + 3) % 12);

    /* More draws of a key than a draw weighs candidates at a time (32 for
     * nearly equal meshes): 33 pieces, all relit. Every draw starts on the
     * same 32 candidates; the 33rd previous draw must still be reached. */
    for (i = 0; i < 33; i++) draw(1, i, i, 1.0f, 0.0f);
    for (i = 0; i < 33; i++) draw(0, i, i, 0.9f, 0.0f);
    CHECK(pair(33, 33));
    for (i = 0; i < 33; i++) CHECK(s_match[i] == i);
    CHECK(s_st.alike == 33);
    /* the same in the other order, and with twice as many */
    for (i = 0; i < 70; i++) draw(1, i, i, 1.0f, 0.0f);
    for (i = 0; i < 70; i++) draw(0, i, 69 - i, 0.9f, 0.0f);
    CHECK(pair(70, 70));
    for (i = 0; i < 70; i++) CHECK(s_match[i] == 69 - i);

    /* The same for identical meshes (256 at a time): 300 instances of one
     * mesh, drawn in the other order. */
    for (i = 0; i < 300; i++) draw(1, i, 0, 1.0f, 10.0f * (float)i);
    for (i = 0; i < 300; i++) draw(0, i, 0, 1.0f, 10.0f * (float)(299 - i) + 1.0f);
    CHECK(pair(300, 300));
    for (i = 0; i < 300; i++) CHECK(s_match[i] == 299 - i);
    CHECK(s_st.same == 300);

    /* Draws that pair with nothing (a cloud of particles, every one a mesh
     * of its own) stay unpaired, and the search for them is bounded. */
    for (i = 0; i < 600; i++) draw(1, i, i, 1.0f, 0.0f);
    for (i = 0; i < 600; i++) draw(0, i, i + 600, 1.0f, 0.0f);
    CHECK(pair(600, 600));
    for (i = 0; i < 600; i++) CHECK(s_match[i] == -1);
    CHECK(s_st.weighed == 0);

    /* Instances of one mesh placed by a matrix in the constants: their inputs
     * are all the same, and only the constants their position is made from
     * tell them apart. The first of the previous frame's left the view. */
    {
        static float c[2][12][192 * 4];
        int f;
        for (f = 0; f < 2; f++)
            for (i = 0; i < 11 + f; i++) {
                int inst = f ? i : i + 1;
                draw(f, i, 0, 1.0f, 0.0f);
                c[f][i][96 * 4] = 10.0f * (float)inst + (f ? 0.0f : 0.7f);  /* c96: placed; the camera moved */
                c[f][i][100 * 4] = f ? 0.0f : 500.0f;       /* c100, of the camera: as far for all */
                c[f][i][20 * 4] = (float)((i * 7) % 5) * 1000.0f;           /* c20: another draw's leftovers */
                s_draw[f][i].consts = c[f][i];
                memset(s_draw[f][i].posc, 0, sizeof s_draw[f][i].posc);
                s_draw[f][i].posc[3] = 1u << 0 | 1u << 4;
            }
        CHECK(pair(11, 12));
        for (i = 0; i < 11; i++) CHECK(s_match[i] == i + 1);
    }

    /* Two instances 8 m apart (the light beams of a gate), drawn the other way
     * round since the previous frame, while the camera turned: by their
     * transforms, which hold the camera, each is closer to the other's old
     * place than to its own. In the world neither moved. */
    for (i = 0; i < 2; i++) {
        draw(1, i, 0, 1.0f, 100.0f + 800.0f * (float)i); place(1, i, 800.0f * (float)i, 100.0f + 800.0f * (float)i);
        draw(0, 1 - i, 0, 1.0f, 700.0f + 800.0f * (float)i); place(0, 1 - i, 800.0f * (float)i, 700.0f + 800.0f * (float)i);
    }
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 1 && s_match[1] == 0);
    /* the same two relit: no longer "the same shape" */
    draw(0, 0, 0, 0.9f, 1500.0f); place(0, 0, 800.0f, 1500.0f);
    draw(0, 1, 0, 0.9f, 700.0f); place(0, 1, 0.0f, 700.0f);
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 1 && s_match[1] == 0);

    /* A fence, a post every 3 m, seen 2 m further to the side: post 0 left
     * the view and post 10 came in. Each has its own partner, and the new one
     * none: the post that left is 30 m away. */
    for (i = 0; i < 10; i++) { draw(1, i, 0, 1.0f, 300.0f * (float)i); place(1, i, 300.0f * (float)i, 300.0f * (float)i); }
    for (i = 0; i < 10; i++) {
        float x = 300.0f * (float)(10 - i);
        draw(0, i, 0, 1.0f, x - 200.0f); place(0, i, x, x - 200.0f);
    }
    CHECK(pair(10, 10));
    CHECK(s_match[0] == -1 && s_st.parted > 0);
    for (i = 1; i < 10; i++) CHECK(s_match[i] == 10 - i);

    /* Two puffs of snow, 50 cm apart, which drift 9 cm and spin: the first
     * has now turned as far as the second had before. */
    {
        static const float turn[2][2] = { { 0.1f, 0.2f }, { 0.0f, 0.1f } };    /* [frame][puff] */
        int f, v;
        for (f = 0; f < 2; f++)
            for (i = 0; i < 2; i++) {
                float x = 50.0f * (float)i + (f ? 0.0f : 9.0f), c = cosf(turn[f][i]), s = sinf(turn[f][i]);
                draw(f, i, 0, 1.0f, 0.0f);
                for (v = 0; v < NV; v++) {
                    float cx = (v & 1 ? 52.0f : -52.0f), cy = (v & 2 ? 52.0f : -52.0f), *p = s_in[f][i] + v * NIN * 4;
                    p[0] = x + cx * c - cy * s; p[1] = cx * s + cy * c; p[2] = (float)(v / 4);
                }
                s_draw[f][i].shape = hf_shape(s_in[f][i], NV, NIN, &s_draw[f][i].vary);
                place(f, i, s_in[f][i][0], s_in[f][i][0]);
            }
        CHECK(pair(2, 2));
        CHECK(s_match[0] == 0 && s_match[1] == 1);
        CHECK(s_st.alike == 2);
    }

    /* The rider's two bindings, 50 cm apart, which moved 50 cm since the
     * previous frame: the rear one is now where the front one was. The camera
     * moved with them. */
    for (i = 0; i < 2; i++) {
        draw(1, i, 0, 1.0f, 400.0f + 50.0f * (float)i); place(1, i, 50.0f * (float)i, 400.0f + 50.0f * (float)i);
        draw(0, i, 0, 1.0f, 407.0f + 50.0f * (float)i); place(0, i, 50.0f + 50.0f * (float)i, 407.0f + 50.0f * (float)i);
    }
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 0 && s_match[1] == 1);
    /* An opponent's, seen from a camera that does something else: neither way
     * has them close to where they were. */
    for (i = 0; i < 2; i++) {
        place(1, i, 50.0f * (float)i, 400.0f + 50.0f * (float)i);
        place(0, i, 47.0f + 50.0f * (float)i, 330.0f + 50.0f * (float)i);
    }
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 0 && s_match[1] == 1);
    /* the same two relit: equal in each frame, not from one to the next */
    for (i = 0; i < 2; i++) {
        draw(0, i, 0, 0.9f, 330.0f + 50.0f * (float)i);
        place(0, i, 47.0f + 50.0f * (float)i, 330.0f + 50.0f * (float)i);
    }
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 0 && s_match[1] == 1 && s_st.alike == 2);
    /* Two pieces of a track 1 m apart, of which the first left while one came
     * after the second: that one stood still (the camera's place is 2 cm off)
     * and keeps its partner, and the new one has none. */
    place(1, 0, 0.0f, 400.0f); place(1, 1, 100.0f, 500.0f);
    draw(0, 0, 0, 1.0f, 540.0f); place(0, 0, 102.0f, 540.0f);
    draw(0, 1, 0, 1.0f, 640.0f); place(0, 1, 202.0f, 640.0f);
    CHECK(pair(2, 2));
    CHECK(s_match[0] == 1 && s_match[1] == -1 && s_st.same == 1 && s_st.parted == 1);

    /* The inputs and constants a program's position is made from: R0 = v0 c96
     * + v0 c191 (MUL, MAD), oPos = R0 + c[a0 + 5], oD0 = c98. */
    {
        enum { MOV = 1, MUL = 2, ADD = 3, MAD = 4, ARL = 13 };
#define OP(m, dst) ((m) | 15u << 8 | (uint32_t)(dst) << 16)
#define OUT(m) ((m) | 15u << 20 | 1u << 25)
#define V(s) (2u | (uint32_t)(s) << 6)
#define R(n) (1u | (uint32_t)(n) << 2)
#define C(n) (3u | (uint32_t)(n) << 20)
        static const uint32_t prog[6][8] = {
            { OP(ARL, 0), 0, V(2) },
            { OP(MUL, 0), 0, V(0), C(96) },
            { OP(MAD, 0), 0, V(0), C(191), R(0) },
            { OUT(ADD), 0, R(0), 0, C(5) | 1u << 11 },
            { OUT(MOV) | 1u << 26, 3, C(98) },
        };
        uint32_t c[HF_CONST_WORDS], k;
        for (k = 0; k < 2; k++) {                   /* the second time from the memo */
            CHECK(hf_pos_inputs(&prog[0][0], 5, 77, c) == (1u | 4u));
            CHECK(c[0] == 0 && c[1] == 0 && c[2] == 0 && c[3] == 1u && c[4] == 0 && c[5] == 1u << 31);
        }
    }

    /* A strip of snow in world space, 100 points along x: which of them jumped
     * (hf_mesh_jumps). Slot 1 is a colour, which may change as it likes. */
    {
        enum { N = 100 };
        static float a[N * 2 * 4], b[N * 2 * 4];
        uint8_t jumped[N];
        int how, k;
        for (how = 0; how < 9; how++) {
            uint32_t want = 0, got;
            memset(jumped, 0, sizeof jumped);
            for (k = 0; k < N; k++) {
                float *x = a + k * 8, *y = b + k * 8, t = (float)k / (N - 1);
                x[0] = y[0] = 130000.0f + 9.0f * (float)k; x[1] = y[1] = -177000.0f + (float)(k % 2) * 60.0f;
                x[2] = y[2] = 31000.0f; x[3] = y[3] = 1.0f;
                x[4] = 0.1f; y[4] = k & 1 ? 0.9f : 0.1f; x[5] = x[6] = x[7] = y[5] = y[6] = y[7] = 1.0f;
                if (how == 1 && k >= 95) x[0] -= 800.0f;            /* the last five went to the front */
                if (how == 2) x[0] += 400.0f;                       /* all of it, fast and evenly */
                if (how == 3) x[1] += 500.0f * t;                   /* it turns about its end */
                if (how == 4) x[1] += 500.0f * t * t * t;           /* it bends */
                if (how == 5) x[0] += 9.0f;                         /* every point one place on ... */
                if (how == 5 && k == 99) x[0] -= 900.0f;            /* ... and the last one round to the front */
                if (how == 6 && k == 99) x[0] += 55.0f;             /* the tip of a trail, as fast as a rider */
                if (how == 8 && k == 99) x[0] += 110.0f;            /* the same over two ticks */
                if (how == 7) { x[0] += 400.0f; if (k == 7) x[2] += 300.0f; }   /* both at once */
            }
            got = hf_mesh_jumps(a, b, N, 2, 1u, how == 8 ? 2 : 1, jumped);
            for (k = 0; k < N; k++) {
                int j = (how == 1 && k >= 95) || (how == 5 && k == 99) || (how == 7 && k == 7);
                want += (uint32_t)j;
                CHECK(jumped[k] == j);
            }
            CHECK(got == want);
        }
        CHECK(hf_mesh_jumps(a, b, N, 2, 1u, 1, jumped) == 1 && jumped[99]);     /* too far for one */
        a[8] = NAN;
        CHECK(hf_mesh_jumps(a, b, N, 2, 1u, 1, jumped) == 0);       /* no number: left as it is */
        CHECK(hf_mesh_jumps(a, b, 0, 2, 1u, 1, jumped) == 0);
    }

    /* Not a draw to pair (a clear, a CPU-vertex draw), and empty frames. */
    for (i = 0; i < 3; i++) { draw(1, i, i, 1.0f, 0.0f); draw(0, i, i, 1.0f, 0.0f); }
    s_draw[0][1].in = NULL;
    s_draw[1][2].in = NULL;
    CHECK(pair(3, 3));
    CHECK(s_match[0] == 0 && s_match[1] == -1 && s_match[2] == -1);
    CHECK(s_used[0] == 1 && s_used[1] == 0 && s_used[2] == 0);
    CHECK(pair(0, 3));
    CHECK(pair(3, 0));
    CHECK(s_match[0] == -1);

    if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
    printf("hf_pair_test: ok\n");
    return 0;
}
