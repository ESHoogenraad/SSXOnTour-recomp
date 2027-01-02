/* High frame rates (docs/HIGH-FPS.md): which draw of the previous game frame
 * a draw of this one is, so the two can be blended for the images between.
 * No renderer in here (tests/hf_pair_test.c). */
#ifndef HF_PAIR_H
#define HF_PAIR_H

#include <stdint.h>

enum { HF_CONST_WORDS = 6 };                    /* 192 constants, a bit each */

/* What the pairing looks at in a recorded draw. */
typedef struct {
    uint64_t key;           /* program, primitive, counts, textures */
    uint64_t shape;         /* hf_shape() of the inputs */
    uint32_t n, nin;        /* vertices; input slots per vertex (0 = 1) */
    uint32_t posin;         /* hf_pos_inputs() of the program */
    uint32_t vary;          /* hf_shape()'s varying */
    const float *in;        /* n * nin * 4 floats; NULL: not a draw to pair */
    const float *consts;    /* 192 * 4 floats; NULL: not looked at */
    uint32_t posc[HF_CONST_WORDS];  /* the constants its position is made from (hf_pos_inputs) */
    const float *place;     /* where its vertex 0 is: in the world (3 floats), seen from the camera (3),
                             * in 1/100 m; NULL: not known */
} HfDraw;

/* same: paired with the identical mesh; alike: with a nearly equal one;
 * weighed: candidate pairs compared; most: for one draw at a time; parted: not
 * paired, too far apart to be one thing. */
typedef struct { unsigned same, alike, weighed, most, parted; } HfPairStats;

uint64_t hf_shape(const float *in, uint32_t n, uint32_t nin, uint32_t *varying);
uint32_t hf_pos_inputs(const uint32_t *ins, uint32_t nins, uint32_t hash, uint32_t *consts);
float hf_mesh_diff(const float *a, const float *b, uint32_t n, uint32_t nin, uint32_t posin,
                   uint32_t vary, float lim, float *other);

/* Which vertices of a mesh jumped since the previous frame (jumped[v] = 1),
 * while the mesh as a whole did not; returns how many (0: jumped is not set).
 * slots: the position inputs that vary over the mesh; ticks: 60ths of a second
 * between the two frames. */
uint32_t hf_mesh_jumps(const float *cur, const float *prev, uint32_t n, uint32_t nin, uint32_t slots,
                       int ticks, uint8_t *jumped);

/* match[i] (nc entries) = the index in prev of cur[i]'s partner, -1 none;
 * used[j] (np entries) = prev[j] has one. 0: out of memory, nothing paired. */
int hf_pair_draws(const HfDraw *cur, int nc, const HfDraw *prev, int np, float mesh_lim,
                  int *match, int *used, HfPairStats *st);

#endif
