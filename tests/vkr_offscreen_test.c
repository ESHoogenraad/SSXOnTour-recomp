/* The offscreen GPU targets over a long session (vkr_offscreen_use): every
 * event brings new ones, so old ones have to make room. And the picture of
 * the screen that a draw gets to sample (vkr_screen_tex). Needs a Vulkan GPU;
 * without one the test is skipped (77). */
#include "../src/vk/vkr.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, n) do { if (!(c)) { printf("FAIL %s:%d target %d: %s\n", __FILE__, __LINE__, n, #c); fails++; } } while (0)

static int draw_into(VkrContext *c, uint32_t key, uint32_t size)
{
    static const float grey[4] = {0.5f, 0.5f, 0.5f, 1.0f};
    if (!vkr_offscreen_use(c, key, size, size, 4.0f, 16777215.0f))
        return 0;
    vkr_clear(c, grey, 1, 1.0f);
    vkr_offscreen_done(c);
    return vkr_offscreen_tex(c, key) != NULL;
}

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
        CHECK(quad(c, vkr_offscreen_tex(c, 0x82200000), 0, 160, 640, 160, 1, 1, 1), i);
        CHECK((second = vkr_screen_tex(c, 1)) != NULL && second != first, i);
        CHECK(second && quad(c, second, 0, 320, 640, 160, 1, 1, 1), i);     /* and one with the HUD */
        CHECK(vkr_read_back(c, px), i);
        CHECK(AT(120, 60, 2) > 200 && AT(420, 60, 0) > 200, i);
        CHECK(AT(120, 180, 2) > 200 && AT(420, 180, 0) < 50, i);
        CHECK(AT(120, 340, 2) > 200 && AT(420, 340, 0) > 200, i);
    }
#undef AT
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
        CHECK(vkr_offscreen_tex(c, SHOWN) != NULL, i);              /* drawn once, shown every frame */
        if (i < 40 || i % 5 == 0)                                   /* every frame, then now and then */
            CHECK(draw_into(c, 0x83000000u + (uint32_t)i * 0x40000u, i & 1 ? 256 : 128), i);
        CHECK(vkr_offscreen_tex(c, KEPT) != NULL, i);
        slot = vkr_flip_submit(c);
        CHECK(slot >= 0 && vkr_frame_pixels(c, slot), i);
        if (slot >= 0)
            vkr_frame_release(c, slot);
    }
    sample_screen(c);
    vkr_destroy(c);
    if (!fails)
        printf("vkr_offscreen: all checks passed\n");
    return fails != 0;
}
