/* The launcher's asset mod list (mods_list.h). */
#include "mods_list.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define strcasecmp _stricmp
#define SAME_NAME(a, b) (!_stricmp(a, b))
#else
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#define SAME_NAME(a, b) (!strcmp(a, b))
#endif

/* A mod that is off keeps its place: a comment to the game. */
#define OFF "#off "

static int is_dir(const char *p)
{
#ifdef _WIN32
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* The game's rule (kernel_mods.c): one folder, no separators, no "..". A
 * stricter rule here would drop a mod the game applies when Play saves. But a
 * name that the file can't hold is none: '#' begins a comment, blanks at the
 * ends are cut. */
static int name_ok(const char *s)
{
    size_t n = strlen(s);
    if (!n || *s == '#' || strchr(" \t", *s) || strchr(" \t", s[n - 1]) || strpbrk(s, "\r\n"))
        return 0;
    return !strchr(s, '/') && !strchr(s, '\\') && !strstr(s, "..");
}

static int add(const char *dir, const char *name, int on, ModEntry *mods, int n, int max)
{
    char path[1200], l1[128] = "", l2[160] = "";
    FILE *f;
    ModEntry *m;
    int i;
    for (i = 0; i < n; i++)
        if (SAME_NAME(mods[i].name, name))
            return n;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (n == max || !name_ok(name) || strlen(name) >= sizeof mods[0].name || !is_dir(path))
        return n;
    m = &mods[n];
    snprintf(m->name, sizeof m->name, "%s", name);
    m->on = on;
    snprintf(path, sizeof path, "%s/%s/mod.txt", dir, name);
    if ((f = fopen(path, "r"))) {
        if (fgets(l1, sizeof l1, f))
            l1[strcspn(l1, "\r\n")] = 0;
        if (fgets(l2, sizeof l2, f))
            l2[strcspn(l2, "\r\n")] = 0;
        fclose(f);
    }
    snprintf(m->label, sizeof m->label, "%s%s%s", *l1 ? l1 : name, *l2 ? ": " : "", l2);
    return n + 1;
}

static int by_name(const void *a, const void *b)
{
    return strcasecmp(((const ModEntry *)a)->name, ((const ModEntry *)b)->name);
}

/* load-order.txt as one string: "" without the file, NULL when it is there
 * but can't be read. */
static char *read_file(const char *dir)
{
    char path[1200], *text = NULL, *more;
    size_t n = 0, got, cap = 0;
    FILE *f;
    int ok;
    snprintf(path, sizeof path, "%s/load-order.txt", dir);
    errno = 0;
    if (!(f = fopen(path, "r")))
        return errno == ENOENT || errno == ENOTDIR ? (char *)calloc(1, 1) : NULL;
    do {
        if (!(more = (char *)realloc(text, (cap += 4096) + 1))) {
            fclose(f);
            free(text);
            return NULL;
        }
        text = more;
        n += got = fread(text + n, 1, cap - n, f);
    } while (got && n == cap);
    ok = !ferror(f);
    fclose(f);
    text[n] = 0;
    if (!ok) {
        free(text);
        return NULL;
    }
    return text;
}

/* The lines of load-order.txt; only_on: without those that are off. A mod
 * with both kinds of line is on, as in the game, and the ones that are off
 * (rest: how many are still to come that are on) never take the last places. */
static int read_order(const char *dir, const char *text, ModEntry *mods, int max, int only_on, const ModEntry *on, int non)
{
    char line[256];
    int n = 0, rest = non, i, was;
    while (*text) {
        size_t len = strcspn(text, "\n");
        char *s = line, *e;
        snprintf(line, sizeof line, "%.*s", len < sizeof line ? (int)len : (int)sizeof line - 1, text);
        text += len + (text[len] == '\n');
        while (*s == ' ' || *s == '\t')
            s++;
        e = s + strlen(s);
        while (e > s && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
            *--e = 0;
        if (!strncmp(s, OFF, sizeof OFF - 1)) {
            s += sizeof OFF - 1;
            for (i = 0; i < non && !SAME_NAME(on[i].name, s); i++)
                ;
            if (!only_on && i == non)
                n = add(dir, s, 0, mods, n, max - rest);
        } else if (*s != '#') {
            was = n;
            n = add(dir, s, 1, mods, n, max);
            rest -= n > was;
        }
    }
    return n;
}

int mods_list_scan(const char *dir, ModEntry *mods, int max)
{
    ModEntry *on = (ModEntry *)malloc((size_t)max * sizeof *on);
    char *text = read_file(dir);
    int n, unlisted;
    if (!on || !text) {
        free(on);
        free(text);
        return -1;
    }
    n = read_order(dir, text, on, max, 1, NULL, 0);
    n = read_order(dir, text, mods, max, 0, on, n);
    free(on);
    free(text);
    unlisted = n;
#ifdef _WIN32
    {
        WIN32_FIND_DATAA fd;
        HANDLE h;
        char path[1200];
        snprintf(path, sizeof path, "%s/*", dir);
        if ((h = FindFirstFileA(path, &fd)) != INVALID_HANDLE_VALUE) {
            do
                if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, ".."))
                    n = add(dir, fd.cFileName, 0, mods, n, max);
            while (FindNextFileA(h, &fd));
            FindClose(h);
        }
    }
#else
    {
        DIR *d;
        struct dirent *de;
        if ((d = opendir(dir))) {
            while ((de = readdir(d)))
                if (strcmp(de->d_name, ".") && strcmp(de->d_name, ".."))
                    n = add(dir, de->d_name, 0, mods, n, max);
            closedir(d);
        }
    }
#endif
    qsort(mods + unlisted, (size_t)(n - unlisted), sizeof *mods, by_name);
    return n;
}

int mods_list_save(const char *dir, const ModEntry *mods, int n)
{
    char path[1200];
    FILE *f;
    int i;
    if (!is_dir(dir))
        return 0;
    snprintf(path, sizeof path, "%s/load-order.txt", dir);
    if (!(f = fopen(path, "w")))
        return 0;
    fprintf(f, "# Enabled asset mods, one folder name per line; a later line wins (written by the launcher)\n");
    for (i = 0; i < n; i++)
        fprintf(f, "%s%s\n", mods[i].on ? "" : OFF, mods[i].name);
    return fclose(f) == 0;
}
