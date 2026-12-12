#ifndef BEAMPSP_STORAGE_REMOTE_H
#define BEAMPSP_STORAGE_REMOTE_H

#include "../ir/protocol.h"

/*
 * A remote loaded from a text file (format: docs/remote-format.md).
 * Plain C + stdio only, so it can be unit tested on the host.
 */
#define REMOTE_NAME_MAX    32   /* including the terminating NUL */
#define REMOTE_MAX_BUTTONS 64
#define REMOTE_RAW_MAX     256  /* durations per raw frame */
#define REMOTE_RAW_POOL    16384 /* durations for all raw buttons of a remote */
#define REMOTE_MAX_ERRORS  8
#define REMOTE_LINE_MAX    4096 /* long enough for big Pronto codes */
#define REMOTE_FILE_MAX    (256 * 1024)

typedef struct {
    char name[REMOTE_NAME_MAX];
    IrProtocol protocol;
    unsigned int address;
    unsigned int command;
    int carrier_hz;         /* raw only */
    int raw_offset;         /* raw only: first frame, index into Remote.raw_pool */
    int raw_count;          /* raw only */
    int raw_repeat_offset;  /* raw only: frame repeated while held (Pronto) */
    int raw_repeat_count;   /* raw only, 0 = repeat the first frame */
} RemoteButton;

typedef struct {
    int line;        /* 1-based, 0 = whole file */
    char message[64];
} RemoteError;

typedef struct {
    char name[REMOTE_NAME_MAX];
    IrProtocol protocol;     /* default for buttons, PROTO_NONE if missing */
    unsigned int address;
    int has_address;
    int carrier_hz;          /* 0 = protocol default */
    int repeat;              /* 0 = protocol default */

    int button_count;
    RemoteButton buttons[REMOTE_MAX_BUTTONS];

    int raw_used;
    int raw_pool[REMOTE_RAW_POOL];

    int error_count;         /* total, may exceed REMOTE_MAX_ERRORS */
    RemoteError errors[REMOTE_MAX_ERRORS];
} Remote;

/* Parse a remote from memory. Returns the number of errors (0 = clean). */
int remote_parse(Remote *r, const char *text, int len);

/*
 * Load and parse a file. Returns the number of errors; a file that cannot
 * be read counts as one error at line 0.
 */
int remote_load_file(Remote *r, const char *path);

/* Effective carrier / repeat for a button (header or protocol defaults). */
int remote_button_carrier(const Remote *r, const RemoteButton *b);
int remote_button_repeat(const Remote *r, const RemoteButton *b);

#endif
