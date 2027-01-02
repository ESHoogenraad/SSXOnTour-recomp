/* src/launcher/mods_list.c: scan order, labels, skipped entries, save round trip. */
#include "../src/launcher/mods_list.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char root[256];

static void put(const char *rel, const char *text)
{
    char p[512];
    FILE *f;
    snprintf(p, sizeof p, "%s/%s", root, rel);
    if (!(f = fopen(p, "w"))) { perror(p); exit(2); }
    fputs(text, f);
    fclose(f);
}

static void dir(const char *rel)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, rel);
    mkdir(p, 0755);
}

static void slurp(const char *rel, char *out, size_t n)
{
    char p[512];
    FILE *f;
    size_t k = 0;
    snprintf(p, sizeof p, "%s/%s", root, rel);
    if ((f = fopen(p, "r"))) {
        k = fread(out, 1, n - 1, f);
        fclose(f);
    }
    out[k] = 0;
}

int main(void)
{
    ModEntry m[MODS_LIST_MAX];
    char text[512], missing[300];
    int n;
    snprintf(root, sizeof root, "%s/mods_list_test_%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    mkdir(root, 0755);
    dir("a"); dir("b"); dir("c"); dir(".beta");
    put("notdir", "x");
    put("a/mod.txt", "Name A\r\ndoes A\r\n");
    put("load-order.txt", "# comment\n  c  \nmissing\n../x\na\n.beta\n");

    n = mods_list_scan(root, m, MODS_LIST_MAX);
    CHECK(n == 4);
    CHECK(!strcmp(m[0].name, "c") && m[0].on);         /* load order first */
    CHECK(!strcmp(m[1].name, "a") && m[1].on);
    CHECK(!strcmp(m[2].name, ".beta") && m[2].on);     /* a dot name, as the game takes it */
    CHECK(!strcmp(m[3].name, "b") && !m[3].on);        /* then the rest, off */
    CHECK(!strcmp(m[1].label, "Name A: does A"));
    CHECK(!strcmp(m[3].label, "b"));

    m[0].on = 0;                                       /* c off */
    CHECK(mods_list_save(root, m, n) == 1);
    slurp("load-order.txt", text, sizeof text);
    CHECK(strstr(text, "\na\n") != NULL && strstr(text, "\n.beta\n") != NULL);
    CHECK(strstr(text, "\nc\n") == NULL && strstr(text, "\nb\n") == NULL);

    n = mods_list_scan(root, m, MODS_LIST_MAX);
    CHECK(n == 4);
    CHECK(!strcmp(m[0].name, "c") && !m[0].on);        /* off, in its old place */
    CHECK(!strcmp(m[1].name, "a") && m[1].on);
    CHECK(!strcmp(m[2].name, ".beta") && m[2].on);
    CHECK(!strcmp(m[3].name, "b") && !m[3].on);

    /* one mod on and off in the file: on, as in the game, and Play keeps it on */
    put("load-order.txt", "#off c\n#off a\nc\n");
    dir("#x"); dir(" y"); dir("two words");
    n = mods_list_scan(root, m, MODS_LIST_MAX);
    CHECK(n == 5);                                     /* not "#x" and " y": the file can't hold those */
    CHECK(!strcmp(m[0].name, "a") && !m[0].on);
    CHECK(!strcmp(m[1].name, "c") && m[1].on);
    CHECK(!strcmp(m[4].name, "two words"));
    m[4].on = 1;
    CHECK(mods_list_save(root, m, n) == 1);
    slurp("load-order.txt", text, sizeof text);
    CHECK(strstr(text, "\nc\n") != NULL && strstr(text, "#off c") == NULL);
    n = mods_list_scan(root, m, MODS_LIST_MAX);
    CHECK(n == 5 && m[1].on && m[4].on && !strcmp(m[4].name, "two words"));

    /* a file that is there but can't be read is not an empty list */
    snprintf(missing, sizeof missing, "%s/load-order.txt", root);
    remove(missing);
    CHECK(mods_list_scan(root, m, MODS_LIST_MAX) == 5 && !m[0].on);
    dir("load-order.txt");
    CHECK(mods_list_scan(root, m, MODS_LIST_MAX) == -1);
    rmdir(missing);

    /* those that are off leave room for the ones that are on */
    {
        static char big[4096];
        int i, on = 0;
        for (i = 0; i < 80; i++) {
            char name[16];
            snprintf(name, sizeof name, "off%02d", i);
            dir(name);
            snprintf(big + strlen(big), sizeof big - strlen(big), "#off %s\n", name);
        }
        strcat(big, "a\nb\n");
        put("load-order.txt", big);
        n = mods_list_scan(root, m, MODS_LIST_MAX);
        for (i = 0; i < n; i++)
            on += m[i].on;
        CHECK(n == MODS_LIST_MAX && on == 2);
        CHECK(!strcmp(m[n - 2].name, "a") && !strcmp(m[n - 1].name, "b"));
    }

    snprintf(missing, sizeof missing, "%s/nope", root);
    CHECK(mods_list_scan(missing, m, MODS_LIST_MAX) == 0);
    CHECK(mods_list_save(missing, m, n) == 0);
    if (!fails)
        printf("mods_list: all checks passed\n");
    return fails != 0;
}
