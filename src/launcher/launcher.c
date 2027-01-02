/*
 * launcher.exe -- pick the game files and settings, then start the game.
 *
 * The onboarding path: unpack the release, run launcher.exe, point it at
 * the folder of your SSX On Tour rip (default.xbe + data\), choose display
 * options, press Play. The choices are kept in launcher.ini next to the
 * launcher and passed to ssxot_recomp.exe as its RECOMP_* settings (the
 * game reads nothing else), so everything here can also be set by hand.
 *
 * Plain Win32 (no runtime to install). Controllers are listed through
 * the toolkit's sdl_pads.c, refreshed every second; player N is its port
 * N-1, which is how the game assigns them.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include "mods_list.h"
#include "sdl_pads.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' " \
                        "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#define GAME_EXE   "ssxot_recomp.exe"
#define TITLE_ID   0x45410082u      /* SSX On Tour */
#define XBE_ENTRY_KEY_RETAIL 0xA8FC57ABu   /* the header's entry point is XORed with one */
#define XBE_ENTRY_KEY_DEBUG  0x94859D4Bu

enum {
    ID_PATH = 100, ID_BROWSE, ID_STATUS,
    ID_RES, ID_ASPECT, ID_MSAA, ID_ANISO, ID_FRAMERATE, ID_AUDIO, ID_HUDEDGES, ID_FULLSCREEN, ID_CRT,
    ID_INK, ID_FPS,
    ID_DRAWDIST, ID_LOD, ID_DRAWDIST_PCT, ID_LOD_PCT, ID_SOFTSHADOWS,
    ID_SKIPINTRO, ID_LOGLEVEL,
    ID_PAD0, ID_PAD1, ID_PAD2, ID_PAD3, ID_KEYS,
    ID_LOGS, ID_PLAY,
    ID_MODS, ID_MODUP, ID_MODDOWN,
    ID_TIMER = 1
};

static const struct { const char *label, *value; } k_res[] = {
    {"Auto (your monitor's height)", ""},
    {"480p (original, sharp pixels)", "480"},
    {"720p", "720"},
    {"1080p", "1080"},
    {"1440p", "1440"},
    {"2160p (4K)", "2160"},
};
static const struct { const char *label, *value; } k_aspect[] = {
    {"Auto (follows the window)", "auto"},
    {"16:9", "16:9"},
    {"21:9", "21:9"},
    {"32:9", "32:9"},
    {"4:3 (original)", "0"},
};
static const struct { const char *label, *value; } k_aniso[] = {
    {"Trilinear", "0"},
    {"4x anisotropic", "4"},
    {"8x anisotropic", "8"},
    {"16x anisotropic (sharpest)", "16"},
};
static const struct { const char *label, *value; } k_audio[] = {
    {"Stereo", "2"},
    {"5.1 surround", "6"},
};
static const struct { const char *label, *value; } k_loglevel[] = {
    {"Errors only", "error"},
    {"Warnings and errors", "warn"},
    {"Normal (what you did, and problems)", "info"},
    {"Detailed (for bug reports)", "debug"},
    {"Everything (large logs)", "trace"},
};
/* Frame rate (docs/HIGH-FPS.md): the game itself always runs at 60. 30 draws
 * every second step of an event, as the Xbox does (RECOMP_FPS30). Above 60,
 * images are rendered between its frames, one game frame of extra latency
 * (RECOMP_FPS). */
static const struct { const char *label, *value; } k_framerate[] = {
    {"30 in events (as on the Xbox)", "30"},
    {"60", NULL},                       /* the default */
    {"Match the monitor", ""},          /* its refresh rate: monitor_hz() */
    {"120", "120"},
    {"144", "144"},
    {"165", "165"},
    {"240 (needs a fast PC)", "240"},
    {"As many as the PC can (up to 240)", "0"},
};
static const struct { const char *label, *value; } k_msaa[] = {
    {"Off", "0"},
    {"2x MSAA", "2"},
    {"4x MSAA (smooth edges)", "4"},
    {"8x MSAA", "8"},
};

/* The two sliders of the game's F1 menu (src/f1_menu.c), which saves them to the
 * same ini. In percent, up to most, orange from line on and red from tricky on;
 * a slider's position counts steps from PCT_MIN. */
#define PCT_MIN   50
#define PCT_GAME  100                   /* as the game has it, a grey line */
#define PCT_STEP  5
static const struct { int id, id_pct; const char *key, *var, *label; int most, line, tricky; } k_sliders[] = {
    {ID_DRAWDIST, ID_DRAWDIST_PCT, "draw_distance", "RECOMP_DRAW_DIST", "Draw distance", 350, 135, 180},
    {ID_LOD, ID_LOD_PCT, "lod", "RECOMP_LOD", "Detail distance", 350, 200, 300},
};
#define SLIDERS ((int)(sizeof k_sliders / sizeof k_sliders[0]))

static HINSTANCE s_inst;
static HWND s_wnd;
static HFONT s_font, s_bold, s_title;
static int s_dpi = 96;
static char s_dir[MAX_PATH];        /* the launcher's folder */
static char s_ini[MAX_PATH];
static int s_game_ok;
static HBRUSH s_bg;

static int S(int v) { return MulDiv(v, s_dpi, 96); }

/* ---- game folder check -------------------------------------------------- */

static int file_exists(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int dir_exists(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* Reads the XBE certificate (title id, name) and the entry point, which tells
 * builds with one title id apart. 0 = not an XBE. */
static int read_xbe(const char *path, unsigned *title_id, unsigned *entry, char *name, size_t name_size)
{
    unsigned char hdr[0x180], cert[0xA0];
    unsigned base, cert_va;
    FILE *f = fopen(path, "rb");
    int i, k = 0;
    if (!f)
        return 0;
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr || memcmp(hdr, "XBEH", 4)) {
        fclose(f);
        return 0;
    }
    memcpy(&base, hdr + 0x104, 4);
    memcpy(&cert_va, hdr + 0x118, 4);
    memcpy(entry, hdr + 0x128, 4);
    if (cert_va < base || fseek(f, (long)(cert_va - base), SEEK_SET)
        || fread(cert, 1, sizeof cert, f) != sizeof cert) {
        fclose(f);
        return 0;
    }
    fclose(f);
    memcpy(title_id, cert + 8, 4);
    for (i = 0; i < 40 && (size_t)i + 1 < name_size; i++) {    /* UTF-16 title name */
        unsigned short c = (unsigned short)(cert[0xC + i * 2] | cert[0xD + i * 2] << 8);
        if (!c)
            break;
        if (c < 128)                    /* the (TM) sign is left out */
            name[k++] = (char)c;
    }
    name[k] = 0;
    return 1;
}

/* Fills the status line; returns 1 when the folder can be played. */
static int check_game(const char *dir, char *msg, size_t n)
{
    char xbe[MAX_PATH], data[MAX_PATH], name[48];
    unsigned id = 0, entry = 0;
    if (!*dir) {
        snprintf(msg, n, "Choose the folder with your unpacked game files (default.xbe and data\\), not the .iso file.");
        return 0;
    }
    snprintf(xbe, sizeof xbe, "%s\\default.xbe", dir);
    snprintf(data, sizeof data, "%s\\data", dir);
    if (!file_exists(xbe)) {
        snprintf(msg, n, "No default.xbe in this folder. Pick the unpacked game folder (default.xbe and data\\), "
                 "not the .iso file.");
        return 0;
    }
    if (!read_xbe(xbe, &id, &entry, name, sizeof name)) {
        snprintf(msg, n, "default.xbe could not be read (not an Xbox executable?).");
        return 0;
    }
    if (!dir_exists(data)) {
        snprintf(msg, n, "Found %s, but the data\\ folder next to it is missing.", name);
        return 0;
    }
    if (id != TITLE_ID) {
        snprintf(msg, n, "This is %s (title %08X). This build needs SSX On Tour (45410082).",
                 *name ? name : "another game", id);
        return 0;
    }
    if ((entry ^ XBE_ENTRY_KEY_RETAIL) != VA(0x001A2C40) && (entry ^ XBE_ENTRY_KEY_DEBUG) != VA(0x001A2C40)) {
        snprintf(msg, n, "This is another build of SSX On Tour than this program was made for (" SSX3_BUILD_NAME
                 "). docs/BRINGUP.md says what a port to it involves.");
        return 0;
    }
    snprintf(xbe, sizeof xbe, "%s\\%s", s_dir, GAME_EXE);
    snprintf(msg, n, file_exists(xbe) ? "Found %s (" SSX3_BUILD_NAME "). Ready to play."
             : "Found %s (" SSX3_BUILD_NAME "), but " GAME_EXE " is not next to the launcher.", name);
    return 1;
}

static void update_status(void)
{
    char dir[MAX_PATH], msg[256];
    GetDlgItemTextA(s_wnd, ID_PATH, dir, sizeof dir);
    s_game_ok = check_game(dir, msg, sizeof msg);
    SetDlgItemTextA(s_wnd, ID_STATUS, msg);
    EnableWindow(GetDlgItem(s_wnd, ID_PLAY), s_game_ok);
    InvalidateRect(GetDlgItem(s_wnd, ID_STATUS), NULL, TRUE);
}

static void browse(void)
{
    IFileOpenDialog *dlg = NULL;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IFileOpenDialog, (void **)&dlg)))
        return;
    {
        DWORD opt = 0;
        IFileOpenDialog_GetOptions(dlg, &opt);
        IFileOpenDialog_SetOptions(dlg, opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        IFileOpenDialog_SetTitle(dlg, L"Choose the SSX On Tour game folder (with default.xbe and data)");
    }
    if (SUCCEEDED(IFileOpenDialog_Show(dlg, s_wnd))) {
        IShellItem *it = NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(dlg, &it))) {
            PWSTR p = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
                char dir[MAX_PATH], xbe[MAX_PATH];
                WideCharToMultiByte(CP_ACP, 0, p, -1, dir, sizeof dir, NULL, NULL);
                CoTaskMemFree(p);
                /* Picked the disc's root with the game one level down? Use it. */
                snprintf(xbe, sizeof xbe, "%s\\default.xbe", dir);
                if (!file_exists(xbe)) {
                    char sub[MAX_PATH];
                    snprintf(sub, sizeof sub, "%s\\game\\default.xbe", dir);
                    if (file_exists(sub))
                        strncat(dir, "\\game", sizeof dir - strlen(dir) - 1);
                }
                SetDlgItemTextA(s_wnd, ID_PATH, dir);
                update_status();
            }
            IShellItem_Release(it);
        }
    }
    IFileOpenDialog_Release(dlg);
}

/* ---- controllers --------------------------------------------------------- */

static void update_pads(void)
{
    DWORD i;
    for (i = 0; i < 4; i++) {
        char t[160], pad[128];
        if (sdl_pads_describe(i, pad, sizeof pad)) {
            snprintf(t, sizeof t, "Player %lu:  %s", (unsigned long)i + 1, pad);
        } else if (i == 0) {
            snprintf(t, sizeof t, "Player 1:  keyboard (no controller connected)");
        } else {
            snprintf(t, sizeof t, "Player %lu:  -", (unsigned long)i + 1);
        }
        SetDlgItemTextA(s_wnd, ID_PAD0 + i, t);
    }
}

/* ---- settings ------------------------------------------------------------ */

static int ini_int(const char *key, int def)
{
    return (int)GetPrivateProfileIntA("launcher", key, def, s_ini);
}

static void ini_set_int(const char *key, int v)
{
    char b[16];
    snprintf(b, sizeof b, "%d", v);
    WritePrivateProfileStringA("launcher", key, b, s_ini);
}

static int slider_pct(int i)
{
    return PCT_MIN + PCT_STEP * (int)SendDlgItemMessageA(s_wnd, k_sliders[i].id, TBM_GETPOS, 0, 0);
}

static void slider_text(int i)
{
    char t[48];
    int v = slider_pct(i);
    snprintf(t, sizeof t, "%d%%  %s", v, v >= k_sliders[i].tricky ? "Tricky!!"
             : v >= k_sliders[i].line ? "High" : "");
    SetDlgItemTextA(s_wnd, k_sliders[i].id_pct, t);
    InvalidateRect(GetDlgItem(s_wnd, k_sliders[i].id), NULL, FALSE);
}

/* The groove: yellow up to the thumb, orange from the line on, red from tricky on; paler past the thumb. */
static void band(HDC dc, int x0, int y0, int x1, int y1, COLORREF c)
{
    RECT r;
    HBRUSH b = CreateSolidBrush(c);
    SetRect(&r, x0, y0, x1, y1);
    if (x1 > x0)
        FillRect(dc, &r, b);
    DeleteObject(b);
}

static LRESULT slider_draw(const NMCUSTOMDRAW *cd, int i)
{
    RECT ch, th;
    int x0, x1, xk, xm, xr, xn, ym, t = S(2);
    if (cd->dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
    if (cd->dwDrawStage != CDDS_ITEMPREPAINT || cd->dwItemSpec != TBCD_CHANNEL)
        return CDRF_DODEFAULT;
    SendMessageA(cd->hdr.hwndFrom, TBM_GETCHANNELRECT, 0, (LPARAM)&ch);
    SendMessageA(cd->hdr.hwndFrom, TBM_GETTHUMBRECT, 0, (LPARAM)&th);
    /* The thumb's middle travels from half a thumb inside one end to the other. */
    x0 = ch.left + (th.right - th.left) / 2;
    x1 = ch.right - (th.right - th.left) / 2;
    xk = (th.left + th.right) / 2;
    xm = x0 + MulDiv(x1 - x0, k_sliders[i].line - PCT_MIN, k_sliders[i].most - PCT_MIN);
    xr = x0 + MulDiv(x1 - x0, k_sliders[i].tricky - PCT_MIN, k_sliders[i].most - PCT_MIN);
    xn = x0 + MulDiv(x1 - x0, PCT_GAME - PCT_MIN, k_sliders[i].most - PCT_MIN);
    ym = (ch.top + ch.bottom) / 2;
    band(cd->hdc, ch.left, ym - t, xm, ym + t, RGB(205, 210, 218));
    band(cd->hdc, xm, ym - t, xr, ym + t, RGB(250, 215, 175));
    band(cd->hdc, xr, ym - t, ch.right, ym + t, RGB(240, 190, 185));
    band(cd->hdc, ch.left, ym - t, xk < xm ? xk : xm, ym + t, RGB(250, 190, 40));
    band(cd->hdc, xm, ym - t, xk < xr ? xk : xr, ym + t, RGB(240, 120, 0));
    band(cd->hdc, xr, ym - t, xk, ym + t, RGB(215, 35, 25));
    band(cd->hdc, xn - S(1), ym - S(7), xn + S(1), ym + S(7), RGB(130, 138, 150));
    band(cd->hdc, xm - S(1), ym - S(10), xm + S(1), ym + S(10), RGB(240, 120, 0));
    band(cd->hdc, xr - S(1), ym - S(10), xr + S(1), ym + S(10), RGB(215, 35, 25));
    return CDRF_SKIPDEFAULT;
}

/* A monitor's refresh rate; 0 if Windows does not say. */
static int hz_of(const char *device)
{
    DEVMODEA dm;
    ZeroMemory(&dm, sizeof dm);
    dm.dmSize = sizeof dm;
    return EnumDisplaySettingsA(device, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1
         ? (int)dm.dmDisplayFrequency : 0;
}

/* That of the monitor the launcher is on; 60 if unknown. */
static int monitor_hz(void)
{
    MONITORINFOEXA mi;
    int hz = 0;
    ZeroMemory(&mi, sizeof mi);
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(MonitorFromWindow(s_wnd, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&mi))
        hz = hz_of(mi.szDevice);
    return hz ? hz : 60;
}

/* That of the fastest monitor in use, which the game can be moved to; 0 if unknown. */
static int fastest_hz(void)
{
    DISPLAY_DEVICEA dd;
    DWORD i;
    int hz, most = 0;
    for (i = 0; ; i++) {
        ZeroMemory(&dd, sizeof dd);
        dd.cb = sizeof dd;
        if (!EnumDisplayDevicesA(NULL, i, &dd, 0))
            return most;
        if ((dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && (hz = hz_of(dd.DeviceName)) > most)
            most = hz;
    }
}

/* A folder next to the launcher, or beside the folder it is in (build\ in a
 * clone), that holds `file` (NULL: any). 0 = neither does. */
static int find_near(const char *folder, const char *file, char *out, size_t n)
{
    static const char *const up[] = {"", "\\.."};
    int i;
    for (i = 0; i < 2; i++) {
        char rel[MAX_PATH], full[MAX_PATH], probe[MAX_PATH];
        DWORD len;
        snprintf(rel, sizeof rel, "%s%s\\%s", s_dir, up[i], folder);
        len = GetFullPathNameA(rel, sizeof full, full, NULL);
        if (!len || len >= sizeof full)
            continue;
        snprintf(probe, sizeof probe, "%s\\%s", full, file ? file : "");
        if (file ? file_exists(probe) : GetFileAttributesA(full) != INVALID_FILE_ATTRIBUTES) {
            snprintf(out, n, "%s", full);
            return 1;
        }
    }
    return 0;
}

/* ---- asset mods (docs/MODS.md) --------------------------------------------
 * The folders in mods\, a column of its own when there are any. A tick is a
 * line in mods\load-order.txt, written when something changed. */
static ModEntry s_mods[MODS_LIST_MAX];
static int s_nmods, s_mods_changed, s_mods_filling;
static char s_mods_dir[MAX_PATH];

static void mods_scan(void)
{
    DWORD len = GetEnvironmentVariableA("RECOMP_MODS_DIR", s_mods_dir, sizeof s_mods_dir);
    if (len < sizeof s_mods_dir && (len || find_near("mods", "load-order.txt", s_mods_dir, sizeof s_mods_dir)
                                    || find_near("mods", NULL, s_mods_dir, sizeof s_mods_dir)))
        s_nmods = mods_list_scan(s_mods_dir, s_mods, MODS_LIST_MAX);
    if (s_nmods < 0)                    /* load-order.txt cannot be read: no list, and nothing to save */
        s_nmods = 0;
}

static void mods_show(int selected)
{
    HWND lv = GetDlgItem(s_wnd, ID_MODS);
    int i;
    s_mods_filling = 1;
    ListView_DeleteAllItems(lv);
    for (i = 0; i < s_nmods; i++) {
        LVITEMA it = {0};
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = s_mods[i].label;
        SendMessageA(lv, LVM_INSERTITEMA, 0, (LPARAM)&it);
        ListView_SetCheckState(lv, i, s_mods[i].on);
    }
    if (selected >= 0) {
        ListView_SetItemState(lv, selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(lv, selected, FALSE);
    }
    s_mods_filling = 0;
}

static void mods_ticked(const NMLISTVIEW *n)
{
    if (s_mods_filling || !(n->uChanged & LVIF_STATE) || !((n->uOldState ^ n->uNewState) & LVIS_STATEIMAGEMASK)
        || n->iItem < 0 || n->iItem >= s_nmods)
        return;
    s_mods[n->iItem].on = ListView_GetCheckState(GetDlgItem(s_wnd, ID_MODS), n->iItem) != 0;
    s_mods_changed = 1;
}

static void mods_move(int by)
{
    int i = ListView_GetNextItem(GetDlgItem(s_wnd, ID_MODS), -1, LVNI_SELECTED), to = i + by;
    ModEntry m;
    if (i < 0 || to < 0 || to >= s_nmods)
        return;
    m = s_mods[i];
    s_mods[i] = s_mods[to];
    s_mods[to] = m;
    s_mods_changed = 1;
    mods_show(to);
}

static void mods_save(void)
{
    if (!s_mods_changed)
        return;
    s_mods_changed = 0;
    if (!mods_list_save(s_mods_dir, s_mods, s_nmods))
        MessageBoxA(s_wnd, "The mods were not changed: mods\\load-order.txt cannot be written.",
                    "SSX On Tour", MB_ICONWARNING);
}

static void load_settings(void)
{
    char dir[MAX_PATH] = "", xbe[MAX_PATH + 16];
    GetPrivateProfileStringA("launcher", "game_dir", "", dir, sizeof dir, s_ini);
    snprintf(xbe, sizeof xbe, "%s\\default.xbe", dir);
    if (!*dir || !file_exists(xbe))     /* first run, or the files have moved */
        find_near("game", "default.xbe", dir, sizeof dir);
    SetDlgItemTextA(s_wnd, ID_PATH, dir);
    SendDlgItemMessageA(s_wnd, ID_RES, CB_SETCURSEL, ini_int("resolution", 0), 0);
    SendDlgItemMessageA(s_wnd, ID_ASPECT, CB_SETCURSEL, ini_int("aspect", 0), 0);
    SendDlgItemMessageA(s_wnd, ID_MSAA, CB_SETCURSEL, ini_int("msaa", 2), 0);
    SendDlgItemMessageA(s_wnd, ID_ANISO, CB_SETCURSEL, ini_int("aniso", 3), 0);
    SendDlgItemMessageA(s_wnd, ID_FRAMERATE, CB_SETCURSEL, ini_int("frame_rate", 1), 0);
    SendDlgItemMessageA(s_wnd, ID_AUDIO, CB_SETCURSEL, ini_int("audio_output", 0), 0);
    {
        int i;
        for (i = 0; i < SLIDERS; i++) {         /* the slider keeps a value in its range */
            SendDlgItemMessageA(s_wnd, k_sliders[i].id, TBM_SETPOS, TRUE,
                                (ini_int(k_sliders[i].key, PCT_GAME) - PCT_MIN) / PCT_STEP);
            slider_text(i);
        }
    }
    CheckDlgButton(s_wnd, ID_FULLSCREEN, ini_int("fullscreen", 0));
    CheckDlgButton(s_wnd, ID_CRT, ini_int("crt", 0));
    CheckDlgButton(s_wnd, ID_SOFTSHADOWS, ini_int("soft_shadows", 1));
    CheckDlgButton(s_wnd, ID_INK, ini_int("ink", 0));
    CheckDlgButton(s_wnd, ID_FPS, ini_int("fps_counter", 0));
    CheckDlgButton(s_wnd, ID_HUDEDGES, ini_int("hud_edges", 1));
    CheckDlgButton(s_wnd, ID_SKIPINTRO, ini_int("skip_intro", 1));
    SendDlgItemMessageA(s_wnd, ID_LOGLEVEL, CB_SETCURSEL, ini_int("log_level", 2), 0);
    update_status();
}

static void save_settings(void)
{
    char dir[MAX_PATH];
    GetDlgItemTextA(s_wnd, ID_PATH, dir, sizeof dir);
    WritePrivateProfileStringA("launcher", "game_dir", dir, s_ini);
    ini_set_int("resolution", (int)SendDlgItemMessageA(s_wnd, ID_RES, CB_GETCURSEL, 0, 0));
    ini_set_int("aspect", (int)SendDlgItemMessageA(s_wnd, ID_ASPECT, CB_GETCURSEL, 0, 0));
    ini_set_int("msaa", (int)SendDlgItemMessageA(s_wnd, ID_MSAA, CB_GETCURSEL, 0, 0));
    ini_set_int("aniso", (int)SendDlgItemMessageA(s_wnd, ID_ANISO, CB_GETCURSEL, 0, 0));
    ini_set_int("frame_rate", (int)SendDlgItemMessageA(s_wnd, ID_FRAMERATE, CB_GETCURSEL, 0, 0));
    ini_set_int("audio_output", (int)SendDlgItemMessageA(s_wnd, ID_AUDIO, CB_GETCURSEL, 0, 0));
    {
        int i;
        for (i = 0; i < SLIDERS; i++)
            ini_set_int(k_sliders[i].key, slider_pct(i));
    }
    ini_set_int("fullscreen", IsDlgButtonChecked(s_wnd, ID_FULLSCREEN) == BST_CHECKED);
    ini_set_int("crt", IsDlgButtonChecked(s_wnd, ID_CRT) == BST_CHECKED);
    ini_set_int("soft_shadows", IsDlgButtonChecked(s_wnd, ID_SOFTSHADOWS) == BST_CHECKED);
    ini_set_int("ink", IsDlgButtonChecked(s_wnd, ID_INK) == BST_CHECKED);
    ini_set_int("fps_counter", IsDlgButtonChecked(s_wnd, ID_FPS) == BST_CHECKED);
    ini_set_int("hud_edges", IsDlgButtonChecked(s_wnd, ID_HUDEDGES) == BST_CHECKED);
    ini_set_int("skip_intro", IsDlgButtonChecked(s_wnd, ID_SKIPINTRO) == BST_CHECKED);
    ini_set_int("log_level", (int)SendDlgItemMessageA(s_wnd, ID_LOGLEVEL, CB_GETCURSEL, 0, 0));
    mods_save();
}

/* ---- launch -------------------------------------------------------------- */

static void play(void)
{
    char exe[MAX_PATH], dir[MAX_PATH], cmd[MAX_PATH + 2];
    int res = (int)SendDlgItemMessageA(s_wnd, ID_RES, CB_GETCURSEL, 0, 0);
    int asp = (int)SendDlgItemMessageA(s_wnd, ID_ASPECT, CB_GETCURSEL, 0, 0);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    snprintf(exe, sizeof exe, "%s\\%s", s_dir, GAME_EXE);
    if (!file_exists(exe)) {
        MessageBoxA(s_wnd, GAME_EXE " was not found next to the launcher.\n"
                    "This is only the launcher: you build the game yourself from your own copy (docs/WINDOWS.md).\n"
                    "Then put launcher.exe in the build folder, next to " GAME_EXE ".",
                    "SSX On Tour", MB_ICONERROR);
        return;
    }
    save_settings();
    GetDlgItemTextA(s_wnd, ID_PATH, dir, sizeof dir);
    /* The game's settings, inherited through the environment. */
    SetEnvironmentVariableA("RECOMP_GAME_DIR", dir);
    SetEnvironmentVariableA("RECOMP_KEYBOARD", "1");
    {
        /* Asset mods (docs/MODS.md): the game itself looks only in its
         * working directory, which is the launcher's folder. */
        char mods[MAX_PATH];
        if (!GetEnvironmentVariableA("RECOMP_MODS_DIR", NULL, 0)
            && find_near("mods", "load-order.txt", mods, sizeof mods))
            SetEnvironmentVariableA("RECOMP_MODS_DIR", mods);
    }
    SetEnvironmentVariableA("RECOMP_SETTINGS_INI", s_ini);      /* the game's own menu saves there */
    SetEnvironmentVariableA("RECOMP_RES", res > 0 && res < (int)(sizeof k_res / sizeof k_res[0])
                                          ? k_res[res].value : NULL);
    SetEnvironmentVariableA("RECOMP_WIDESCREEN", asp >= 0 && asp < (int)(sizeof k_aspect / sizeof k_aspect[0])
                                                 ? k_aspect[asp].value : "auto");
    {
        int aa = (int)SendDlgItemMessageA(s_wnd, ID_MSAA, CB_GETCURSEL, 0, 0);
        SetEnvironmentVariableA("RECOMP_MSAA", aa >= 0 && aa < (int)(sizeof k_msaa / sizeof k_msaa[0])
                                               ? k_msaa[aa].value : NULL);
        aa = (int)SendDlgItemMessageA(s_wnd, ID_ANISO, CB_GETCURSEL, 0, 0);
        SetEnvironmentVariableA("RECOMP_ANISO", aa >= 0 && aa < (int)(sizeof k_aniso / sizeof k_aniso[0])
                                                ? k_aniso[aa].value : NULL);
        aa = (int)SendDlgItemMessageA(s_wnd, ID_AUDIO, CB_GETCURSEL, 0, 0);
        SetEnvironmentVariableA("RECOMP_AUDIO_CHANNELS", aa >= 0 && aa < (int)(sizeof k_audio / sizeof k_audio[0])
                                                         ? k_audio[aa].value : NULL);
    }
    {
        int fr = (int)SendDlgItemMessageA(s_wnd, ID_FRAMERATE, CB_GETCURSEL, 0, 0);
        const char *v = fr >= 0 && fr < (int)(sizeof k_framerate / sizeof k_framerate[0]) ? k_framerate[fr].value : NULL;
        int fps30 = v && !strcmp(v, "30");
        char hz[16];
        SetEnvironmentVariableA("RECOMP_FPS30", fps30 ? "1" : NULL);
        if (fps30)
            v = NULL;
        if (v && !*v) {                 /* 90 to 240 Hz; the game's own 60 on a slower one, 240 on a faster */
            snprintf(hz, sizeof hz, "%d", monitor_hz());
            v = hz;
        } else if (v && !(GetEnvironmentVariableA("RECOMP_VSYNC", hz, sizeof hz) && hz[0] == '0')) {
            /* With vsync (off only by hand) no more images than the monitor's
             * rate are seen, and the others cost the game frames. A rate one
             * above it is the same one: Windows calls 119.88 Hz 119. */
            int want = atoi(v) ? atoi(v) : 240, most = fastest_hz();
            if (most && want > most + 1) {
                snprintf(hz, sizeof hz, "%d", most);
                v = hz;
            }
        }
        SetEnvironmentVariableA("RECOMP_FPS", v);
    }
    {
        int i;
        for (i = 0; i < SLIDERS; i++) {
            char pct[8];
            snprintf(pct, sizeof pct, "%d", slider_pct(i));
            SetEnvironmentVariableA(k_sliders[i].var, pct);
        }
    }
    SetEnvironmentVariableA("RECOMP_FULLSCREEN", IsDlgButtonChecked(s_wnd, ID_FULLSCREEN) ? "1" : NULL);
    SetEnvironmentVariableA("RECOMP_CRT", IsDlgButtonChecked(s_wnd, ID_CRT) ? "1" : NULL);
    SetEnvironmentVariableA("RECOMP_SOFT_SHADOWS", IsDlgButtonChecked(s_wnd, ID_SOFTSHADOWS) ? "1" : NULL);
    SetEnvironmentVariableA("RECOMP_INK", IsDlgButtonChecked(s_wnd, ID_INK) ? "1" : NULL);
    {
        /* Set in the game's own menu, which saves to the same ini: 0..4 = 0..100 %. */
        static const char *const keys[] = {"ink_color", "ink_sharpen", "ink_lines"};
        static const char *const vars[] = {"RECOMP_INK_COLOR", "RECOMP_INK_SHARPEN", "RECOMP_INK_LINES"};
        int i;
        for (i = 0; i < 3; i++) {
            char pct[8];
            int v = ini_int(keys[i], 4);
            snprintf(pct, sizeof pct, "%d", (v < 0 || v > 4 ? 4 : v) * 25);
            SetEnvironmentVariableA(vars[i], pct);
        }
    }
    SetEnvironmentVariableA("RECOMP_FPS_OVERLAY", IsDlgButtonChecked(s_wnd, ID_FPS) ? "1" : NULL);
    SetEnvironmentVariableA("RECOMP_HUD_EDGES", IsDlgButtonChecked(s_wnd, ID_HUDEDGES) ? NULL : "0");
    SetEnvironmentVariableA("RECOMP_SKIP_INTRO", IsDlgButtonChecked(s_wnd, ID_SKIPINTRO) ? "1" : "0");
    {
        int ll = (int)SendDlgItemMessageA(s_wnd, ID_LOGLEVEL, CB_GETCURSEL, 0, 0);
        SetEnvironmentVariableA("RECOMP_LOG_LEVEL", ll >= 0 && ll < (int)(sizeof k_loglevel / sizeof k_loglevel[0])
                                                    ? k_loglevel[ll].value : NULL);
    }

    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    snprintf(cmd, sizeof cmd, "\"%s\"", exe);
    if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, s_dir, &si, &pi)) {
        char m[256];
        snprintf(m, sizeof m, "Could not start " GAME_EXE " (error %lu).", GetLastError());
        MessageBoxA(s_wnd, m, "SSX On Tour", MB_ICONERROR);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    DestroyWindow(s_wnd);
}

static void open_logs(void)
{
    /* The game writes its log to logs\ beside the game folder when it is
     * not started from a console (main.c). */
    char dir[MAX_PATH], logs[MAX_PATH], *slash;
    GetDlgItemTextA(s_wnd, ID_PATH, dir, sizeof dir);
    GetFullPathNameA(*dir ? dir : s_dir, sizeof logs, logs, NULL);
    if (*dir && (slash = strrchr(logs, '\\')) != NULL)
        *slash = 0;
    strncat(logs, "\\logs", sizeof logs - strlen(logs) - 1);
    if (!dir_exists(logs)) {
        MessageBoxA(s_wnd, "No logs yet: they appear after the game has run once.", "SSX On Tour",
                    MB_ICONINFORMATION);
        return;
    }
    {
        /* the folder with this session's file selected (logs\latest.txt) */
        char lp[MAX_PATH + 16], name[MAX_PATH], arg[2 * MAX_PATH];
        FILE *f;
        size_t n = 0;
        snprintf(lp, sizeof lp, "%s\\latest.txt", logs);
        if ((f = fopen(lp, "r")) != NULL) {
            if (fgets(name, sizeof name, f))
                n = strcspn(name, "\r\n");
            fclose(f);
        }
        if (n) {
            name[n] = 0;
            snprintf(arg, sizeof arg, "/select,\"%s\\%s\"", logs, name);
            if ((INT_PTR)ShellExecuteA(s_wnd, "open", "explorer.exe", arg, NULL, SW_SHOWNORMAL) > 32)
                return;
        }
    }
    ShellExecuteA(s_wnd, "open", logs, NULL, NULL, SW_SHOWNORMAL);
}

/* ---- window -------------------------------------------------------------- */

static HWND add(const char *cls, const char *text, DWORD style, int id, int x, int y, int w, int h, HFONT f)
{
    HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h),
                             s_wnd, (HMENU)(INT_PTR)id, s_inst, NULL);
    SendMessageA(c, WM_SETFONT, (WPARAM)f, TRUE);
    return c;
}

static void make_fonts(void)
{
    NONCLIENTMETRICSA m;
    LOGFONTA lf;
    m.cbSize = sizeof m;
    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof m, &m, 0);
    lf = m.lfMessageFont;
    lf.lfHeight = -MulDiv(9, s_dpi, 72);
    s_font = CreateFontIndirectA(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    s_bold = CreateFontIndirectA(&lf);
    lf.lfHeight = -MulDiv(16, s_dpi, 72);
    lf.lfWeight = FW_BOLD;
    s_title = CreateFontIndirectA(&lf);
}

static void build(void)
{
    int y = 14, i, wide = 520;
    HWND cb;
    char auto_res[96], auto_hz[64];
    add("STATIC", "SSX On Tour", 0, -1, 20, y, 300, 30, s_title);
    add("STATIC", "static recompilation for Windows", 0, -1, 170, y + 11, 300, 18, s_font);
    y += 44;

    add("STATIC", "Game files", 0, -1, 20, y, 400, 18, s_bold);
    y += 22;
    add("EDIT", "", WS_BORDER | ES_AUTOHSCROLL, ID_PATH, 20, y, 382, 24, s_font);
    add("BUTTON", "Browse...", BS_PUSHBUTTON | WS_TABSTOP, ID_BROWSE, 410, y - 1, 90, 26, s_font);
    y += 30;
    add("STATIC", "", 0, ID_STATUS, 20, y, 480, 34, s_font);
    y += 40;

    add("STATIC", "Display", 0, -1, 20, y, 400, 18, s_bold);
    y += 24;
    add("STATIC", "Resolution", 0, -1, 20, y + 4, 110, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_RES, 140, y, 260, 200, s_font);
    snprintf(auto_res, sizeof auto_res, "Auto (your monitor: %dp)", GetSystemMetrics(SM_CYSCREEN));
    for (i = 0; i < (int)(sizeof k_res / sizeof k_res[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)(i ? k_res[i].label : auto_res));
    y += 30;
    add("STATIC", "Aspect ratio", 0, -1, 20, y + 4, 110, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_ASPECT, 140, y, 260, 200, s_font);
    for (i = 0; i < (int)(sizeof k_aspect / sizeof k_aspect[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)k_aspect[i].label);
    y += 30;
    add("STATIC", "Anti-aliasing", 0, -1, 20, y + 4, 110, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_MSAA, 140, y, 260, 200, s_font);
    for (i = 0; i < (int)(sizeof k_msaa / sizeof k_msaa[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)k_msaa[i].label);
    y += 30;
    add("STATIC", "Texture filtering", 0, -1, 20, y + 4, 115, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_ANISO, 140, y, 260, 200, s_font);
    for (i = 0; i < (int)(sizeof k_aniso / sizeof k_aniso[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)k_aniso[i].label);
    y += 30;
    add("STATIC", "Frame rate", 0, -1, 20, y + 4, 115, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_FRAMERATE, 140, y, 260, 200, s_font);
    i = monitor_hz();
    snprintf(auto_hz, sizeof auto_hz, i > 61 && i < 90 ? "Match the monitor (%d Hz: 60)"
             : i > 240 ? "Match the monitor (%d Hz: 240)" : "Match the monitor (%d Hz)", i);
    for (i = 0; i < (int)(sizeof k_framerate / sizeof k_framerate[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)(i == 2 ? auto_hz : k_framerate[i].label));
    y += 30;
    add("STATIC", "Audio output", 0, -1, 20, y + 4, 115, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_AUDIO, 140, y, 260, 200, s_font);
    for (i = 0; i < (int)(sizeof k_audio / sizeof k_audio[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)k_audio[i].label);
    for (i = 0; i < SLIDERS; i++) {
        y += 30;
        add("STATIC", k_sliders[i].label, 0, -1, 20, y + 4, 115, 20, s_font);
        cb = add(TRACKBAR_CLASSA, "", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, k_sliders[i].id, 134, y, 184, 26, s_font);
        SendMessageA(cb, TBM_SETRANGE, FALSE, MAKELPARAM(0, (k_sliders[i].most - PCT_MIN) / PCT_STEP));
        SendMessageA(cb, TBM_SETPAGESIZE, 0, 5);
        add("STATIC", "", 0, k_sliders[i].id_pct, 324, y + 4, 194, 20, s_font);
    }
    y += 32;
    add("BUTTON", "Fullscreen (F11 toggles in game)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_FULLSCREEN, 20, y, 300, 22, s_font);
    y += 24;
    add("BUTTON", "CRT TV shader (needs a resolution above 480p)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CRT, 20, y, 400, 22, s_font);
    y += 24;
    add("BUTTON", "Soft player shadows", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SOFTSHADOWS, 20, y, 400, 22, s_font);
    y += 24;
    add("BUTTON", "Ink && Color (outlines and richer colours; 60 FPS only)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_INK, 20, y, 400, 22, s_font);
    y += 24;
    add("BUTTON", "FPS counter (F3 toggles in game)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_FPS, 20, y, 300, 22, s_font);
    y += 24;
    add("BUTTON", "HUD at the screen edges (widescreen)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_HUDEDGES,
        20, y, 480, 22, s_font);
    y += 34;

    add("STATIC", "Game", 0, -1, 20, y, 400, 18, s_bold);
    y += 24;
    add("BUTTON", "Skip the intro movies", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SKIPINTRO, 20, y, 300, 22, s_font);
    y += 24;
    add("STATIC", "Log detail", 0, -1, 20, y + 4, 115, 20, s_font);
    cb = add("COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_LOGLEVEL, 140, y, 260, 200, s_font);
    for (i = 0; i < (int)(sizeof k_loglevel / sizeof k_loglevel[0]); i++)
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)k_loglevel[i].label);
    SendMessageA(cb, CB_SETCURSEL, 2, 0);
    y += 38;

    add("STATIC", "Controllers", 0, -1, 20, y, 400, 18, s_bold);
    y += 22;
    for (i = 0; i < 4; i++, y += 21)
        add("STATIC", "", 0, ID_PAD0 + i, 20, y, 480, 20, s_font);
    add("STATIC", "Plug in controllers before pressing Play; two or more enable Multi Play. "
        "The keyboard always works as player 1 (keys.ini).", 0, ID_KEYS, 20, y + 2, 480, 34, s_font);
    y += 46;

    add("BUTTON", "Open logs", BS_PUSHBUTTON | WS_TABSTOP, ID_LOGS, 20, y, 100, 30, s_font);
    add("BUTTON", "Play", BS_DEFPUSHBUTTON | WS_TABSTOP, ID_PLAY, 380, y, 120, 30, s_bold);
    y += 46;
    mods_scan();
    if (s_nmods) {
        LVCOLUMNA col = {0};
        add("STATIC", "Mods", 0, -1, 530, 58, 270, 18, s_bold);
        cb = add(WC_LISTVIEWA, "", WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                 ID_MODS, 530, 80, 290, 260, s_font);
        ListView_SetExtendedListViewStyle(cb, LVS_EX_CHECKBOXES | LVS_EX_LABELTIP);
        col.mask = LVCF_WIDTH;
        col.cx = S(286) - GetSystemMetrics(SM_CXVSCROLL);
        SendMessageA(cb, LVM_INSERTCOLUMNA, 0, (LPARAM)&col);
        add("BUTTON", "Move up", BS_PUSHBUTTON | WS_TABSTOP, ID_MODUP, 530, 346, 90, 26, s_font);
        add("BUTTON", "Move down", BS_PUSHBUTTON | WS_TABSTOP, ID_MODDOWN, 626, 346, 90, 26, s_font);
        add("STATIC", "Where two mods change the same thing, the lower one wins.", 0, -1, 530, 378, 290, 34, s_font);
        mods_show(-1);
        wide = 840;
    }
    {
        RECT r = {0, 0, S(wide), S(y)};
        AdjustWindowRectEx(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
        SetWindowPos(s_wnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_BROWSE: browse(); return 0;
        case ID_PATH:
            if (HIWORD(w) == EN_CHANGE)
                update_status();
            return 0;
        case ID_PLAY: if (s_game_ok) play(); return 0;
        case ID_LOGS: open_logs(); return 0;
        case ID_MODUP: mods_move(-1); return 0;
        case ID_MODDOWN: mods_move(1); return 0;
        }
        break;
    case WM_HSCROLL: {
        int i;
        for (i = 0; i < SLIDERS; i++)
            if ((HWND)l == GetDlgItem(h, k_sliders[i].id))
                slider_text(i);
        return 0;
    }
    case WM_NOTIFY: {
        const NMHDR *n = (const NMHDR *)l;
        int i;
        for (i = 0; n->code == NM_CUSTOMDRAW && i < SLIDERS; i++)
            if (n->idFrom == (UINT_PTR)k_sliders[i].id)
                return slider_draw((const NMCUSTOMDRAW *)l, i);
        if (n->idFrom == ID_MODS && n->code == LVN_ITEMCHANGED)
            mods_ticked((const NMLISTVIEW *)l);
        break;
    }
    case WM_TIMER:
        update_pads();
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)w;
        SetBkMode(dc, TRANSPARENT);
        if ((HWND)l == GetDlgItem(h, ID_STATUS))
            SetTextColor(dc, s_game_ok ? RGB(0, 120, 40) : RGB(190, 40, 30));
        {
            int i;
            for (i = 0; i < SLIDERS; i++)
                if ((HWND)l == GetDlgItem(h, k_sliders[i].id_pct) && slider_pct(i) >= k_sliders[i].line)
                    SetTextColor(dc, slider_pct(i) >= k_sliders[i].tricky ? RGB(215, 35, 25) : RGB(205, 100, 0));
        }
        return (LRESULT)s_bg;
    }
    case WM_CLOSE:
        save_settings();
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    WNDCLASSA wc;
    MSG msg;
    char *slash;
    HDC dc;
    (void)prev; (void)cmdline;

    s_inst = inst;
    {
        /* Sharp text on high-DPI screens. */
        typedef BOOL (WINAPI *sdpi_t)(HANDLE);
        sdpi_t f = (sdpi_t)GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDpiAwarenessContext");
        if (!f || !f((HANDLE)-4))       /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
            SetProcessDPIAware();
    }
    dc = GetDC(NULL);
    s_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    {
        /* The window does not scroll: on a small screen with a large scale (1080p at 150 %) it is
         * drawn smaller instead, so that Play stays on the screen. About 900 units with the frame. */
        RECT wa;
        int most = SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0) ? MulDiv(wa.bottom - wa.top, 96, 900) : s_dpi;
        if (s_dpi > most) s_dpi = most < 72 ? 72 : most;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitCommonControls();

    GetModuleFileNameA(NULL, s_dir, sizeof s_dir);
    if ((slash = strrchr(s_dir, '\\')) != NULL)
        *slash = 0;
    snprintf(s_ini, sizeof s_ini, "%s\\launcher.ini", s_dir);

    s_bg = GetSysColorBrush(COLOR_WINDOW);
    make_fonts();
    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hbrBackground = s_bg;
    wc.lpszClassName = "SSXOnTourLauncher";
    RegisterClassA(&wc);
    s_wnd = CreateWindowExA(0, wc.lpszClassName, "SSX On Tour Launcher",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                            CW_USEDEFAULT, CW_USEDEFAULT, S(520), S(600), NULL, NULL, inst, NULL);
    if (!s_wnd)
        return 1;
    build();
    load_settings();
    SetTimer(s_wnd, ID_TIMER, 1000, NULL);
    {
        /* centre on the screen */
        RECT r, wa;
        GetWindowRect(s_wnd, &r);
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
        SetWindowPos(s_wnd, NULL, wa.left + ((wa.right - wa.left) - (r.right - r.left)) / 2,
                     wa.top + ((wa.bottom - wa.top) - (r.bottom - r.top)) / 2, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER);
    }
    ShowWindow(s_wnd, show);
    UpdateWindow(s_wnd);
    update_pads();              /* the first call waits for SDL to start */
    SetFocus(GetDlgItem(s_wnd, s_game_ok ? ID_PLAY : ID_BROWSE));
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageA(s_wnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    CoUninitialize();
    return 0;
}
