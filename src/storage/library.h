#ifndef BEAMPSP_STORAGE_LIBRARY_H
#define BEAMPSP_STORAGE_LIBRARY_H

#include "remote.h"

/* The list of remote files found in the remotes/ folder. */
#define LIBRARY_MAX_REMOTES 32
#define LIBRARY_PATH_MAX    256

typedef struct {
    char file[64];               /* file name inside the folder */
    char name[REMOTE_NAME_MAX];  /* display name (file name if missing) */
    int buttons;
    int errors;
    RemoteError first_error;
    IrProtocol protocol;         /* the remote's default protocol */
} LibraryEntry;

typedef struct {
    char dir[LIBRARY_PATH_MAX];
    int dir_error;               /* < 0 if the folder could not be opened */
    int count;
    int skipped;                 /* files beyond LIBRARY_MAX_REMOTES */
    LibraryEntry entries[LIBRARY_MAX_REMOTES];
} Library;

/* Scan `dir` for *.txt remotes, parse each one and log any errors. */
void library_scan(Library *lib, const char *dir);

/* Fully load entry `index` into `r`. Returns the error count. */
int library_load(const Library *lib, int index, Remote *r);

#endif
