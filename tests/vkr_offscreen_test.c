/* The offscreen GPU targets over a long session (vkr_offscreen_use): every
 * event brings new ones, so old ones have to make room. And the picture of
 * the screen that a draw gets to sample (vkr_screen_tex), also through On Tour's
 * colour correction. Needs a Vulkan GPU;
 * without one the test is skipped (77). */
#include "../src/vk/vkr.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, n) do { if (!(c)) { printf("FAIL %s:%d target %d: %s\n", __FILE__, __LINE__, n, #c); fails++; } } while (0)

enum { A4R4G4B4 = 0x04, A8R8G8B8 = 0x06, X8R8G8B8 = 0x07 };    /* NV097 colour formats */

static int draw_into(VkrContext *c, uint32_t key, uint32_t size)
{
    static const float grey[4] = {0.5f, 0.5f, 0.5f, 1.0f};
    if (!vkr_offscreen_use(c, key, size, size, 4.0f, 16777215.0f))
        return 0;
    vkr_clear(c, grey, 1, 1.0f);
    vkr_offscreen_done(c);
    return vkr_offscreen_tex(c, key, size, size, A8R8G8B8) != NULL;
}

static float s_soft = -1;    /* 0 or more: through a combiner, as the game draws a rider's shadow; softened over this part of the map */

/* A square of 40 x 40 in one colour (tex NULL), or a picture over w x h. */
static int quad(VkrContext *c, VkrTex *tex, float x, float y, float w, float h, float r, float g, float b)
{
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    VkrDrawState st;
    VkrVertex v[4];
    int i;
    memset(&st, 0, sizeof st);
    memset(v, 0, sizeof v);
    st.depth_func = 0x207; st.write_mask = 0xF;
    if (tex) {
        st.tex[0] = tex;
        st.u.stage_program = 1;
        st.u.tex_scale[0][0] = st.u.tex_scale[0][1] = 1.0f;
        if (s_soft >= 0.0f) {
            st.u.rc_seen = 1; st.u.control = 1;
            st.u.color_icw[0] = 0x08010000; st.u.factor0[0] = 0xFFFFFFFF; st.u.color_ocw[0] = 0xC00;
            st.u.tex_scale[0][2] = s_soft > 0.0f ? 2.0f : 0.0f; st.u.tex_scale[0][3] = s_soft;
        }
        st.addr_u[0] = st.addr_v[0] = 3;
    }
    for (i = 0; i < 4; i++) {
        int right = i == 1 || i == 2, low = i >= 2;
        v[i].pos[0] = x + (right ? w : 0.0f); v[i].pos[1] = y + (low ? h : 0.0f);
        v[i].pos[2] = 1.0f; v[i].pos[3] = 1.0f;
        v[i].tex[0][0] = (float)right; v[i].tex[0][1] = (float)low; v[i].tex[0][3] = 1.0f;
        v[i].d0[0] = r; v[i].d0[1] = g; v[i].d0[2] = b; v[i].d0[3] = 1.0f;
    }
    return vkr_draw(c, v, 4, idx, 6, &st);
}

/* The boost blur samples the screen: it has what is drawn before it, not the
 * HUD that comes after, nor anything of an earlier frame. */
static void sample_screen(VkrContext *c)
{
    static const float black[4] = {0, 0, 0, 1};
    static uint8_t px[640 * 480 * 4];
    VkrTex *first, *second;
    int i;
#define AT(x, y, ch) (px[((y) * 640 + (x)) * 4 + (ch)])     /* BGRA */
    for (i = 0; i < 4; i++) {
        vkr_set_scissor(c, 0, 0, 640, 480);
        vkr_clear(c, black, 1, 1.0f);
        CHECK(quad(c, NULL, 100, 40, 40, 40, 1, 0, 0), i);
        CHECK(vkr_offscreen_use(c, 0x82200000, 128, 128, 4.0f, 16777215.0f), i);
        CHECK((first = vkr_screen_tex(c, 1)) != NULL, i);
        CHECK(first && quad(c, first, 0, 0, 128, 128, 1, 1, 1), i);
        CHECK(vkr_screen_tex(c, 1) == first, i);                    /* nothing drawn since: the same one */
        vkr_offscreen_done(c);
        CHECK(quad(c, NULL, 400, 40, 40, 40, 0, 0, 1), i);          /* the HUD */
        CHECK(quad(c, vkr_offscreen_tex(c, 0x82200000, 128, 128, A8R8G8B8), 0, 160, 640, 160, 1, 1, 1), i);
        CHECK((second = vkr_screen_tex(c, 1)) != NULL && second != first, i);
        CHECK(second && quad(c, second, 0, 320, 640, 160, 1, 1, 1), i);     /* and one with the HUD */
        CHECK(vkr_read_back(c, px), i);
        CHECK(AT(120, 60, 2) > 200 && AT(420, 60, 0) > 200, i);
        CHECK(AT(120, 180, 2) > 200 && AT(420, 180, 0) < 50, i);
        CHECK(AT(120, 340, 2) > 200 && AT(420, 340, 0) > 200, i);
    }
#undef AT
}

/* The colour correction of a monster trick: the screen's red, green and blue
 * each looked up in a table (stages 1 to 3, DEPENDENT_AR and DEPENDENT_GB on
 * stage 0) and put back over it. The rows of thin lines before it: the picture
 * put back is as sharp as the one it was taken of. */
static void colour_correction(VkrContext *c)
{
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    static const float grey[4] = {128 / 255.0f, 64 / 255.0f, 1.0f, 1.0f};
    static uint8_t px[640 * 480 * 4];
    static uint32_t green[256], redblue[256];
    VkrDrawState st;
    VkrVertex v[4];
    int i;
    for (i = 0; i < 256; i++) {             /* half as bright; blue: a quarter */
        green[i] = 0xFF000000u | (uint32_t)(i / 2) << 8;
        redblue[i] = 0xFF000000u | (uint32_t)(i / 2) << 16 | (uint32_t)(i / 4);
    }
    vkr_set_scissor(c, 0, 0, 640, 480);
    vkr_clear(c, grey, 1, 1.0f);
    for (i = 0; i < 20; i++)
        CHECK(quad(c, NULL, 100, 100 + (float)i * 2, 40, 1, 1, 1, 1), i);
    memset(&st, 0, sizeof st);
    memset(v, 0, sizeof v);
    st.depth_func = 0x207; st.write_mask = 0x7;
    st.u.stage_program = 0x841E1; st.u.rc_seen = 1;
    st.u.control = 0x11002;                 /* two combiner stages, each its own constants */
    st.u.color_icw[0] = 0x09010A02;         /* r0 = red's * red + green's * green */
    st.u.factor0[0] = 0xFFFF0000; st.u.factor1[0] = 0xFF00FF00;
    st.u.color_icw[1] = 0x0C200B01;         /* r0 = r0 + blue's * blue */
    st.u.factor0[1] = 0xFF0000FF;
    st.u.color_ocw[0] = st.u.color_ocw[1] = 0xC00;
    st.tex[0] = vkr_screen_tex(c, 1); st.linear[0] = 1;
    st.tex[1] = st.tex[3] = vkr_tex_create_ex(c, 0x7AB1E1, 1, 256, redblue, 1);
    st.tex[2] = vkr_tex_create_ex(c, 0x7AB1E2, 256, 1, green, 1);
    CHECK(st.tex[0] && st.tex[1] && st.tex[2], 0);
    for (i = 0; i < 4; i++) {
        st.u.tex_scale[i][0] = st.u.tex_scale[i][1] = 1.0f;
        st.addr_u[i] = st.addr_v[i] = i ? 1 : 3;        /* wrap: white must not come round to black */
        v[i].pos[0] = i == 1 || i == 2 ? 640.0f : 0.0f; v[i].pos[1] = i >= 2 ? 480.0f : 0.0f;
        v[i].pos[2] = v[i].pos[3] = 1.0f;
        v[i].tex[0][0] = v[i].pos[0] / 640.0f; v[i].tex[0][1] = v[i].pos[1] / 480.0f; v[i].tex[0][3] = 1.0f;
    }
    CHECK(vkr_draw(c, v, 4, idx, 6, &st), 0);
    CHECK(vkr_read_back(c, px), 0);
#define NEAR(v, w) ((v) >= (w) - 16 && (v) <= (w) + 16)        /* llvmpipe filters coarsely */
#define IS(x, y, r, g, b) (NEAR(px[((y) * 640 + (x)) * 4 + 2], r) && NEAR(px[((y) * 640 + (x)) * 4 + 1], g) \
                           && NEAR(px[((y) * 640 + (x)) * 4], b))
    CHECK(IS(300, 300, 64, 32, 63), 0);
    for (i = 0; i < 38; i += 2) {
        CHECK(IS(120, 100 + i, 127, 127, 63), i);
        CHECK(IS(120, 101 + i, 64, 32, 63), i);
    }
#undef IS
#undef NEAR
}

/* A rider's shadow with soft edges: the edge spreads to both sides, the middle and the far side stay. */
static void soft_shadow(VkrContext *c)
{
    static const float black[4] = {0, 0, 0, 1};
    static uint8_t px[640 * 480 * 4];
    int i;
#define RED(x) (px[(200 * 640 + (x)) * 4 + 2])
    for (i = 0; i < 2; i++) {                                       /* hard, soft */
        vkr_set_scissor(c, 0, 0, 640, 480);
        vkr_clear(c, black, 1, 1.0f);
        CHECK(vkr_offscreen_use(c, 0x82300000, 128, 128, 4.0f, 16777215.0f), i);
        vkr_clear(c, black, 1, 1.0f);
        CHECK(quad(c, NULL, 0, 0, 64, 128, 1, 0, 0), i);
        vkr_offscreen_done(c);
        s_soft = i ? 2.0f / 128.0f : 0.0f;
        CHECK(quad(c, vkr_offscreen_tex(c, 0x82300000, 128, 128, A8R8G8B8), 0, 0, 384, 384, 1, 1, 1), i);    /* the edge is at 192 */
        s_soft = -1;
        CHECK(vkr_read_back(c, px), i);
        CHECK(RED(100) > 250 && RED(184) > 250 && RED(200) < 5 && RED(300) < 5, i);
        CHECK(i ? RED(189) < 240 && RED(189) > 140 && RED(195) > 15 && RED(195) < 115
                : RED(189) > 250 && RED(195) < 5, i);
    }
#undef RED
}

/* After a race its shadow maps' memory holds other textures: a menu font at
 * the address of one was drawn as the old shadow map, so its text was gone. */
static void reused_address(VkrContext *c)
{
    enum { MAP = 0x823AEF00 };
    CHECK(draw_into(c, MAP, 128), 0);
    CHECK(vkr_offscreen_tex(c, MAP, 128, 128, X8R8G8B8) != NULL, 0);
    CHECK(vkr_offscreen_tex(c, MAP, 256, 256, A4R4G4B4) == NULL, 0);    /* the font */
    CHECK(vkr_offscreen_tex(c, MAP, 256, 128, A8R8G8B8) == NULL, 0);
    CHECK(vkr_offscreen_tex(c, MAP, 128, 256, A8R8G8B8) == NULL, 0);
    CHECK(vkr_offscreen_tex(c, MAP, 128, 128, A4R4G4B4) == NULL, 0);
    CHECK(draw_into(c, MAP, 256), 0);                   /* a target of another size there */
    CHECK(vkr_offscreen_tex(c, MAP, 256, 256, A8R8G8B8) != vkr_offscreen_tex(c, MAP, 128, 128, A8R8G8B8), 0);
}

/* A submit that times out: what its frame put into images is not there, so
 * none of it is found again, and the next frame is whole. */
static void dropped_submit(VkrContext *c)
{
    extern int vkr_test_drop;
    enum { MAP = 0x82400000 };
    static const float black[4] = {0, 0, 0, 1};
    static uint8_t px[640 * 480 * 4];
    static uint32_t blue[64 * 64];
    int i, slot;
    for (i = 0; i < 64 * 64; i++)
        blue[i] = 0xFF0000FFu;
    for (i = 0; i < 10; i++) {
        uint64_t key = 0xD0000u + (uint64_t)i;
        uint32_t gen = vkr_tex_generation(c);
        VkrTex *t;
        vkr_test_drop = i & 1 ? 0 : 1;                              /* every other submit */
        vkr_set_scissor(c, 0, 0, 640, 480);
        vkr_clear(c, black, 1, 1.0f);
        CHECK(draw_into(c, MAP, 128), i);
        CHECK((t = vkr_tex_create(c, key, 64, 64, blue)) != NULL, i);
        CHECK(quad(c, t, 0, 0, 640, 480, 1, 1, 1), i);
        slot = vkr_flip_submit(c);
        if (!(i & 1)) {
            CHECK(slot < 0, i);
            CHECK(vkr_tex_find(c, key) == NULL && vkr_tex_generation(c) != gen, i);
            CHECK(vkr_offscreen_tex(c, MAP, 128, 128, A8R8G8B8) == NULL, i);
            continue;
        }
        CHECK(slot >= 0 && vkr_frame_pixels(c, slot), i);
        if (slot >= 0) {
            memcpy(px, vkr_frame_pixels(c, slot), sizeof px);
            CHECK(px[(240 * 640 + 320) * 4] > 250 && px[(240 * 640 + 320) * 4 + 2] < 5, i);
            vkr_frame_release(c, slot);
        }
        CHECK(vkr_tex_find(c, key) != NULL, i);
    }
}

int main(void)
{
    enum { KEPT = 0x82000000, SHOWN = 0x82100000 };
    VkrContext *c = vkr_create();
    int i, slot;
    if (!c || !vkr_set_target(c, 640, 480, 16777215.0f)) {
        printf("vkr_offscreen: no Vulkan GPU, skipped\n");
        return 77;
    }
    CHECK(draw_into(c, SHOWN, 256), -1);
    for (i = 0; i < 120; i++) {
        CHECK(draw_into(c, KEPT, 128), i);                          /* drawn every frame */
        CHECK(vkr_offscreen_tex(c, SHOWN, 256, 256, A8R8G8B8) != NULL, i);              /* drawn once, shown every frame */
        if (i < 40 || i % 5 == 0)                                   /* every frame, then now and then */
            CHECK(draw_into(c, 0x83000000u + (uint32_t)i * 0x40000u, i & 1 ? 256 : 128), i);
        CHECK(vkr_offscreen_tex(c, KEPT, 128, 128, A8R8G8B8) != NULL, i);
        slot = vkr_flip_submit(c);
        CHECK(slot >= 0 && vkr_frame_pixels(c, slot), i);
        if (slot >= 0)
            vkr_frame_release(c, slot);
    }
    reused_address(c);
    sample_screen(c);
    colour_correction(c);
    soft_shadow(c);
    dropped_submit(c);
    vkr_destroy(c);
    if (!fails)
        printf("vkr_offscreen: all checks passed\n");
    return fails != 0;
}
