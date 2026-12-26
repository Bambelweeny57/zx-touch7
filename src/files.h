// What is in a folder of the SD card: the folders, snapshots and tapes. No ESP32 code.
#pragma once
#include <stdbool.h>

#define FILES_MAX   1000

typedef enum { FILE_FOLDER, FILE_SNA, FILE_Z80, FILE_TAP, FILE_TZX } file_kind_t;

typedef struct {
    int count;
    bool more;                      // there was no room for all
    int used;
    char *name[FILES_MAX];          // sorted, folders first. In pool; the kind is in the byte before it
    char pool[40000];
} files_t;                          // big: for PSRAM

int files_kind_of(const char *name);                  // by its extension; -1: not for us
bool files_read(files_t *f, const char *folder);     // false: it cannot be read
static inline file_kind_t files_kind(const files_t *f, int i) { return (file_kind_t)f->name[i][-1]; }
