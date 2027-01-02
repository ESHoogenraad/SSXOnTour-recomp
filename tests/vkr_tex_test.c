/* Textures over a long session: most change every frame, so old ones are taken
 * out of the cache and their images filled again (vkr.c, tex_reuse). What is
 * drawn has to be the new picture, and one shown every frame has to stay.
 * Needs a Vulkan GPU; without one the test is skipped (77). */
#include "../src/vk/vkr.h"
#include <stdio.h>
#include <string.h>

enum { W = 64, H = 64 };
static int fails;
static uint32_t px[256 * 256];

static uint32_t colour(uint32_t n)
{
    return 0xFF000000u | (n * 2654435761u >> 8);
}

static VkrTex *make(VkrContext *c, uint64_t key, uint32_t n)
{
    static const uint32_t size[4] = {16, 64, 32, 256};
    uint32_t i, w = size[n & 3], h = size[(n >> 2) & 3];
    VkrTex *t = vkr_tex_find(c, key);
    for (i = 0; !t && i < w * h; i++)
        px[i] = colour(n);
    return t ? t : vkr_tex_create_ex(c, key, w, h, px, n & 1);
}

static void show(VkrContext *c, VkrTex *t, float x)
{
    static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
    VkrVertex v[4];
    VkrDrawState st;
    int i;
    memset(v, 0, sizeof v);
    memset(&st, 0, sizeof st);
    for (i = 0; i < 4; i++) {
        v[i].pos[0] = x + (i == 1 || i == 2 ? 32.0f : 0.0f);
        v[i].pos[1] = i >= 2 ? 64.0f : 0.0f;
        v[i].pos[3] = 1.0f;
        v[i].d0[0] = v[i].d0[1] = v[i].d0[2] = v[i].d0[3] = 1.0f;
        v[i].tex[0][0] = i == 1 || i == 2 ? 1.0f : 0.0f;
        v[i].tex[0][1] = i >= 2 ? 1.0f : 0.0f;
        v[i].tex[0][3] = 1.0f;
    }
    st.depth_func = 0x207; st.write_mask = 0xF;
    st.tex[0] = t; st.addr_u[0] = st.addr_v[0] = 3;
    st.u.stage_program = 1;
    st.u.tex_scale[0][0] = st.u.tex_scale[0][1] = 1.0f;
    vkr_draw(c, v, 4, idx, 6, &st);
}

int main(void)
{
    static const float black[4] = {0, 0, 0, 1};
    VkrContext *c = vkr_create();
    uint32_t n = 0, frame, k;
    if (!c || !vkr_set_target(c, W, H, 16777215.0f)) {
        printf("vkr_tex: no Vulkan GPU, skipped\n");
        return 77;
    }
    for (frame = 0; frame < 1500 && fails < 10; frame++) {
        uint32_t burst = frame % 400 == 399 ? 200 : 1 + frame % 2;
        const uint8_t *out;
        int slot;
        vkr_clear(c, black, 1, 1.0f);
        for (k = 0; k < burst; k++)
            show(c, make(c, 0x100000u + ++n, n), 0.0f);
        show(c, make(c, 0x7E57, 5), 32.0f);
        if ((slot = vkr_flip_submit(c)) < 0 || !(out = vkr_frame_pixels(c, slot))) {
            printf("FAIL frame %u: no picture\n", frame);
            return 1;
        }
        for (k = 0; k < 2; k++) {
            uint32_t got, want = colour(k ? 5 : n);
            memcpy(&got, out + (32 * W + 16 + 32 * k) * 4, 4);
            if ((got ^ want) & 0xFFFFFFu) {
                printf("FAIL frame %u, texture %u: %08X, not %08X\n", frame, k ? 5 : n, got, want);
                fails++;
            }
        }
        vkr_frame_release(c, slot);
    }
    vkr_destroy(c);
    if (!fails)
        printf("vkr_tex: all checks passed\n");
    return fails != 0;
}
