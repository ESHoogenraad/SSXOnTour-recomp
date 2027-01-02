/* The launcher's asset mod list: the folders in mods/ and mods/load-order.txt,
 * which the game reads (docs/MODS.md). */
#ifndef SSX3_MODS_LIST_H
#define SSX3_MODS_LIST_H

#define MODS_LIST_MAX 64

typedef struct {
    char name[128];             /* the folder */
    char label[300];            /* mod.txt line 1 (the name) ": " line 2, or the folder */
    int on;
} ModEntry;

/* The mods in the file in their order, on and off ("#off name"), then the other folders by name (off).
 * -1 when the file is there but can't be read: show none, and don't save. */
int mods_list_scan(const char *dir, ModEntry *mods, int max);

/* Writes dir/load-order.txt with the mods in list order. 0 if dir is missing. */
int mods_list_save(const char *dir, const ModEntry *mods, int n);

#endif
