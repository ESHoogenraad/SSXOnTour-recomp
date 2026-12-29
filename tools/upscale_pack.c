/* Helpers for upscale_pack.py: RefPack, textures decoded exactly as the renderer does it, their key
 * (hdtex_key in src/vk/vkr_hdtex.c) and PNG row filters. The tool compiles this file by itself. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "d3d8_swizzle.h"      /* the toolkit, src/d3d */
#ifdef _WIN32
#define X __declspec(dllexport)
#else
#define X
#endif
/* returns the unpacked size, or -1; *used = packed bytes read */
X int64_t refpack(const uint8_t *d, int64_t len, uint8_t *o, int64_t cap, int64_t *used)
{
    int64_t p = 2, n = 0, size = 0; int k, nb = d[0] & 0x80 ? 4 : 3;
    if (len < 10 || d[1] != 0xFB) return -1;
    if (d[0] & 1) p += nb;
    for (k = 0; k < nb; k++) size = size << 8 | d[p++];
    if (!o) return size;
    if (size > cap) return -1;
    for (;;) {
        int a, l, c = 0; int64_t f = 0;
        if (p >= len) return -1;
        a = d[p];
        if (p + 4 > len && a < 0xE0) return -1;
        if (a < 0x80) { l = a & 3; c = ((a & 0x1C) >> 2) + 3; f = ((a & 0x60) << 3) + d[p + 1] + 1; p += 2; }
        else if (a < 0xC0) { l = d[p + 1] >> 6; c = (a & 0x3F) + 4; f = ((d[p + 1] & 0x3F) << 8) + d[p + 2] + 1; p += 3; }
        else if (a < 0xE0) { l = a & 3; c = ((a & 0xC) << 6) + d[p + 3] + 5; f = ((a & 0x10) << 12) + (d[p + 1] << 8) + d[p + 2] + 1; p += 4; }
        else if (a < 0xFC) { l = ((a & 0x1F) << 2) + 4; p++; }
        else { l = a & 3; p++; }
        if (p + l > len || n + l + c > size || (c && f > n + l)) return -1;
        memcpy(o + n, d + p, l); n += l; p += l;
        while (c--) { o[n] = o[n - f]; n++; }
        if (a >= 0xFC) break;
    }
    *used = p;
    return n == size ? n : -1;
}
/* fmt: 0x0C/0x0E/0x0F DXT, 1 P8, 2 565, 3 A8R8G8B8, 4 4444, 5 1555; swz: Morton order */
X void decode(const uint8_t *s, int fmt, int swz, uint32_t w, uint32_t h, const uint32_t *pal, uint32_t *o)
{
    uint32_t x, y, mx = 0, my = 0, t;
    if (swz) xbox_swizzle_masks(w, h, &mx, &my);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++, o++) {
        size_t i = swz ? (swizzle_deposit(x, mx) | swizzle_deposit(y, my)) : (size_t)y * w + x;
        switch (fmt) {
        case 1: *o = pal[s[i]]; break;
        case 2: t = ((const uint16_t *)s)[i]; *o = 0xFF000000u | d3d8_expand_channel(t >> 11 & 31, 5) << 16 | d3d8_expand_channel(t >> 5 & 63, 6) << 8 | d3d8_expand_channel(t & 31, 5); break;
        case 3: *o = ((const uint32_t *)s)[i]; break;
        case 4: t = ((const uint16_t *)s)[i]; *o = d3d8_expand_channel(t >> 12, 4) << 24 | d3d8_expand_channel(t >> 8 & 15, 4) << 16 | d3d8_expand_channel(t >> 4 & 15, 4) << 8 | d3d8_expand_channel(t & 15, 4); break;
        case 5: t = ((const uint16_t *)s)[i]; *o = (t & 0x8000 ? 0xFF000000u : 0) | d3d8_expand_channel(t >> 10 & 31, 5) << 16 | d3d8_expand_channel(t >> 5 & 31, 5) << 8 | d3d8_expand_channel(t & 31, 5); break;
        default: d3d8_dxt_decode_texel(s, fmt, x, y, w, o);
        }
    }
}
/* same as hdtex_key in src/vk/vkr_hdtex.c */
X uint64_t texkey(const uint32_t *px, uint32_t w, uint32_t h)
{
    uint64_t k = 1469598103934665603ull; size_t i, n = (size_t)w * h;
    for (i = 0; i < n; i++) k = (k ^ px[i]) * 1099511628211ull;
    k ^= ((uint64_t)w << 40) ^ ((uint64_t)h << 20);
    return k ? k : 1;
}
/* undo PNG row filters in place: s = (1 + w*c) bytes per row, o = pixels */
X int unpng(const uint8_t *s, int w, int h, int c, uint8_t *o)
{
    int y, i, n = w * c;
    for (y = 0; y < h; y++, s += n + 1, o += n) {
        int f = s[0]; const uint8_t *up = y ? o - n : 0;
        if (f > 4) return 0;
        for (i = 0; i < n; i++) {
            int a = i >= c ? o[i - c] : 0, b = up ? up[i] : 0, d = up && i >= c ? up[i - c] : 0, p = 0;
            if (f == 1) p = a; else if (f == 2) p = b; else if (f == 3) p = (a + b) >> 1;
            else if (f == 4) { int q = a + b - d, x = abs(q - a), z = abs(q - b), v = abs(q - d); p = x <= z && x <= v ? a : z <= v ? b : d; }
            o[i] = (uint8_t)(s[i + 1] + p);
        }
    }
    return 1;
}
