/*
 * The F1 menu: settings to change while the game runs. F1, or Back + Start on a
 * controller, opens and closes it. Two sliders, from 50% (for slow PCs).
 * A grey line marks the game's own 100%; from the orange line on it is hardly
 * worth its cost, from the red one it is tricky, and the menu says so:
 *
 *   Draw distance   up to 350%, lines at 150% and 200%: how far the view reaches (the
 *                   race cameras' far limit, the distances at which sprites
 *                   fade, the fog with it)
 *   Detail distance up to 350%, lines at 250% and 300%: how far away the slope keeps
 *                   its fine shape and the riders theirs (the game's LOD)
 *
 * And soft edges for the riders' shadows, on or off (live_set_soft_shadows,
 * RECOMP_SOFT_SHADOWS).
 *
 * The game's side is in ssxot_overrides.c (ssxot_DrawScale, ssxot_LodScale).
 * RECOMP_DRAW_DIST and RECOMP_LOD (percent) set where they start: the launcher
 * hands them over from launcher.ini, and closing the menu saves them there.
 *
 * While it is open the game sees every pad at rest, and a race stands still:
 * its steps are left out, its drawing goes on (sub_000DE4F0's override), so the
 * sliders show their effect on the same view. The pause menu would cover it.
 */
#include "live_settings.h"
#include "log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static volatile int s_draw = 100, s_lod = 100;          /* percent */

static int s_soft;                                      /* soft shadows */

static volatile int s_frozen;
int ssxot_F1Frozen(void) { return s_frozen; }           /* 1 = leave the race's steps out */

float ssxot_DrawScale(void) { return (float)s_draw / 100.0f; }
float ssxot_LodScale(void) { return (float)s_lod / 100.0f; }

#define PCT_MIN 50
#define PCT_GAME 100                                    /* as the game has it */
#define PCT_STEP 5

static int clamp_pct(int v, int most) { return v < PCT_MIN ? PCT_MIN : v > most ? most : v; }

/* Wider than the sliders, to look for the limits. */
static int env_pct(const char *e) { int v = atoi(e); return v < 10 ? 10 : v > 1000 ? 1000 : v; }

static void from_env(void)
{
    const char *e = getenv("RECOMP_DRAW_DIST");
    if (e && *e) s_draw = env_pct(e);
    e = getenv("RECOMP_LOD");
    if (e && *e) s_lod = env_pct(e);
    e = getenv("RECOMP_SOFT_SHADOWS");
    s_soft = e && atoi(e);
}

#ifdef _WIN32
#include <windows.h>
#include "sdl_pads.h"
#include "fb_menu.h"

extern int xbox_FramebufferKeyPresses(int vk);
extern int xbox_FramebufferKeyDown(int vk);
extern void xbox_InputSetBlocked(int on);
extern int ssx3_InGame(void);
extern int ssx3_InGameMenuUp(void);

/* most, line, tricky: launcher.c has the same. The course is loaded to about 167% of the
 * game's own draw distance: soon after 150% there is nothing more to see. */
static const struct { const char *label, *key; volatile int *pct; int most, line, tricky; } k_rows[] = {
    {"Draw distance", "draw_distance", &s_draw, 350, 150, 200},
    {"Detail distance (LOD)", "lod", &s_lod, 350, 250, 300},
};
#define SLIDERS ((int)(sizeof k_rows / sizeof k_rows[0]))
#define ROWS (SLIDERS + 1)              /* the soft shadows come last */

static int s_open, s_sel;

/* Into the launcher's file, so that the next start and the launcher have them.
 * A game started without the launcher has no file. */
static void save(void)
{
    const char *ini = getenv("RECOMP_SETTINGS_INI");
    int i;
    for (i = 0; ini && *ini && i < ROWS; i++) {
        const char *key = i < SLIDERS ? k_rows[i].key : "soft_shadows";
        char b[16];
        snprintf(b, sizeof b, "%d", i < SLIDERS ? *k_rows[i].pct : s_soft);
        if (!WritePrivateProfileStringA("launcher", key, b, ini))
            log_msg(LOG_WARN, "F1MENU", "%s not saved (error %lu)", key, GetLastError());
    }
}

static void show(void)
{
    FbMenu m;
    int i;
    memset(&m, 0, sizeof m);
    snprintf(m.title, sizeof m.title, "Settings");
    snprintf(m.help, sizeof m.help, "Up/Down choose    Left/Right change    F1 close");
    m.n = ROWS;
    m.selected = s_sel;
    for (i = 0; i < SLIDERS; i++) {
        int v = *k_rows[i].pct;
        snprintf(m.row[i].label, sizeof m.row[i].label, "%s", k_rows[i].label);
        snprintf(m.row[i].value, sizeof m.row[i].value, "%d%%", v);
        m.row[i].slider = (float)(v - PCT_MIN) / (float)(k_rows[i].most - PCT_MIN);
        m.row[i].normal = (float)(PCT_GAME - PCT_MIN) / (float)(k_rows[i].most - PCT_MIN);
        m.row[i].mark = (float)(k_rows[i].line - PCT_MIN) / (float)(k_rows[i].most - PCT_MIN);
        m.row[i].mark2 = (float)(k_rows[i].tricky - PCT_MIN) / (float)(k_rows[i].most - PCT_MIN);
        if (i == s_sel && v >= k_rows[i].line)
            snprintf(m.warning, sizeof m.warning, "%s", v >= k_rows[i].tricky ? "Tricky!!" : "Minimal visual difference");
    }
    snprintf(m.row[i].label, sizeof m.row[i].label, "Soft shadows");
    snprintf(m.row[i].value, sizeof m.row[i].value, "%s", s_soft ? "On" : "Off");
    m.row[i].slider = -1.0f;
    xbox_FramebufferMenu(&m);
}

enum { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_CLOSE, K_TOGGLE, K_MIN, K_MAX, K_N };

static unsigned pads_now(int use)
{
    unsigned h = 0;
    DWORD i;
    for (i = 0; use && i < 4; i++) {
        XINPUT_STATE st;
        WORD b;
        if (sdl_pads_get_state(i, &st) != ERROR_SUCCESS)
            continue;
        b = st.Gamepad.wButtons;
        if ((b & XINPUT_GAMEPAD_DPAD_UP) || st.Gamepad.sThumbLY > 20000) h |= 1u << K_UP;
        if ((b & XINPUT_GAMEPAD_DPAD_DOWN) || st.Gamepad.sThumbLY < -20000) h |= 1u << K_DOWN;
        if ((b & XINPUT_GAMEPAD_DPAD_LEFT) || st.Gamepad.sThumbLX < -20000) h |= 1u << K_LEFT;
        if ((b & XINPUT_GAMEPAD_DPAD_RIGHT) || st.Gamepad.sThumbLX > 20000) h |= 1u << K_RIGHT;
        if (b & XINPUT_GAMEPAD_B) h |= 1u << K_CLOSE;
        if ((b & XINPUT_GAMEPAD_BACK) && (b & XINPUT_GAMEPAD_START)) h |= 1u << K_TOGGLE;
        if (b & (XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_A)) h |= 1u << K_N;    /* held: anything the game would act on */
    }
    return h;
}

static DWORD WINAPI menu_thread(LPVOID unused)
{
    static const int vk[K_N] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_ESCAPE, VK_F1, VK_HOME, VK_END};
    const char *nh = getenv("RECOMP_NO_HOST_PAD");
    int use_pads = !(nh && *nh && *nh != '0'), i, closing = 0;
    unsigned before = 0;
    DWORD repeat_at[K_N] = {0};
    (void)unused;
    for (;;) {
        unsigned pads = pads_now(use_pads), held = pads;
        int n[K_N], changed = 0;
        DWORD now = GetTickCount();
        for (i = 0; i < K_N; i++) {
            n[i] = xbox_FramebufferKeyPresses(vk[i]);
            if (xbox_FramebufferKeyDown(vk[i])) held |= 1u << i;
            if ((pads & ~before) >> i & 1) n[i]++;
            if (n[i]) {
                repeat_at[i] = now + 400;
            } else if (i <= K_RIGHT && (held >> i & 1) && (int)(now - repeat_at[i]) >= 0) {
                n[i] = 1;                       /* held: again and again */
                repeat_at[i] = now + 70;
            }
        }
        before = pads;
        if (s_open && (n[K_TOGGLE] || n[K_CLOSE])) {
            s_open = 0;
            closing = 1;
            xbox_FramebufferMenu(NULL);
            save();
            log_msg(LOG_INFO, "F1MENU", "closed: draw distance %d%%, LOD %d%%, soft shadows %s", s_draw, s_lod, s_soft ? "on" : "off");
        } else if (!s_open && n[K_TOGGLE]) {
            s_open = 1;
            closing = 0;
            xbox_InputSetBlocked(1);
            s_frozen = ssx3_InGame() && !ssx3_InGameMenuUp();
            show();
            log_msg(LOG_INFO, "F1MENU", s_frozen ? "opened, the race waits" : "opened");
        } else if (s_open) {
            int d = n[K_DOWN] - n[K_UP], s = n[K_RIGHT] - n[K_LEFT];
            if (d) {
                s_sel = ((s_sel + d) % ROWS + ROWS) % ROWS;
                changed = 1;
            }
            if (s_sel == SLIDERS && (s || n[K_MIN] || n[K_MAX])) {
                s_soft = s > 0 || (!s && n[K_MAX]);     /* right, End: on; left, Home: off */
                live_set_soft_shadows(s_soft);
                changed = 1;
            } else if (s) {
                volatile int *p = k_rows[s_sel].pct;
                *p = clamp_pct(*p + s * PCT_STEP, k_rows[s_sel].most);
                changed = 1;
            }
            if (s_sel < SLIDERS && (n[K_MIN] || n[K_MAX])) {             /* Home: the game's own; End: all the way */
                *k_rows[s_sel].pct = n[K_MAX] ? k_rows[s_sel].most : PCT_GAME;
                changed = 1;
            }
            if (changed)
                show();
        }
        /* The game gets its pads back once nothing is held any more: the press
         * that closed the menu is not the game's. */
        if (closing && !held) {
            closing = 0;
            xbox_InputSetBlocked(0);
            s_frozen = 0;
        }
        Sleep(15);
    }
    return 0;
}

void ssxot_F1MenuStart(void)
{
    from_env();
    if (s_draw != 100 || s_lod != 100)
        log_msg(LOG_INFO, "F1MENU", "start: draw distance %d%%, LOD %d%%", s_draw, s_lod);
    CloseHandle(CreateThread(NULL, 0, menu_thread, NULL, 0, NULL));
}
#else
void ssxot_F1MenuStart(void) { from_env(); }    /* the window there has no menu panel yet */
#endif
