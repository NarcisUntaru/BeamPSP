#include "library.h"
#include "../util/log.h"

#include <pspiofilemgr.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int ends_with_txt(const char *name)
{
    size_t n = strlen(name);
    if (n < 5)
        return 0;
    const char *ext = name + n - 4;
    return ext[0] == '.' && tolower((unsigned char)ext[1]) == 't' &&
           tolower((unsigned char)ext[2]) == 'x' && tolower((unsigned char)ext[3]) == 't';
}

static int compare_nocase(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int d = tolower((unsigned char)*a) - tolower((unsigned char)*b);
        if (d)
            return d;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static void build_path(const Library *lib, int index, char *out, int size)
{
    snprintf(out, size, "%s/%s", lib->dir, lib->entries[index].file);
}

int library_load(const Library *lib, int index, Remote *r)
{
    char path[LIBRARY_PATH_MAX + 64];
    build_path(lib, index, path, sizeof(path));
    return remote_load_file(r, path);
}

void library_scan(Library *lib, const char *dir)
{
    static Remote scratch;

    memset(lib, 0, sizeof(*lib));
    snprintf(lib->dir, sizeof(lib->dir), "%s", dir);

    SceUID d = sceIoDopen(dir);
    if (d < 0) {
        lib->dir_error = d;
        log_printf("remotes: cannot open %s (0x%08X)", dir, d);
        return;
    }

    SceIoDirent ent;
    memset(&ent, 0, sizeof(ent));
    while (sceIoDread(d, &ent) > 0) {
        /* Skip folders, hidden files and macOS "._" metadata files. */
        if (!FIO_S_ISDIR(ent.d_stat.st_mode) && ent.d_name[0] != '.' &&
            ends_with_txt(ent.d_name) && strlen(ent.d_name) < sizeof(lib->entries[0].file)) {
            if (lib->count < LIBRARY_MAX_REMOTES)
                snprintf(lib->entries[lib->count++].file, sizeof(lib->entries[0].file), "%s", ent.d_name);
            else
                lib->skipped++;
        }
        memset(&ent, 0, sizeof(ent));
    }
    sceIoDclose(d);

    /* Sort by file name (insertion sort, the list is short). */
    for (int i = 1; i < lib->count; i++) {
        LibraryEntry tmp = lib->entries[i];
        int j = i - 1;
        while (j >= 0 && compare_nocase(lib->entries[j].file, tmp.file) > 0) {
            lib->entries[j + 1] = lib->entries[j];
            j--;
        }
        lib->entries[j + 1] = tmp;
    }

    log_printf("remotes: %d file(s) in %s%s", lib->count, dir,
               lib->skipped ? " (some skipped, too many)" : "");

    for (int i = 0; i < lib->count; i++) {
        LibraryEntry *e = &lib->entries[i];
        e->errors = library_load(lib, i, &scratch);
        e->buttons = scratch.button_count;
        e->protocol = scratch.protocol;
        snprintf(e->name, sizeof(e->name), "%s", scratch.name[0] ? scratch.name : e->file);
        if (e->errors > 0)
            e->first_error = scratch.errors[0];

        log_printf("  %s: '%s', %d buttons, %d error(s)", e->file, e->name, e->buttons, e->errors);
        for (int k = 0; k < scratch.error_count && k < REMOTE_MAX_ERRORS; k++)
            log_printf("    line %d: %s", scratch.errors[k].line, scratch.errors[k].message);
    }
}
