/* Images between two game frames (docs/HIGH-FPS.md): a captured frame run
 * again at t shows a moved draw at its place between the two frames, a flat
 * one (the moon) too, a draw without previous data where the frame has it, and
 * leaves the frame itself alone; drawing it again draw by draw (vkr_hf_blend)
 * gives the same pixels. And what a draw gets that samples the screen.
 * Exit code 77 = no Vulkan device (skipped). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vkr.h"

#define W 640
#define H 480
#define ZM 16777215.0f

static int fails;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); fails++; } } while (0)

/* nv2a_vsh_export's format, 8 words an instruction:
 *   oPos = v0 + c[2]    (MAC 3: a + c)
 *   oD0  = v1           (MAC 1: a), final */
#define SWZ (0u << 12 | 1u << 14 | 2u << 16 | 3u << 18)
#define IN(n) (2u | (uint32_t)(n) << 6 | SWZ)
#define CONST(n) (3u | (uint32_t)(n) << 20 | SWZ)
static const uint32_t prog[16] = {
    3u | 15u << 20 | 1u << 25, 0, IN(0), 0, CONST(2), 0, 0, 0,
    1u | 15u << 20 | 1u << 25 | 1u << 26, 3, IN(1), 0, 0, 0, 0, 0,
};

typedef struct { float in[4 * 2][4]; float k[192][4]; } Draw;

/* a 40 x 40 square at (x, y), half of the way there in the vertices, half in
 * the constant every vertex adds */
static void square(Draw *d, float x, float y, float r, float g, float b)
{
    int i;
    memset(d, 0, sizeof *d);
    for (i = 0; i < 4; i++) {
        d->in[i * 2][0] = x * 0.5f + (i == 1 || i == 2 ? 40.0f : 0.0f);
        d->in[i * 2][1] = y * 0.5f + (i >= 2 ? 40.0f : 0.0f);
        d->in[i * 2][2] = 0.5f * ZM; d->in[i * 2][3] = 2.0f;
        d->in[i * 2 + 1][0] = r; d->in[i * 2 + 1][1] = g; d->in[i * 2 + 1][2] = b; d->in[i * 2 + 1][3] = 1.0f;
    }
    d->k[2][0] = x * 0.5f; d->k[2][1] = y * 0.5f;
}

static int draw(VkrContext *c, const Draw *d)
{
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    VkrDrawState st;
    memset(&st, 0, sizeof st);
    st.depth_func = 0x207; st.write_mask = 0xF;
    return vkr_draw_vsh(c, &d->in[0][0], 4, 2, prog, 2, 0x7E57u, d->k, idx, 6, &st);
}

/* a 40 x 40 square drawn flat, as the moon is: its vertices were run on the CPU */
static void flat(VkrVertex *v, float x, float y)
{
    int i;
    memset(v, 0, 4 * sizeof *v);
    for (i = 0; i < 4; i++) {
        v[i].pos[0] = x + (i == 1 || i == 2 ? 40.0f : 0.0f);
        v[i].pos[1] = y + (i >= 2 ? 40.0f : 0.0f);
        v[i].pos[2] = 0.5f * ZM; v[i].pos[3] = 1.0f;
        v[i].d0[0] = v[i].d0[3] = 1.0f;
    }
}

static int draw_flat(VkrContext *c, const VkrVertex *v)
{
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    VkrDrawState st;
    memset(&st, 0, sizeof st);
    st.depth_func = 0x207; st.write_mask = 0xF;
    return vkr_draw(c, v, 4, idx, 6, &st);
}

static void clear(VkrContext *c)
{
    const float black[4] = {0, 0, 0, 1};
    vkr_set_scissor(c, 0, 0, W, H);
    vkr_clear(c, black, 1, 1.0f);
}

typedef struct { uint32_t w, h; uint8_t *px; } Shot;

static int shot(VkrContext *c, Shot *s)
{
    int slot = vkr_flip_submit(c);
    const uint8_t *full;
    if (slot < 0 || !vkr_frame_pixels(c, slot) || !(full = vkr_frame_pixels_full(c, slot, &s->w, &s->h)))
        return 0;
    s->px = (uint8_t *)realloc(s->px, (size_t)s->w * s->h * 4);
    memcpy(s->px, full, (size_t)s->w * s->h * 4);
    vkr_frame_release(c, slot);
    return 1;
}

/* the left edge of what is brighter than half in channel ch (BGRA) on guest row y, in guest pixels */
static float left(const Shot *s, int ch, int y)
{
    uint32_t x, row = (uint32_t)(((float)y + 0.5f) * (float)s->h / H);
    for (x = 0; x < s->w; x++)
        if (s->px[((size_t)row * s->w + x) * 4 + ch] > 127)
            return (float)x * W / (float)s->w;
    return -1.0f;
}

/* The effect of On Tour's boost: a 32 x 32 target is drawn, shown over the
 * left half of the screen, drawn again and shown over the right half. An image
 * between shows both as the frame does. The passes over the screen have
 * w = 0. */
static void share_target(VkrContext *c)
{
    enum { KEY = 0x832FF480 };
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    static const float red[4] = {0, 0, 1, 1}, green[4] = {0, 1, 0, 1};      /* RGBA or BGRA: only told apart */
    static Shot b, m;
    uint64_t id[2];
    int half, i, y;
    vkr_hf_extra(c, 0, 1);
    vkr_hf_capture(c, 1);
    clear(c);
    for (half = 0; half < 2; half++) {
        VkrDrawState st;
        VkrVertex v[4];
        CHECK(vkr_offscreen_use(c, KEY, 32, 32, 4.0f, ZM));
        if (!half) vkr_clear(c, red, 1, 1.0f);
        else {      /* only its left part: the rest is what was there */
            vkr_set_scissor(c, 0, 0, 16, 32);
            vkr_clear(c, green, 1, 1.0f);
        }
        vkr_offscreen_done(c);
        memset(&st, 0, sizeof st);
        st.depth_func = 0x207; st.write_mask = 0xF;
        st.u.stage_program = 1;
        st.u.tex_scale[0][0] = st.u.tex_scale[0][1] = 1.0f;
        st.addr_u[0] = st.addr_v[0] = 3;
        CHECK((st.tex[0] = vkr_offscreen_tex(c, KEY, 32, 32, 0x06)) != NULL);
        id[half] = vkr_tex_id(st.tex[0]);
        memset(v, 0, sizeof v);
        for (i = 0; i < 4; i++) {
            v[i].pos[0] = (i == 1 || i == 2 ? 320.0f : 0.0f) + 320.0f * (float)half;
            v[i].pos[1] = i >= 2 ? 480.0f : 0.0f;
            v[i].tex[0][0] = i == 1 || i == 2 ? 1.0f : 0.0f;
            v[i].tex[0][1] = i >= 2 ? 1.0f : 0.0f;
            v[i].tex[0][3] = 1.0f;
            v[i].d0[0] = v[i].d0[1] = v[i].d0[2] = v[i].d0[3] = 1.0f;
        }
        CHECK(vkr_draw(c, v, 4, idx, 6, &st));
    }
    CHECK(id[0] == id[1]);      /* one target to the pairing, two images */
    vkr_hf_extra(c, 0, 1);
    CHECK(shot(c, &b));
    CHECK(vkr_hf_pairs_begin(c));
    CHECK(vkr_hf_replay(c, 0.5f));
    CHECK(shot(c, &m));
    y = H / 2;
#define AT(s, x) ((s).px + ((size_t)((uint32_t)y * (s).h / H) * (s).w + (uint32_t)(x) * (s).w / W) * 4)
    CHECK(AT(b, 100)[1] < 64 && AT(b, 100)[0] + AT(b, 100)[2] > 192);       /* red, all of the left half */
    CHECK(AT(b, 400)[1] > 192 && AT(b, 560)[1] < 64);                       /* green over red */
    CHECK(!memcmp(b.px, m.px, (size_t)b.w * b.h * 4));
#undef AT
    vkr_hf_extra(c, 0, 0);
    vkr_hf_capture(c, 0);
}

static int near(float a, float b) { return a > b - 0.75f && a < b + 0.75f; }

/* A picture over the guest rectangle at (0, y0), w x h. */
static int picture(VkrContext *c, VkrTex *tex, float y0, float w, float h)
{
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    VkrDrawState st;
    VkrVertex v[4];
    int i;
    memset(&st, 0, sizeof st);
    memset(v, 0, sizeof v);
    st.depth_func = 0x207; st.write_mask = 0xF;
    st.u.stage_program = 1;
    st.u.tex_scale[0][0] = st.u.tex_scale[0][1] = 1.0f;
    st.addr_u[0] = st.addr_v[0] = 3;
    st.tex[0] = tex;
    for (i = 0; i < 4; i++) {
        v[i].pos[0] = i == 1 || i == 2 ? w : 0.0f;
        v[i].pos[1] = y0 + (i >= 2 ? h : 0.0f);
        v[i].tex[0][0] = i == 1 || i == 2 ? 1.0f : 0.0f;
        v[i].tex[0][1] = i >= 2 ? 1.0f : 0.0f;
        v[i].tex[0][3] = 1.0f;
        v[i].d0[0] = v[i].d0[1] = v[i].d0[2] = v[i].d0[3] = 1.0f;
    }
    return tex && vkr_draw(c, v, 4, idx, 6, &st);
}

/* The boost blur samples the screen: it has what is drawn before it, not the
 * HUD that comes after, nor anything of an earlier frame. */
static void sample_screen(VkrContext *c)
{
    enum { KEY = 0x83300000 };
    static Shot b, m;
    VkrVertex scene[4], before[4], hud[4];
    VkrTex *first, *second;
    uint32_t at;
    int i, red, blue;
    flat(scene, 100, 40);
    flat(before, 60, 40);
    flat(hud, 400, 40);
    for (i = 0; i < 4; i++) {
        hud[i].d0[0] = 0.0f; hud[i].d0[2] = 1.0f;
    }
    vkr_hf_extra(c, 0, 1);
    vkr_hf_capture(c, 1);
    clear(c);
    CHECK(draw_flat(c, scene));
    at = vkr_hf_last_flat(c);
    CHECK(vkr_offscreen_use(c, KEY, 128, 128, 4.0f, ZM));
    CHECK((first = vkr_screen_tex(c, 1)) != NULL);
    CHECK(picture(c, first, 0.0f, 128.0f, 128.0f));
    CHECK(vkr_screen_tex(c, 1) == first);                   /* nothing drawn since: the same one */
    vkr_offscreen_done(c);
    CHECK(draw_flat(c, hud));
    CHECK(picture(c, vkr_offscreen_tex(c, KEY, 128, 128, 0x06), 160.0f, 640.0f, 160.0f));
    CHECK((second = vkr_screen_tex(c, 1)) != NULL && second != first);
    CHECK(picture(c, second, 320.0f, 640.0f, 160.0f));      /* and one with the HUD */
    CHECK(shot(c, &b));
    CHECK(vkr_hf_pairs_begin(c));
    CHECK(vkr_hf_replay(c, 0.5f));
    CHECK(shot(c, &m));
    red = 2; blue = 0;                                      /* BGRA */
    CHECK(near(left(&b, red, 180), 100) && near(left(&b, blue, 60), 400));
    CHECK(left(&b, blue, 180) < 0.0f);
    CHECK(near(left(&b, red, 340), 100) && near(left(&b, blue, 340), 400));
    CHECK(!memcmp(b.px, m.px, (size_t)b.w * b.h * 4));
    /* An image between, with the scene on its way: a picture put back on the
     * screen itself is of that image, the blur's is the frame's. */
    CHECK(vkr_hf_prev_flat(c, at, scene, before, 4));
    CHECK(vkr_hf_replay(c, 0.5f));
    CHECK(shot(c, &m));
    CHECK(near(left(&m, red, 60), 80) && near(left(&m, red, 180), 100));
    CHECK(near(left(&m, red, 340), 80) && near(left(&m, blue, 340), 400));
    vkr_hf_extra(c, 0, 0);
    vkr_hf_capture(c, 0);
}

static void run(int msaa)
{
    static Draw p, q, still;
    static Shot a, b, m, r, again;
    static const float ts[3] = {0.25f, 0.5f, 0.75f};
    char v[8];
    VkrContext *c;
    VkrVertex mp[4], mq[4], mt[4];
    uint32_t moon;
    int i, k, moved, fixed;

    snprintf(v, sizeof v, "%d", msaa);
    setenv("RECOMP_MSAA", v, 1);
    if (!(c = vkr_create()) || !vkr_set_target(c, W, H, ZM)) {
        if (!c) exit(77);
        CHECK(!"target");
        return;
    }
    vkr_want_full(c, 1);
    for (k = 0; k < 3; k++) {            /* three game frames: both captures, and one again */
        square(&p, 100, 100, 0, 0, 1);
        square(&q, 200, 100, 0, 0, 1);      /* moved 100 to the right */
        square(&still, 400, 300, 0, 1, 0);
        flat(mp, 500, 20);
        flat(mq, 540, 60);                  /* moved 40 right and down */
        vkr_hf_capture(c, 1);
        clear(c);
        CHECK(draw_flat(c, mp));
        CHECK(draw(c, &p));
        CHECK(draw(c, &still));
        vkr_hf_extra(c, 0, 1);
        CHECK(shot(c, &a));

        vkr_hf_capture(c, 1);
        clear(c);
        CHECK(draw_flat(c, mq)); moon = vkr_hf_last_flat(c);
        CHECK(draw(c, &q)); moved = vkr_hf_last(c);
        CHECK(draw(c, &still)); fixed = vkr_hf_last(c);
        CHECK(moved == 0 && fixed == 1 && moon);
        CHECK(shot(c, &b));
        CHECK(near(left(&a, 0, 120), 100) && near(left(&b, 0, 120), 200));
        CHECK(near(left(&a, 2, 40), 500) && near(left(&b, 2, 80), 540));

        CHECK(vkr_hf_pairs_begin(c));
        CHECK(vkr_hf_prev(c, moved, &p.in[0][0], sizeof p.in, p.k));   /* `still` gets none */
        CHECK(vkr_hf_prev_flat(c, moon, mq, mp, 4));
        for (i = 0; i < 3; i++) {
            CHECK(vkr_hf_replay(c, ts[i]));
            CHECK(shot(c, &m));
            CHECK(near(left(&m, 0, 120), 100 + 100 * ts[i]));
            CHECK(near(left(&m, 1, 320), 400));
            CHECK(near(left(&m, 2, 59), 500 + 40 * ts[i]));     /* on row 59 all the way */
            CHECK(memcmp(m.px, b.px, (size_t)m.w * m.h * 4));

            /* the same image, drawn again */
            clear(c);
            vkr_flat_at(mt, mq, mp, 4, ts[i]);
            CHECK(draw_flat(c, mt));
            vkr_hf_blend(c, &p.in[0][0], p.k, ts[i]);
            CHECK(draw(c, &q));
            vkr_hf_blend(c, NULL, NULL, 0.0f);
            CHECK(draw(c, &still));
            CHECK(shot(c, &r));
            CHECK(!memcmp(m.px, r.px, (size_t)m.w * m.h * 4));
        }
        vkr_hf_extra(c, 0, 0);
        vkr_hf_capture(c, 0);
        clear(c);                           /* and the game's next frame is its own */
        CHECK(draw_flat(c, mq));
        CHECK(!vkr_hf_last_flat(c));
        CHECK(draw(c, &q));
        CHECK(draw(c, &still));
        CHECK(shot(c, &again));
        CHECK(!memcmp(again.px, b.px, (size_t)b.w * b.h * 4));
    }
    for (k = 0; k < 3; k++)
        share_target(c);
    for (k = 0; k < 3; k++)
        sample_screen(c);
    /* as in the game: the images go to the window only, in slots of their own */
    vkr_want_full(c, 0);
    for (k = 0; k < 4; k++) {
        int slot[4];
        vkr_hf_capture(c, 1);
        clear(c);
        CHECK(draw_flat(c, mq)); moon = vkr_hf_last_flat(c);
        CHECK(draw(c, &q)); moved = vkr_hf_last(c);
        CHECK(draw(c, &still));
        vkr_hf_extra(c, 0, 1);
        slot[3] = vkr_flip_submit(c);
        CHECK(vkr_hf_pairs_begin(c) && vkr_hf_prev(c, moved, &p.in[0][0], sizeof p.in, p.k));
        CHECK(vkr_hf_prev_flat(c, moon, mq, mp, 4));
        for (i = 0; i < 3; i++) {
            if (!vkr_hf_replay(c, ts[i])) {     /* no use going on: a slot would never come free */
                fprintf(stderr, "FAIL line %d: no replay\n", __LINE__);
                exit(1);
            }
            vkr_hf_extra(c, 1, 1);
            slot[i] = vkr_flip_submit(c);
            CHECK(slot[i] >= 0 && slot[i] != slot[3]);
        }
        for (i = 3; i >= 0; i--) {          /* the flip thread's part */
            CHECK(vkr_frame_pixels(c, slot[i]) || i < 3);
            vkr_frame_release(c, slot[i]);
        }
    }
    vkr_hf_extra(c, 0, 0);
    vkr_hf_capture(c, 0);
    vkr_want_full(c, 1);
    clear(c);
    CHECK(draw_flat(c, mq));
    CHECK(draw(c, &q));
    CHECK(draw(c, &still));
    CHECK(shot(c, &again));
    CHECK(!memcmp(again.px, b.px, (size_t)b.w * b.h * 4));
    vkr_destroy(c);
    printf("MSAA %d: %s\n", msaa, fails ? "FAIL" : "ok");
}

int main(void)
{
    /* settings of the player's own that change the picture or keep a frame from being replayed */
    unsetenv("RECOMP_ASPECT"); unsetenv("RECOMP_CRT"); unsetenv("RECOMP_INK"); unsetenv("RECOMP_VKR_GPUPROF");
    setenv("RECOMP_RES", "720", 1);
    run(0);
    run(4);
    return fails ? 1 : 0;
}
