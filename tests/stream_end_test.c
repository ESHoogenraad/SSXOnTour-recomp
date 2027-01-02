/* src/ssxot_overrides.c, sub_0021ED94: the disk thread's block scan must see a
 * request's end marker even when the loader is waiting for the guest CPU.
 * The generated body is faked with the one step that matters: publish the
 * block, unlock, then read its tag again. Guest memory is a buffer.
 *
 * sub_000DE4F0, the race's update: it makes the main loop draw after every
 * second step only, and events must draw after every one. For frame rates
 * above 60 it and the race's draw, sub_000DDEF0, tell src/hifps.c the steps. */
#include "recomp/gen/recomp_types.h"
#include "sprite_tag.h"
#include <stdio.h>
#include <string.h>

#define BASE      0x00010000u
#define BLOCK     (BASE + 0x100u)
#define END_TAG   0x6C454353u
#define FREE_TAG  0xFFFFFFFEu
#define APP_PTR   0x003E29D0u           /* the main loop's object */
#define APP       (BASE + 0x200u)
#define RACE      (BASE + 0x400u)       /* with one camera */
#define CAMS      (BASE + 0x500u)
#define CAM       (BASE + 0x600u)

static uint32_t s_ram[(APP_PTR + 4u - BASE) / 4u];
ptrdiff_t g_xbox_mem_offset;
RECOMP_TLS uint32_t g_eax, g_ecx, g_esp;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top;

void sub_0021ED94(void);
void sub_000DE4F0(void);
void sub_000DDEF0(void);

static int s_no_preempt, s_loader_waits;
void xbox_NoPreemptEnter(void) { s_no_preempt++; }
void xbox_NoPreemptLeave(void) { s_no_preempt--; }

/* Leaving the lock gives the CPU to a waiting loader, which uses the block and
 * frees it, unless the thread may not be preempted (the toolkit's rule). */
static void unlock(void)
{
    if (s_loader_waits && !s_no_preempt)
        ST32(BLOCK, FREE_TAG);
}

void sub_0021ED94_gen(void)
{
    unlock();
    g_eax = MEM32(BLOCK) == END_TAG;
}

/* The race's update as the game has it: wait for two steps before drawing. */
void sub_000DE4F0_gen(void) { ST8(APP + 0x38, 1); }

/* The order of things: a step, the draw, and what src/hifps.c is told. */
static char s_order[8];
static uint32_t s_draw_result;
static void add(char c) { size_t n = strlen(s_order); if (n + 1 < sizeof s_order) s_order[n] = c; }
static float s_far_drawn;               /* the camera's far limit while the race is drawn */
void sub_000DDEF0_gen(void) { add('d'); s_far_drawn = MEMF(CAM + 0x1c); g_eax = s_draw_result; }
void ssxot_HfStep(void) { add('s'); }
void ssxot_HfPresent(void) { add('p'); }
void ssxot_HfPresentUndo(void) { add('u'); }
int ssxot_F1Frozen(void) { return 0; }             /* the F1 menu (src/f1_menu.c) is closed */
float ssxot_DrawScale(void) { return 1.5f; }
float ssxot_LodScale(void) { return 1.0f; }

/* The rest of what ssxot_overrides.c links to; never called here. */
#define UNUSED(name) void name(void) { fprintf(stderr, "unexpected call: " #name "\n"); abort(); }
UNUSED(sub_00094560_gen) UNUSED(sub_00094680_gen) UNUSED(sub_00094EB0_gen) UNUSED(sub_00095210_gen)
UNUSED(sub_0009D060_gen) UNUSED(sub_0021E575_gen) UNUSED(sub_00221F4C_gen) UNUSED(sub_00225DEE_gen)
UNUSED(sub_00226C8E_gen) UNUSED(sub_0022CF1C_gen) UNUSED(sub_002C0886_gen) UNUSED(sub_002C2730_gen)
UNUSED(sub_002D5733_gen) UNUSED(sub_002E2AA1_gen) UNUSED(gfx_menu_register)
UNUSED(xbox_DspAckAdd) UNUSED(xbox_FramebufferSetGammaRamp)
UNUSED(xbox_Nv2aSwmHandled)
#ifndef _WIN32
UNUSED(GetTickCount)
#endif
UNUSED(sub_001D84F0_gen)
UNUSED(sub_0001F030_gen) UNUSED(sub_00063520_gen) UNUSED(sub_0015A6E0_gen) UNUSED(sub_001D9540_gen)

static int fails;

static void check_draw_every_step(void)
{
    ST32(APP_PTR, APP);
    sub_000DE4F0();
    if (MEM8(APP + 0x38)) {
        fprintf(stderr, "FAIL events draw after every second step only\n");
        fails++;
    }
}

static void check_order(const char *what, void (*call)(void), uint32_t draw_result, const char *want)
{
    memset(s_order, 0, sizeof s_order);
    s_draw_result = draw_result;
    ST32(RACE + 0x68, CAMS); ST32(CAMS, 1); ST32(CAMS + 0x28, CAM);
    MEMF(CAM + 0x1c) = 30000.0f;
    g_ecx = RACE;
    call();
    if (strcmp(s_order, want)) {
        fprintf(stderr, "FAIL %s: %s, want %s\n", what, s_order, want);
        fails++;
    }
}

static void check(const char *what, uint32_t tag, int loader_waits, uint32_t want)
{
    ST32(BLOCK, tag);
    s_loader_waits = loader_waits;
    g_eax = BASE;
    sub_0021ED94();
    if (g_eax != want) {
        fprintf(stderr, "FAIL %s: end %u, want %u\n", what, g_eax, want);
        fails++;
    }
    if (s_no_preempt != 0) {
        fprintf(stderr, "FAIL %s: the thread stays non-preemptible (%d)\n", what, s_no_preempt);
        fails++;
    }
}

/* Widescreen: the moon and the visible lists, with a guest memory of their own. */
#define STACK     (BASE + 0x100u)
#define ARG       (BASE + 0x200u)
#define CELLS     (BASE + 0x300u)
#define LISTS     (BASE + 0x400u)
#define FROM_MOON 0x00172A00u           /* a return address in the moon's code */
static uint32_t s_wide_ram[0x2800];
static float s_aspect;
int ssx3_WidescreenNow(void) { return s_aspect > 1.34f; }
float ssx3_Aspect(void) { return s_aspect; }

static void put_float(uint32_t at, float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    ST32(at, u);
}

static void expect(const char *what, int ok)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s\n", what);
        fails++;
    }
}

/* The sprite's place as the game's draw code gets it. */
void sub_001E3C70(void);
static float s_sprite_x;
void sub_001E3C70_gen(void) { s_sprite_x = MEMF(MEM32(g_esp + 4)); }

/* Where a sprite that the game puts at x ends up: through the game's margin for
 * flat draws, then the renderer's tag and its narrowing to 4:3. */
static float sprite_ends_up(uint32_t from, float x)
{
    put_float(ARG, x);
    put_float(ARG + 4, 100.0f);
    g_esp = STACK;
    ST32(g_esp, from);
    ST32(g_esp + 4, ARG);
    sub_001E3C70();
    expect("the game's own copy of the place is left alone", MEMF(ARG) == x && MEMF(ARG + 4) == 100.0f);
    return 320.0f + ((s_sprite_x - 320.0f) * 640.0f / 720.0f - SPRITE_TAG) / (s_aspect * 0.75f);
}

/* The point test: outside at the left, whatever it is asked. The projection gives s_point. */
void sub_001D8330(void);
static float s_point[4] = {0, 200.0f, 0, 1.0f};
void sub_001D8330_gen(void) { g_eax = 1; g_esp += 8; }
void sub_001D83B0(void)
{
    uint32_t out = MEM32(g_esp + 4);
    int i;
    for (i = 0; i < 4; i++)
        put_float(out + 4u * (uint32_t)i, s_point[i]);
}

static int moon_hidden(uint32_t from, float x, float w)
{
    s_point[0] = x;
    s_point[3] = w;
    g_esp = STACK;
    ST32(g_esp, from);
    ST32(g_esp + 4, ARG);
    sub_001D8330();
    expect("the point test leaves the stack as the game's does", g_esp == STACK + 8);
    return g_eax != 0;
}

/* Model actual writes, including the first word past a full list. */
static const uint32_t k_list[] = {0x0054, 0x2058, 0x345C, 0x5460, 0x6468, 0x846C, 0x8C74, 0x8E7C, 0x8F80};
static const uint32_t k_room[] = {1024, 640, 2048, 1024, 2048, 512, 128, 64, 256};
static int destination;
static uint32_t hidden;

static void append(int i, uint32_t value)
{
    uint32_t at = LISTS + k_list[i], n = MEM32(at);
    ST32(at + 4 + n * (i < 2 ? 8 : 4), value);
    ST32(at, n + 1);
}

static void chain(uint32_t off, int list)
{
    uint32_t cell = MEM32(g_esp + 4), count = MEM32(g_esp + 8), node;
    expect("the cell writer gets its block", g_ecx == LISTS);
    for (; count; count--, cell += 8) {
        for (node = MEM32(MEM32(cell) + off); node; node = MEM32(node)) {
            uint32_t flags = MEM32(node + 8);
            if (off == 0x28 && flags == 8 && MEM32(LISTS + k_list[8]) < 256)
                append(8, node);
            if (off == 0x20 && (flags & 7) != 7) continue;
            if (off == 0x28 && flags != 7) continue;
            if (MEM32(cell + 4) && node == hidden) continue;
            append(list, node);
        }
    }
    g_ecx = 0;
    g_esp += 12;
}

#define ONE(name) void name(void); void name##_gen(void) { if (destination >= 0) append(destination, ARG); g_esp += 12; }
#define CHAIN(name, off, i) void name(void); void name##_gen(void) { chain(off, i); }
ONE(sub_000CF6A0) ONE(sub_000C6D50) ONE(sub_000C6E70) ONE(sub_000C6EC0) ONE(sub_000C7010) ONE(sub_000C7110)
CHAIN(sub_000C72A0, 0x20, 2) CHAIN(sub_000C7320, 0x24, 4) CHAIN(sub_000C7380, 0x28, 6)

static void invoke(void (*writer)(void), uint32_t self, uint32_t count)
{
    g_ecx = self;
    g_esp = STACK;
    ST32(STACK, 0x1234);
    ST32(STACK + 4, CELLS);
    ST32(STACK + 8, count);
    writer();
    expect("stack balanced", g_esp == STACK + 12);
}

static void check_lists(void)
{
    static const struct { void (*writer)(void); int first, lists; } one[] = {
        {sub_000CF6A0, 0, 2}, {sub_000C6D50, 2, 2}, {sub_000C6E70, 2, 1},
        {sub_000C6EC0, 4, 2}, {sub_000C7010, 6, 2}, {sub_000C7110, 6, 1},
    };
    const uint32_t a = CELLS + 0x40, b = CELLS + 0x50, c = CELLS + 0x60, d = CELLS + 0xB0;
    const uint32_t full = LISTS + 0x6468, next = LISTS + 0x846C;
    unsigned w, i;
    memset(s_wide_ram, 0, sizeof s_wide_ram);
    ST32(ARG, LISTS);
    ST32(CELLS, CELLS + 0x10);
    ST32(CELLS + 8, CELLS + 0x80);
    for (i = 0x20; i <= 0x28; i += 4) {
        ST32(CELLS + 0x10 + i, a);
        ST32(CELLS + 0x80 + i, d);
    }
    ST32(a, b); ST32(b, c);
    ST32(a + 8, 7); ST32(b + 8, 3); ST32(c + 8, 7); ST32(d + 8, 7);

    /* With two slots left, counting only 7,3,7's two sevens would overwrite next. */
    ST32(next, 37);
    ST32(full, 2046);
    invoke(sub_000C7320, LISTS, 2);
    expect("+24: adjacent count survives", MEM32(next) == 37);
    expect("+24: later small cell survives", MEM32(full) == 2047 && MEM32(full + 4 * 2047) == d);
    ST32(next, 37);
    ST32(full, 2045);
    invoke(sub_000C7320, LISTS, 2);
    expect("+24: exact fit includes the middle node", MEM32(full) == 2048 && MEM32(full + 4 * 2046) == a &&
           MEM32(full + 4 * 2047) == b && MEM32(full + 4 * 2048) == c && MEM32(next) == 37);
    ST32(full, 2048);
    invoke(sub_000C7320, LISTS, 1);
    expect("+24: full", MEM32(full) == 2048 && MEM32(next) == 37);
    ST32(full, 2045);
    ST32(CELLS + 4, 1);
    hidden = b;
    invoke(sub_000C7320, LISTS, 2);
    expect("+24: rejection frees space for next cell", MEM32(full) == 2048 && MEM32(full + 4 * 2048) == d);
    ST32(CELLS + 4, 0);
    ST32(b + 8, 15);
    ST32(c + 8, 8);
    ST32(LISTS + 0x345C, 2046);
    invoke(sub_000C72A0, LISTS, 1);
    expect("+20: low three bits", MEM32(LISTS + 0x345C) == 2048);
    ST32(LISTS + 0x8C74, 127);
    invoke(sub_000C7380, LISTS, 1);
    expect("+28: exact type and separate type 8", MEM32(LISTS + 0x8C74) == 128 && MEM32(LISTS + 0x8F80) == 1);

    ST32(a + 8, 8);
    ST32(LISTS + 0x8F80, 255);
    invoke(sub_000C7380, LISTS, 1);
    expect("+28: type 8 uses its own last slot even with the type 7 list full", MEM32(LISTS + 0x8F80) == 256);

    for (i = 0; i < 8; i++)
        expect("lists do not overlap", k_list[i] + 4 + k_room[i] * (i < 2 ? 8 : 4) <= k_list[i+1]);
    for (w = 0; w < sizeof one / sizeof one[0]; w++) {
        int first = one[w].first;
        for (destination = first; destination < first + one[w].lists; destination++) {
            uint32_t self = w ? LISTS : ARG, at = LISTS + k_list[destination];
            uint32_t cap = k_room[destination], end = at + 4 + cap * (w ? 4 : 8);
            for (i = 0; i < 9; i++) ST32(LISTS + k_list[i], k_room[i]);
            if (!w) ST32(LISTS + k_list[destination ^ 1], 0);
            ST32(at, cap - 1);
            invoke(one[w].writer, self, 0);
            expect("last slot used even with sibling full for objects", MEM32(at) == cap);
            ST32(end, 11);
            invoke(one[w].writer, self, 0);
            expect("full list and neighbouring word intact", MEM32(at) == cap && MEM32(end) == 11);
        }
        if (w) {
            uint32_t left = LISTS + k_list[first], right = LISTS + k_list[first + 1];
            destination = -1;
            ST32(left, 19);
            ST32(right, 23);
            invoke(one[w].writer, LISTS, 0);
            expect("rejection leaves both lists alone", MEM32(left) == 19 && MEM32(right) == 23);
        }
    }
}


static void check_widescreen(void)
{
    ptrdiff_t ram = g_xbox_mem_offset;
    g_xbox_mem_offset = (ptrdiff_t)((uintptr_t)s_wide_ram - BASE);

    s_aspect = 16.0f / 9.0f;
    expect("16:9: the moon stays where the game puts it", fabsf(sprite_ends_up(FROM_MOON, 400.0f) - 400.0f) < 0.01f);
    expect("16:9: the moon is in view until all of it is out", !moon_hidden(0x0016BD3Bu, -50.0f, 1.0f));
    expect("16:9: the moon is hidden when it is out of view", moon_hidden(0x0016BD3Bu, -150.0f, 1.0f));
    expect("16:9: the moon is hidden behind the camera", moon_hidden(0x0016BD3Bu, -50.0f, -1.0f));
    expect("16:9: other callers get the game's answer", moon_hidden(0x0016BD00u, -50.0f, 1.0f));
    sprite_ends_up(0x00100000u, 400.0f);
    expect("16:9: other sprites are not moved", s_sprite_x == 400.0f);
    s_aspect = 4.0f / 3.0f;
    sprite_ends_up(FROM_MOON, 400.0f);
    expect("4:3: the moon is not moved", s_sprite_x == 400.0f);
    expect("4:3: the moon is hidden as on the Xbox", moon_hidden(0x0016BD3Bu, -50.0f, 1.0f));

    check_lists();
    g_xbox_mem_offset = ram;
}

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)((uintptr_t)s_ram - BASE);
    unsetenv("RECOMP_FPS30");           /* a player's own setting is no reason to fail */
    check_draw_every_step();
    check_order("an update is one step", sub_000DE4F0, 0, "s");
    check_order("a frame is told before it is drawn", sub_000DDEF0, 1, "pd");
    check_order("and taken back when nothing was drawn", sub_000DDEF0, 0xFFFFFF00u, "pdu");
    if (s_far_drawn != 45000.0f || MEMF(CAM + 0x1c) != 30000.0f) {
        fprintf(stderr, "FAIL draw distance 150%%: drawn to %.0f, then %.0f\n", s_far_drawn, MEMF(CAM + 0x1c));
        fails++;
    }
    check("end marker, nobody waiting", END_TAG, 0, 1);
    check("end marker, the loader waiting", END_TAG, 1, 1);
    check("ordinary block, the loader waiting", 0x12345678u, 1, 0);
    check_widescreen();
    if (!fails)
        printf("stream_end: all checks passed\n");
    return fails != 0;
}
