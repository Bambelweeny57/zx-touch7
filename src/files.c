#include "files.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static bool is_folder(const char *folder, const struct dirent *e)
{
#ifdef DT_DIR
    (void)folder;
    return e->d_type == DT_DIR;
#else                               // Windows
    char path[1024];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
    return !stat(path, &st) && S_ISDIR(st.st_mode);
#endif
}

static int kind_of(const char *name)        // by its extension; -1: not for us
{
    static const struct { const char *ext; file_kind_t kind; } kinds[] = {
        { ".sna", FILE_SNA }, { ".z80", FILE_Z80 }, { ".tap", FILE_TAPE }, { ".tzx", FILE_TAPE },
    };
    const char *ext = strrchr(name, '.');
    for (unsigned i = 0; ext && i < sizeof kinds / sizeof *kinds; i++)
        if (!strcasecmp(ext, kinds[i].ext)) return kinds[i].kind;
    return -1;
}

static int order(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int folders = (y[-1] == FILE_FOLDER) - (x[-1] == FILE_FOLDER);
    return folders ? folders : strcasecmp(x, y);
}

bool files_read(files_t *f, const char *folder)
{
    f->count = f->used = 0;
    f->more = false;
    DIR *d = opendir(folder);
    if (!d) return false;
    for (struct dirent *e; (e = readdir(d));) {
        const char *name = e->d_name;
        if (name[0] == '.' || !strcasecmp(name, "System Volume Information")) continue;
        int kind = is_folder(folder, e) ? FILE_FOLDER : kind_of(name), size = strlen(name) + 1;
        if (kind < 0) continue;
        if (f->count == FILES_MAX || f->used + 1 + size > (int)sizeof f->pool) {
            f->more = true;
            break;
        }
        char *to = f->pool + f->used;
        to[0] = kind;
        f->name[f->count++] = memcpy(to + 1, name, size);
        f->used += 1 + size;
    }
    closedir(d);
    qsort(f->name, f->count, sizeof *f->name, order);
    return true;
}
