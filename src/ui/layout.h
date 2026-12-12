#ifndef BEAMPSP_UI_LAYOUT_H
#define BEAMPSP_UI_LAYOUT_H

#include "../storage/remote.h"

/*
 * Lays the buttons of a remote out like a real remote control. Each button
 * gets a role from its name (power, volume, digits, arrows, ...) and a
 * fixed place on a "faceplate" page; buttons without a place go to
 * generic grid pages. Plain C, unit tested on the host.
 */
typedef enum {
    ROLE_OTHER,
    ROLE_POWER, ROLE_INPUT, ROLE_MUTE,
    ROLE_VOL_UP, ROLE_VOL_DOWN, ROLE_CH_UP, ROLE_CH_DOWN,
    ROLE_UP, ROLE_DOWN, ROLE_LEFT, ROLE_RIGHT, ROLE_OK,
    ROLE_MENU, ROLE_HOME, ROLE_BACK, ROLE_EXIT, ROLE_INFO, ROLE_GUIDE, ROLE_SETTINGS,
    ROLE_DIGIT_0, ROLE_DIGIT_1, ROLE_DIGIT_2, ROLE_DIGIT_3, ROLE_DIGIT_4,
    ROLE_DIGIT_5, ROLE_DIGIT_6, ROLE_DIGIT_7, ROLE_DIGIT_8, ROLE_DIGIT_9,
    ROLE_RED, ROLE_GREEN, ROLE_YELLOW, ROLE_BLUE,
    ROLE_PLAY, ROLE_PAUSE, ROLE_STOP, ROLE_REWIND, ROLE_FFWD, ROLE_PREV, ROLE_NEXT,
    ROLE_RECORD,
    ROLE_COUNT
} KeyRole;

typedef enum {
    SHAPE_ROUND,        /* round key with an icon */
    SHAPE_RECT,         /* keypad key */
    SHAPE_ROCKER_UP,    /* top half of the VOL / CH rocker */
    SHAPE_ROCKER_DOWN,  /* bottom half */
    SHAPE_DPAD,         /* arrow on the navigation ring */
    SHAPE_OK,           /* centre of the ring */
    SHAPE_COLOR,        /* red / green / yellow / blue */
    SHAPE_WIDE          /* generic grid key with icon + name */
} KeyShape;

typedef struct {
    short button;       /* index into Remote.buttons */
    unsigned char role, shape, page;
    short x, y, w, h;   /* screen rectangle */
} LayoutKey;

/* Screen area the layout uses (480 x 272 screen). */
#define LAYOUT_TOP     38
#define LAYOUT_BOTTOM  226
#define LAYOUT_MAX_PAGES 8
#define LAYOUT_SCREEN_W  480

/* Faceplate geometry, shared with the renderer. */
#define DPAD_CX        240
#define DPAD_CY        128
#define DPAD_R         58   /* outer radius of the ring */
#define DPAD_OK_R      22
#define ROCKER_W       44
#define ROCKER_Y       40
#define ROCKER_H       108
#define VOL_X          342
#define CH_X           410

typedef struct {
    int count;
    LayoutKey keys[REMOTE_MAX_BUTTONS];
    int pages;
    int faceplate;      /* page 0 is a remote faceplate */
    int has_dpad, has_vol, has_ch;
    int vol_x, ch_x;    /* rocker positions (centred when there is no ring) */
} RemoteLayout;

KeyRole layout_role(const char *name);
const char *layout_role_name(KeyRole role);

void layout_build(const Remote *r, RemoteLayout *out);

/* First key on `page`, or -1. */
int layout_first_on_page(const RemoteLayout *l, int page);

/*
 * Key reached from `from` going in direction (dx, dy) (one of them 0, the
 * other +-1) on the same page; `from` if there is none.
 */
int layout_move(const RemoteLayout *l, int from, int dx, int dy);

#endif
