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
UNUSED(xbox_Nv2aSwmHandled) UNUSED(GetTickCount)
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

/* The nine list writers. Six add one entry, to one list or to two; three add
 * the objects of (cells, count), each cell's chain at +off. The lists stand
 * one behind the other: count, then the entries, of 8 bytes in the first two
 * and of 4 in the others. */
static int s_appended;
#define ONE(name)   void name(void); void name##_gen(void) { s_appended++; g_esp += 12; }
#define CHAIN(name) void name(void); void name##_gen(void) { s_appended += (int)MEM32(g_esp + 8); g_esp += 12; }
ONE(sub_000CF6A0) ONE(sub_000C6D50) ONE(sub_000C6E70) ONE(sub_000C6EC0) ONE(sub_000C7010) ONE(sub_000C7110)
CHAIN(sub_000C72A0) CHAIN(sub_000C7320) CHAIN(sub_000C7380)
static const uint32_t k_list[] = {0x0054, 0x2058, 0x345C, 0x5460, 0x6468, 0x846C, 0x8C74, 0x8E7C, 0x8F80};
static const uint32_t k_room[] = {1024, 640, 2048, 1024, 2048, 512, 128, 64};
static const struct { void (*writer)(void); int first, lists; uint32_t chain; } k_writer[] = {
    {sub_000CF6A0, 0, 2, 0}, {sub_000C6D50, 2, 2, 0}, {sub_000C6E70, 2, 1, 0}, {sub_000C6EC0, 4, 2, 0},
    {sub_000C7010, 6, 2, 0}, {sub_000C7110, 6, 1, 0},
    {sub_000C72A0, 2, 1, 0x20}, {sub_000C7320, 4, 1, 0x24}, {sub_000C7380, 6, 1, 0x28},
};

static int appended(void (*writer)(void), uint32_t self, uint32_t list, uint32_t entries, uint32_t count)
{
    ST32(LISTS + list, entries);
    g_ecx = self;
    g_esp = STACK;
    ST32(g_esp + 4, CELLS);
    ST32(g_esp + 8, count);
    s_appended = 0;
    writer();
    expect("a list writer leaves the stack as the game's does", g_esp == STACK + 12);
    return s_appended;
}

static void check_lists(void)
{
    uint32_t i, k;
    int w;
    for (i = 0; i < 8; i++)
        expect("a list ends before the next one", k_list[i] + 4 + k_room[i] * (i < 2 ? 8 : 4) <= k_list[i + 1]);
    /* two cells: a chain of three, two of them loaded and shown; a chain of one */
    ST32(ARG, LISTS);
    ST32(CELLS, CELLS + 0x10);
    ST32(CELLS + 8, CELLS + 0x80);
    for (i = 0; i < 3; i++) {
        ST32(CELLS + 0x40 + 0x10 * i, i < 2 ? CELLS + 0x50 + 0x10 * i : 0);
        ST32(CELLS + 0x48 + 0x10 * i, i == 1 ? 3 : 7);
    }
    ST32(CELLS + 0xB0, 0);
    ST32(CELLS + 0xB8, 7);
    for (w = 0; w < 9; w++) {
        void (*f)(void) = k_writer[w].writer;
        uint32_t self = w ? LISTS : ARG;            /* the first one gets a pointer to the block */
        for (i = 0; i < 8; i++)
            ST32(LISTS + k_list[i], 0);
        for (k = 0x20; k <= 0x28; k += 4) {         /* the chains of its own kind of object only */
            ST32(CELLS + 0x10 + k, k == k_writer[w].chain ? CELLS + 0x40 : 0);
            ST32(CELLS + 0x80 + k, k == k_writer[w].chain ? CELLS + 0xB0 : 0);
        }
        for (i = (uint32_t)k_writer[w].first; i < (uint32_t)(k_writer[w].first + k_writer[w].lists); i++) {
            uint32_t list = k_list[i], room = k_room[i];
            if (k_writer[w].chain) {
                expect("chains that fit are added", appended(f, self, list, room - 3, 2) == 2);
                expect("the cells that fit are added", appended(f, self, list, room - 2, 2) == 1);
                expect("a chain that does not fit is not", appended(f, self, list, room - 1, 2) == 0);
            } else {
                expect("the last free entry is used", appended(f, self, list, room - 1, 0) == 1);
                expect("a full list gets no more", appended(f, self, list, room, 0) == 0);
            }
            ST32(LISTS + list, 0);
        }
        /* full lists that it does not write to are no reason to stop */
        for (i = 0; i < 8; i++)
            ST32(LISTS + k_list[i], (int)i < k_writer[w].first || (int)i >= k_writer[w].first + k_writer[w].lists
                                    ? k_room[i] : 0);
        expect("a writer looks at its own lists only", appended(f, self, k_list[k_writer[w].first], 0, 1) == 1);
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
