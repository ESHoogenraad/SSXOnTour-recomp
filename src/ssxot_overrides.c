/**
 * SSX On Tour - hand-written replacements for generated functions.
 *
 * Every sub_XXXXXXXX defined here replaces the generated body: the pipeline is
 * run with --exclude-manual src/ssxot_overrides.c, which skips generating any
 * function this file defines, so direct calls link to these.
 *
 * This file includes recomp_types.h rather than declaring the registers itself
 * the way recomp_manual.c does: the registers are thread-local, and a plain
 * `extern uint32_t g_eax` names the TLS template, not the running thread's copy.
 */
#include "gfx_menu.h"
#include "log.h"
#include "sprite_tag.h"
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/win32_compat.h"
#endif
#include "recomp/gen/recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The XDK library fixes SSX3-recomp needed, carried over: SSX On Tour links
 * the same libraries (XDK 5849 here, 5558 there). Each function below was
 * found by tools/match_funcs.py: its bytes equal SSX 3's with only
 * addresses masked, so the reasons in SSX 3's notes hold.
 *
 * Not carried over: SSX 3's XAPI startup media check (the security-sector
 * read). This XAPI has no such code (no test of cert+0x1D8 anywhere).
 */

/*
 * CRT math through the x87 transcendental dispatcher, replaced natively.
 *
 * sub_00286B50 is exp(double) and sub_00286C84 is fmod(double, double):
 * cdecl, arguments on the stack, result pushed on the x87 stack. Both reach
 * the CRT's hand-written dispatcher (ctrandisp1/ctrandisp2 -> trandisp*, a
 * computed `jmp [ebx]` into shared tails), and in SSX 3 the lifted path
 * returned with the caller's ebx replaced by stale stack data
 * ("[ABI] ...: ebx 00000000->...", RECOMP_ABI_CHECK).
 *
 * Unlike SSX 3, other stubs here reach the same dispatchers too (from
 * 0x002A3878 on); they stay lifted until one shows the same fault.
 */
static double arg_double(uint32_t va)
{
    union { uint32_t u[2]; double d; } v;
    v.u[0] = MEM32(va);
    v.u[1] = MEM32(va + 4);
    return v.d;
}

static void fp_push_result(double v)
{
    g_fp_top = (g_fp_top + 7) & 7;
    g_fp_stack[g_fp_top] = v;
}

/* double exp(double) */
void sub_00286B50(void)
{
    fp_push_result(exp(arg_double(g_esp + 4)));
    g_esp += 4;
}

/* double fmod(double, double) */
void sub_00286C84(void)
{
    fp_push_result(fmod(arg_double(g_esp + 4), arg_double(g_esp + 12)));
    g_esp += 4;
}

/*
 * DirectSound effects-image download (XDK DSOUND): after copying the image
 * it posts command 3 to the GP DSP at *(*(*(this+8)+0x10)) + 0x810 and
 * spins until the DSP clears it. The DSP is a stub, so the toolkit's DSP
 * ack clears it -- this registers the word from the object itself.
 */
extern void sub_002E2AA1_gen(void);
extern int xbox_DspAckAdd(uint32_t va);

void sub_002E2AA1(void)
{
    uint32_t p = g_ecx;
    if (p) p = MEM32(p + 8);
    if (p) p = MEM32(p + 0x10);
    if (p) p = MEM32(p);
    if (p)
        xbox_DspAckAdd(p + 0x810);
    sub_002E2AA1_gen();
}

/* D3D's gamma-ramp upload (SetGammaRamp's hardware half): 256 R, then G,
 * then B bytes at [esp+4], written through the NV2A's VGA palette port,
 * which our MMIO does not keep. Hand the ramp to the presenter (toolkit
 * fb_gamma.c), then run the original. */
extern void sub_002C0886_gen(void);
extern void xbox_FramebufferSetGammaRamp(const uint8_t *r, const uint8_t *g, const uint8_t *b);

void sub_002C0886(void)
{
    uint32_t ramp = MEM32(g_esp + 4);
    if (ramp) {
        const uint8_t *p = (const uint8_t *)XBOX_PTR(ramp);
        xbox_FramebufferSetGammaRamp(p, p + 256, p + 512);
    }
    sub_002C0886_gen();
}

/*
 * D3D's PGRAPH interrupt handler, wrapped so a software-method trap is seen
 * exactly once. The handler acknowledges by writing PGRAPH_INTR back with
 * the value it read -- write-1-to-clear on hardware, a no-op on our
 * RAM-backed registers -- and its DPC re-runs it while PMC_INTR_0 bit 12
 * stays set. In SSX 3 one trapped flip NOP became thousands of flips. The
 * toolkit clears the trap the moment the handler returns.
 */
extern void sub_002C2730_gen(void);
extern void xbox_Nv2aSwmHandled(void);

void sub_002C2730(void)
{
    sub_002C2730_gen();
    xbox_Nv2aSwmHandled();
}

/*
 * EA file layer, archive open (RECOMP_FS_TRACE=1): sub_00221F4C(path, ?,
 * &out) is thiscall (this = the file system), ret 0xC. It strips "D:\",
 * splits "archive|member" at '|', walks the mounted archives (list at
 * this+0x30: +0 next, +8 archive, +0xC name; names compared with strcmp)
 * and asks sub_0021E575(archive, member, 0, &offset, &size) for the
 * member. Returns the open file's index, or -1, and then the caller asks
 * the OS for the whole "archive|member" path, which fails.
 */
extern void sub_00221F4C_gen(void);

static int fs_trace_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_FS_TRACE") != NULL;
    return on;
}

static void guest_str(uint32_t va, char *out, size_t n)
{
    size_t i;
    for (i = 0; i + 1 < n && va >= 0x10000u && va < 0x84000000u; i++) {
        uint8_t c = MEM8(va + i);
        if (!c)
            break;
        out[i] = c >= 32 && c < 127 ? (char)c : '.';
    }
    out[i] = 0;
}

void sub_00221F4C(void)
{
    uint32_t self = g_ecx, path = MEM32(g_esp + 4);
    char p[160];
    if (fs_trace_on()) {
        uint32_t e;
        int k = 0;
        guest_str(path, p, sizeof p);
        fprintf(stderr, "[FS] open \"%s\" this %08X mounts:", p, self);
        for (e = MEM32(self + 0x30); e >= 0x10000u && e < 0x84000000u && k < 16; e = MEM32(e), k++) {
            char nm[64];
            guest_str(e + 0xC, nm, sizeof nm);
            fprintf(stderr, " [%s arc %08X]", nm, MEM32(e + 8));
        }
        fprintf(stderr, "\n");
    }
    sub_00221F4C_gen();
    if (fs_trace_on())
        fprintf(stderr, "[FS]   -> %d\n", (int)g_eax);
}

/* The member lookup the open above uses, cdecl (archive, member, flags,
 * &offset, &size); nonzero when found. */
extern void sub_0021E575_gen(void);

void sub_0021E575(void)
{
    uint32_t arc = MEM32(g_esp + 4), member = MEM32(g_esp + 8);
    char m[160];
    if (fs_trace_on())
        guest_str(member, m, sizeof m);
    sub_0021E575_gen();
    if (fs_trace_on())
        fprintf(stderr, "[FS]   lookup arc %08X \"%s\" -> %d\n", arc, m, (int)g_eax);
}

/*
 * EA's stream manager, block scan: run by the file worker after each read. It
 * publishes a block under the lock, unlocks (0x0021EE88) and only then reads
 * the block's tag again to see whether it was the request's end marker. If the
 * loader uses and frees the block in between, the free has overwritten the tag
 * with -2 (sub_0021F9F6): the end is missed and the next world part's
 * resources are added to this part's list, past its end and over the pad
 * objects -- the rare crash while an event loads. Our unlock gives the guest
 * CPU to a waiting thread, so keep it through the scan. The scan does not poll,
 * so this cannot livelock, and waiting for the lock still lets others run.
 * SSX3-recomp has the same fix at its sub_00177760.
 */
extern void sub_0021ED94_gen(void);
extern void xbox_NoPreemptEnter(void);
extern void xbox_NoPreemptLeave(void);

void sub_0021ED94(void)
{
    xbox_NoPreemptEnter();
    sub_0021ED94_gen();
    xbox_NoPreemptLeave();
}

/*
 * The front end's save natives (RECOMP_SAVE_TRACE=1): ActionScript calls
 * them by name (registered next to "SetAutoSave" at 0x0009D10C). Logs each
 * call and what it returns, to follow the autosave prompt's "Yes", which
 * stops on "Saving Options" without a file call.
 */
static int save_trace_on(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("RECOMP_SAVE_TRACE") != NULL;
    return on;
}

static void save_trace(const char *label, uint32_t a1, uint32_t a2)
{
    if (save_trace_on())
        fprintf(stderr, "[SAVE] %s(%08X, %08X) -> %08X\n", label, a1, a2, g_eax);
}

extern void sub_00094560_gen(void);
void sub_00094560(void)
{
    uint32_t a1 = MEM32(g_esp + 4), a2 = MEM32(g_esp + 8);
    sub_00094560_gen();
    save_trace("QuerySave", a1, a2);
}

extern void sub_00094680_gen(void);
void sub_00094680(void)
{
    uint32_t a1 = MEM32(g_esp + 4), a2 = MEM32(g_esp + 8);
    sub_00094680_gen();
    save_trace("Save", a1, a2);
}

extern void sub_00094EB0_gen(void);
void sub_00094EB0(void)
{
    uint32_t a1 = MEM32(g_esp + 4), a2 = MEM32(g_esp + 8);
    sub_00094EB0_gen();
    save_trace("SetAutoSave", a1, a2);
}

extern void sub_00095210_gen(void);
void sub_00095210(void)
{
    uint32_t a1 = MEM32(g_esp + 4), a2 = MEM32(g_esp + 8);
    sub_00095210_gen();
    save_trace("IsMemCardDirtyFlag", a1, a2);
}

/* Fills the menus' `Options` object (thiscall, no arguments) with the game's
 * functions; ours go in after them (gfx_menu.c). */
extern void sub_0009D060_gen(void);
void sub_0009D060(void)
{
    uint32_t options = g_ecx;
    sub_0009D060_gen();
    gfx_menu_register(options);
}

/* The storage thread's result posts (RECOMP_SAVE_TRACE=1): thiscall on the
 * result block 0x003EEEF8 with (code, operation, ...); the front end reads
 * the block back (sub_00226C8E). With the storage state at 0x003EF13C. */
extern void sub_00225DEE_gen(void);
void sub_00225DEE(void)
{
    if (save_trace_on())
        fprintf(stderr, "[SAVE] post A code %X op %X arg %08X | state %X\n", MEM32(g_esp + 4),
                MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(VA(0x003EF13C)));
    sub_00225DEE_gen();
}

extern void sub_0022CF1C_gen(void);
void sub_0022CF1C(void)
{
    if (save_trace_on())
        fprintf(stderr, "[SAVE] post B code %X op %X arg %08X %08X | state %X\n", MEM32(g_esp + 4),
                MEM32(g_esp + 8), MEM32(g_esp + 12), MEM32(g_esp + 16), MEM32(VA(0x003EF13C)));
    sub_0022CF1C_gen();
}

/* The storage system's per-frame tick (RECOMP_SAVE_TRACE=1): sub_00226C8E(dt)
 * adds dt to the "Saving..." minimum-display timer at 0x003EEB64 (+4
 * elapsed, +8 duration, 3000 ms) when it is armed. Logs dt once a second. */
extern void sub_00226C8E_gen(void);
void sub_00226C8E(void)
{
    if (save_trace_on()) {
        static DWORD last;
        static unsigned calls;
        DWORD now = GetTickCount();
        calls++;
        if (now - last >= 1000) {
            fprintf(stderr, "[SAVE] tick dt %d (%u calls) timer armed %u elapsed %d of %d\n",
                    (int)MEM32(g_esp + 4), calls, MEM8(VA(0x003EEB64)), (int)MEM32(VA(0x003EEB68)),
                    (int)MEM32(VA(0x003EEB6C)));
            last = now;
            calls = 0;
        }
    }
    sub_00226C8E_gen();
}

/*
 * Events at 60 frames per second.
 *
 * The main loop (0x001BC310) runs the game's logic in fixed steps, 60 a second
 * (app + 0x14 = 60, + 0x18 = 1/60; at most 12 steps to catch up, + 0x24), and
 * draws afterwards. While the byte at app + 0x38 is set it waits for two steps
 * before it draws. The race screen's update (this function, vtable 0x00316A00
 * + 0x14) sets that byte on every step, and leaving the race (0x000DD930)
 * clears it: events draw at 30 on the console while their logic runs at 60.
 *
 * Clearing the byte after the update makes the loop draw after every step.
 * The logic is not touched, so the game's speed stays the same. The race's
 * draw (0x000DDEF0) takes its own time step from the number of updates since
 * the last draw (race + 0x78, divided by 60), so it follows by itself.
 *
 * RECOMP_FPS30=1 keeps the original rate. RECOMP_LOOP_TRACE=1 logs steps and
 * drawn frames per second in events.
 */
extern void sub_000DE4F0_gen(void);
extern void sub_000DDEF0_gen(void);
extern void ssxot_HfStep(void);                 /* the count for frame rates above 60: hifps.c */
extern void ssxot_HfPresent(void);
extern void ssxot_HfPresentUndo(void);
static unsigned loop_steps, loop_draws;

static void loop_trace(void)
{
    static int on = -1;
    static DWORD last;
    DWORD now;
    if (on < 0) {
        const char *e = getenv("RECOMP_LOOP_TRACE");
        on = e && atoi(e);
    }
    if (!on)
        return;
    now = GetTickCount();
    if (now - last < 1000)
        return;
    if (last && now - last < 1500)
        fprintf(stderr, "[LOOP] %.1f steps/s, %.1f draws/s\n",
                loop_steps * 1000.0 / (now - last), loop_draws * 1000.0 / (now - last));
    last = now;
    loop_steps = loop_draws = 0;
}

extern int ssxot_F1Frozen(void);
void sub_000DE4F0(void)
{
    static int fps30 = -1;
    uint32_t app;
    if (fps30 < 0) {
        const char *e = getenv("RECOMP_FPS30");
        fps30 = e && atoi(e);
    }
    if (ssxot_F1Frozen()) {             /* the F1 menu is open: the race waits (f1_menu.c) */
        g_esp += 4;                     /* ret */
        return;
    }
    sub_000DE4F0_gen();
    app = MEM32(VA(0x003E29D0));
    if (!fps30 && app >= 0x10000u)
        ST8(app + 0x38, 0);
    ssxot_HfStep();
    loop_steps++;
    loop_trace();
}

/*
 * Draw distance and LOD (f1_menu.c), 0.5 to 3.5 times the game's own.
 *
 * Draw distance: a race camera's far limit (camera +0x1c) goes into both its
 * projection and the box test that hides scenery, so scaling it for the
 * length of the draw is enough. The game keeps the course loaded to about 50000
 * around the rider, so past some 165% there is nothing left to add. Two more distances go along: the fog
 * (sub_001D9540 hands it to the shaders; at its own distance it would hide what
 * the longer view adds) and the sprites' fade (sub_0015A6E0).
 *
 * LOD: slope patches nearer than the float at 003866A8 (9000) are drawn with
 * their fine shape, the rest coarse. Only sub_001EE780 and _790 read it.
 * The other riders have three levels, picked every step by sub_00063520: the
 * finest within 300 (at most 2 riders), the middle one within 3000 (at most 6),
 * the coarse one beyond and out of view. The limits stay, the distances scale.
 *
 * RECOMP_DIST_TRACE=1 logs the distances once a second. RECOMP_FOG_FIXED=1
 * leaves the fog where it is, to compare.
 */
extern float ssxot_DrawScale(void);
extern float ssxot_LodScale(void);

static void st_f(uint32_t a, float v)
{
    uint32_t u;
    memcpy(&u, &v, sizeof u);
    ST32(a, u);
}

static int dist_trace(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_DIST_TRACE");
        on = e && atoi(e);
    }
    return on;
}

static int draw_distance_on(uint32_t cam[4], float far_was[4])
{
    static DWORD last;
    float s = ssxot_DrawScale();
    uint32_t list = MEM32(g_ecx + 0x68), i, n;      /* ecx = the race */
    st_f(VA(0x003866A8), 9000.0f * ssxot_LodScale());
    n = list >= 0x10000u ? MEM32(list) : 0;
    if (n > 4) n = 0;
    for (i = 0; i < n; i++) {
        cam[i] = MEM32(list + 0x28 + 4 * i);
        far_was[i] = MEMF(cam[i] + 0x1c);
        st_f(cam[i] + 0x1c, far_was[i] * s);
    }
    if (dist_trace() && n && GetTickCount() - last >= 1000) {
        last = GetTickCount();
        fprintf(stderr, "[DIST] near %.1f far %.0f x %.2f, fog %.0f to %.0f, LOD %.0f\n", MEMF(cam[0] + 0x18),
                far_was[0], s, MEMF(VA(0x003859F0)), MEMF(VA(0x003859F4)), MEMF(VA(0x003866A8)));
    }
    return (int)n;
}

static void scaled_pair(uint32_t a, uint32_t b, float s, void (*gen)(void))
{
    float wa = MEMF(a), wb = MEMF(b);
    if (s == 1.0f) {
        gen();
        return;
    }
    st_f(a, wa * s);
    st_f(b, wb * s);
    gen();
    st_f(a, wa);
    st_f(b, wb);
}

extern void sub_00063520_gen(void);
void sub_00063520(void)
{
    float s = ssxot_LodScale();
    scaled_pair(VA(0x0030B4D4), VA(0x0030B4D8), s * s, sub_00063520_gen);     /* squared distances */
}

/* A rider's new level, ecx = the rider: only for the trace. */
extern void sub_0001F030_gen(void);
void sub_0001F030(void)
{
    if (dist_trace())
        fprintf(stderr, "[DIST] rider %08X: detail level %u\n", g_ecx, MEM32(g_esp + 4));
    sub_0001F030_gen();
}

extern void sub_001D9540_gen(void);
void sub_001D9540(void)
{
    static int fixed = -1;
    if (fixed < 0) {
        const char *e = getenv("RECOMP_FOG_FIXED");
        fixed = e && atoi(e);
    }
    scaled_pair(VA(0x003859F0), VA(0x003859F4), fixed ? 1.0f : ssxot_DrawScale(), sub_001D9540_gen);
}

extern void sub_0015A6E0_gen(void);
void sub_0015A6E0(void)
{
    scaled_pair(VA(0x0036E244), VA(0x0036E240), ssxot_DrawScale(), sub_0015A6E0_gen);
}

/* The race's draw: al = 0 when the renderer was not ready and nothing was drawn.
 * The frame's step count goes ahead of it: the renderer takes it at the flip,
 * on its own thread. */
void sub_000DDEF0(void)
{
    float far_was[4];
    uint32_t cam[4];
    int i, n = draw_distance_on(cam, far_was);
    ssxot_HfPresent();
    sub_000DDEF0_gen();
    for (i = 0; i < n; i++)
        st_f(cam[i] + 0x1c, far_was[i]);
    if (g_eax & 0xFF)
        loop_draws++;
    else
        ssxot_HfPresentUndo();
}

/*
 * Widescreen: D3DXMatrixPerspectiveFovLH(pOut, fovy, aspect, zn, zf).
 *
 * Its only caller is the race camera (sub_001E4930), called twice every frame
 * of a race (the far backdrop, then the world; docs/BRINGUP.md) and never in
 * the title or menus. In game (game_hooks.c) with a target wider than 4:3, a
 * 4:3 camera gets the target's aspect: same vertical view, more on the sides,
 * which the renderer then shows unsqueezed (SSX3-recomp does this at its
 * sub_0024EA13). So does a 2:3 camera, which is one half of a split screen.
 */
extern void sub_002D5733_gen(void);
extern int ssx3_WidescreenNow(void);
extern float ssx3_Aspect(void);
void sub_002D5733(void)
{
    uint32_t a = MEM32(g_esp + 12);
    float aspect;
    memcpy(&aspect, &a, sizeof aspect);
    if (ssx3_WidescreenNow() && (fabsf(aspect - 4.0f / 3.0f) < 0.01f || fabsf(aspect - 2.0f / 3.0f) < 0.01f)) {
        aspect *= ssx3_Aspect() * 0.75f;
        memcpy(&a, &aspect, sizeof a);
        ST32(g_esp + 12, a);
    }
    sub_002D5733_gen();
}

/*
 * The renderer's box test, sub_001D84F0(min, max, matrix): eight corners in
 * clip space, 1 = outside, 2 = crosses an edge, 0 = inside. Everything that
 * hides scenery outside the view asks it, with the race camera's matrix, so it
 * follows the widened camera by itself.
 *
 * RECOMP_CULL_TRACE=1 logs once a second, per caller, the boxes asked, the
 * boxes rejected and the aspect ratio of the matrix it was given (the length
 * of its y column over its x column).
 */
extern void sub_001D84F0_gen(void);
static int cull_trace(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_CULL_TRACE");
        on = e && atoi(e);
    }
    return on;
}

void sub_001D84F0(void)
{
    static struct { uint32_t ret; unsigned n, out; float aspect; } c[32];
    static DWORD last;
    uint32_t ret, mat;
    int i;
    if (!cull_trace()) {
        sub_001D84F0_gen();
        return;
    }
    ret = MEM32(g_esp);
    mat = MEM32(g_esp + 12);
    for (i = 0; i < 32 && c[i].ret && c[i].ret != ret; i++) {}
    if (i < 32) {
        float x = 0, y = 0;
        int r;
        for (r = 0; r < 3; r++) {
            x += MEMF(mat + 16 * r) * MEMF(mat + 16 * r);
            y += MEMF(mat + 16 * r + 4) * MEMF(mat + 16 * r + 4);
        }
        c[i].ret = ret;
        c[i].aspect = x > 0 ? sqrtf(y / x) : 0;
        c[i].n++;
    }
    sub_001D84F0_gen();
    if (i < 32 && g_eax == 1)
        c[i].out++;
    if (GetTickCount() - last >= 1000) {
        last = GetTickCount();
        for (i = 0; i < 32 && c[i].ret; i++) {
            if (c[i].n)
                fprintf(stderr, "[CULL] from %08X: %u boxes, %u outside, matrix aspect %.3f\n",
                        c[i].ret, c[i].n, c[i].out, c[i].aspect);
            c[i].n = c[i].out = 0;
        }
    }
}

/*
 * Widescreen: sprites that belong to a place in the world but are drawn flat.
 *
 * The moon (sub_00172FF0, with its chain of glints in sub_00172980) projects a
 * point of the sky to the 640x480 screen and draws a flat sprite there. The
 * projection already has the wide view, but the renderer takes every flat draw
 * (w == 1) for HUD: it narrows it to 4:3 and moves it to the left, middle or
 * right by thirds of the screen, so the moon slid over the sky and jumped.
 *
 * SPRITE_TAG added to x tells the renderer (be_draw in vk/vkr_backend.c) that
 * this sprite is already placed for the wide frame. x is also moved out from
 * the centre by as much as the renderer's narrowing takes it back in, which
 * leaves the centre where the game put it and the sprite its right shape.
 *
 * The game draws this flat layer with a safe-area margin (sub_001E4B30: 720x560
 * units on the 640x480 screen), so on the Xbox the moon was nearer to the
 * middle than its place in the sky, by a ninth sideways and a seventh up or
 * down, and drifted when the camera turned. FLAT_X/Y take that out, in
 * widescreen only; it grows with the width of the view.
 */
#define FLAT_X (720.0f / 640.0f)
#define FLAT_Y (560.0f / 480.0f)
extern void sub_001E3C70_gen(void);
void sub_001E3C70(void)
{
    uint32_t ret = MEM32(g_esp), pos = MEM32(g_esp + 4), old, oldy, v;
    float x, y;
    if (ret < VA(0x00172980) || ret >= VA(0x001732D0) || !ssx3_WidescreenNow()) {
        sub_001E3C70_gen();
        return;
    }
    old = MEM32(pos);
    oldy = MEM32(pos + 4);
    x = 320.0f + ((MEMF(pos) - 320.0f) * ssx3_Aspect() * 0.75f + SPRITE_TAG) * FLAT_X;
    y = 240.0f + (MEMF(pos + 4) - 240.0f) * FLAT_Y;
    memcpy(&v, &x, sizeof v);
    ST32(pos, v);
    memcpy(&v, &y, sizeof v);
    ST32(pos + 4, v);
    sub_001E3C70_gen();
    ST32(pos, old);
    ST32(pos + 4, oldy);
}

/*
 * The point test (bits 0-2 / 3-5: outside on the low / high side of x, y, z).
 * The moon asks it about its centre only, so it vanished whole as soon as its
 * centre left the screen. For that caller a centre within MOON_MARGIN of the
 * screen counts as inside (widescreen only: 4:3 stays as on the Xbox); the
 * sprite is about 110 units wide.
 */
#define MOON_MARGIN 100.0f
extern void sub_001D8330_gen(void);
extern void sub_001D83B0(void);
void sub_001D8330(void)
{
    uint32_t ret = MEM32(g_esp), point = MEM32(g_esp + 4), self = g_ecx, esp = g_esp, out;
    sub_001D8330_gen();
    if (ret != VA(0x0016BD3B) || !g_eax || (g_eax & 0x24u) || !ssx3_WidescreenNow())
        return;                                         /* inside, or behind / too far */
    {
        uint32_t eax = g_eax, after = g_esp;
        float x, y, w;
        g_esp = (esp - 0x40u) & ~15u;
        out = g_esp;
        PUSH32(g_esp, point);
        PUSH32(g_esp, out);
        PUSH32(g_esp, VA(0x0016BD3B));
        g_ecx = self;
        sub_001D83B0();
        x = MEMF(out);
        y = MEMF(out + 4);
        w = MEMF(out + 12);
        g_esp = after;
        g_eax = w > 0 && x > -MOON_MARGIN && x < 640.0f + MOON_MARGIN && y > -MOON_MARGIN && y < 480.0f + MOON_MARGIN
              ? 0 : eax;
    }
}

/*
 * The visible lists. Each frame the game appends what it will draw to fixed
 * arrays in one block, count first, and checks the size of only one of them.
 * A wider view puts more in them; past the end an entry overwrites the next
 * list's count. These wrappers drop what does not fit, and
 * RECOMP_CULL_TRACE=1 logs how full the lists have been.
 */
static struct { uint32_t off; unsigned cap, peak, dropped; } s_lists[] = {
    {0x0054, 0x400, 0, 0}, {0x2058, 0x280, 0, 0},                       /* terrain: whole, clipped */
    {0x345C, 0x800, 0, 0}, {0x5460, 0x400, 0, 0},
    {0x6468, 0x800, 0, 0}, {0x846C, 0x200, 0, 0},
    {0x8C74, 0x080, 0, 0}, {0x8E7C, 0x040, 0, 0},
};

static void lists_trace(void)
{
    static DWORD last;
    DWORD now;
    unsigned i;
    if (!cull_trace() || (now = GetTickCount()) - last < 2000)
        return;
    last = now;
    fprintf(stderr, "[LISTS] peak");
    for (i = 0; i < sizeof s_lists / sizeof s_lists[0]; i++)
        fprintf(stderr, " %u/%u", s_lists[i].peak, s_lists[i].cap);
    fprintf(stderr, "\n");
}

static void list_peak(uint32_t block, int i)
{
    unsigned n = MEM32(block + s_lists[i].off);
    if (n > s_lists[i].peak)
        s_lists[i].peak = n;
}

static void list_full(int i)
{
    if (!s_lists[i].dropped++)
        fprintf(stderr, "[LISTS] visible list +%04X is full (%u entries): what does not fit is not drawn\n",
                s_lists[i].off, s_lists[i].cap);
}

/* The writers that add one object to one of two lists, inside the view or
 * across its edge, or to neither; only the game knows which. An entry past
 * the end of a list lands on the next one's count: both are put back. */
static void add_object(void (*writer)(void), int first)
{
    uint32_t block = g_ecx, end[2], next[2];
    int i;
    for (i = 0; i < 2; i++) {
        end[i] = block + s_lists[first + i].off + 4 + 4 * s_lists[first + i].cap;
        next[i] = MEM32(end[i]);
    }
    writer();
    for (i = 0; i < 2; i++) {
        uint32_t count = block + s_lists[first + i].off;
        if (MEM32(count) > s_lists[first + i].cap) {
            ST32(count, s_lists[first + i].cap);
            ST32(end[i], next[i]);
            list_full(first + i);
        }
        list_peak(block, first + i);
    }
    lists_trace();
}

/* The objects of a cell's chain (next pointer first) that the writer may add;
 * it leaves out those that something hides. */
enum { ANY = 0, SHOWN = 1, TYPE_7 = 2 };        /* what it asks of the word at +8 */
static unsigned chain_length(uint32_t cell, uint32_t off, int which)
{
    uint32_t node = MEM32(MEM32(cell) + off);
    unsigned n = 0;
    for (; node && n < 0x1000u; node = MEM32(node)) {
        uint32_t type = MEM32(node + 8);
        n += which == ANY || (which == SHOWN ? (type & 7u) == 7u : type == 7u);
    }
    return n;
}

/* The writers that add the objects of (cells, count), each cell's chain at
 * +off. When they may not all fit, the game's function gets the cells one by
 * one: what it leaves out makes room, and only a cell that may not fit is
 * dropped. */
static void add_cells(void (*writer)(void), int list, uint32_t off, int which)
{
    uint32_t esp = g_esp, block = g_ecx, ret = MEM32(esp), cells = MEM32(esp + 4);
    uint32_t have = block + s_lists[list].off;
    int i, count = (int)MEM32(esp + 8);
    unsigned n = MEM32(have);
    for (i = 0; i < count && n <= s_lists[list].cap; i++)
        n += chain_length(cells + 8 * i, off, which);
    if (n <= s_lists[list].cap) {
        writer();
    } else {
        for (i = 0; i < count; i++) {
            if (MEM32(have) + chain_length(cells + 8 * i, off, which) > s_lists[list].cap) {
                list_full(list);
                continue;
            }
            g_esp = esp;
            PUSH32(g_esp, 1);
            PUSH32(g_esp, cells + 8 * i);
            PUSH32(g_esp, ret);
            g_ecx = block;
            writer();
        }
        g_esp = esp + 12;
    }
    list_peak(block, list);
    lists_trace();
}

extern void sub_000CF6A0_gen(void);
void sub_000CF6A0(void)
{
    uint32_t block = MEM32(g_ecx);
    int i;
    /* a cell of the terrain; it goes on to the cells below it, so it only
     * starts with room in both lists */
    for (i = 0; i < 2; i++) {
        if (MEM32(block + s_lists[i].off) >= s_lists[i].cap) {
            list_full(i);
            g_esp += 12;
            return;
        }
    }
    sub_000CF6A0_gen();
    list_peak(block, 0);
    list_peak(block, 1);
    lists_trace();
}

extern void sub_000C6D50_gen(void);
void sub_000C6D50(void)
{
    add_object(sub_000C6D50_gen, 2);
}

extern void sub_000C6E70_gen(void);
void sub_000C6E70(void)
{
    add_object(sub_000C6E70_gen, 2);
}

extern void sub_000C6EC0_gen(void);
void sub_000C6EC0(void)
{
    add_object(sub_000C6EC0_gen, 4);
}

extern void sub_000C7010_gen(void);
void sub_000C7010(void)
{
    add_object(sub_000C7010_gen, 6);
}

extern void sub_000C7110_gen(void);
void sub_000C7110(void)
{
    add_object(sub_000C7110_gen, 6);
}

extern void sub_000C72A0_gen(void);
void sub_000C72A0(void)
{
    add_cells(sub_000C72A0_gen, 2, 0x20, SHOWN);
}

extern void sub_000C7320_gen(void);
void sub_000C7320(void)
{
    add_cells(sub_000C7320_gen, 4, 0x24, ANY);
}

extern void sub_000C7380_gen(void);
void sub_000C7380(void)
{
    add_cells(sub_000C7380_gen, 6, 0x28, TYPE_7);
}
