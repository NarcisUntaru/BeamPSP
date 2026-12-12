#include "layout.h"

#include <ctype.h>
#include <string.h>

/* ---- roles ------------------------------------------------------------ */

typedef struct {
    const char *alias;  /* normalised: lower case, no spaces, '_' or '-' between words */
    KeyRole role;
} Alias;

static const Alias k_aliases[] = {
    { "power", ROLE_POWER }, { "pwr", ROLE_POWER }, { "onoff", ROLE_POWER },
    { "on/off", ROLE_POWER }, { "standby", ROLE_POWER }, { "powertoggle", ROLE_POWER },
    { "input", ROLE_INPUT }, { "source", ROLE_INPUT }, { "src", ROLE_INPUT },
    { "av", ROLE_INPUT }, { "tv/av", ROLE_INPUT }, { "inputselect", ROLE_INPUT },
    { "mute", ROLE_MUTE },
    { "vol+", ROLE_VOL_UP }, { "volume+", ROLE_VOL_UP }, { "volup", ROLE_VOL_UP },
    { "volumeup", ROLE_VOL_UP }, { "v+", ROLE_VOL_UP },
    { "vol-", ROLE_VOL_DOWN }, { "volume-", ROLE_VOL_DOWN }, { "voldown", ROLE_VOL_DOWN },
    { "volumedown", ROLE_VOL_DOWN }, { "v-", ROLE_VOL_DOWN },
    { "ch+", ROLE_CH_UP }, { "channel+", ROLE_CH_UP }, { "chup", ROLE_CH_UP },
    { "channelup", ROLE_CH_UP }, { "p+", ROLE_CH_UP }, { "prog+", ROLE_CH_UP },
    { "ch-", ROLE_CH_DOWN }, { "channel-", ROLE_CH_DOWN }, { "chdown", ROLE_CH_DOWN },
    { "channeldown", ROLE_CH_DOWN }, { "p-", ROLE_CH_DOWN }, { "prog-", ROLE_CH_DOWN },
    { "up", ROLE_UP }, { "cursorup", ROLE_UP }, { "arrowup", ROLE_UP },
    { "down", ROLE_DOWN }, { "cursordown", ROLE_DOWN }, { "arrowdown", ROLE_DOWN },
    { "left", ROLE_LEFT }, { "cursorleft", ROLE_LEFT }, { "arrowleft", ROLE_LEFT },
    { "right", ROLE_RIGHT }, { "cursorright", ROLE_RIGHT }, { "arrowright", ROLE_RIGHT },
    { "ok", ROLE_OK }, { "enter", ROLE_OK }, { "select", ROLE_OK }, { "confirm", ROLE_OK },
    { "menu", ROLE_MENU },
    { "home", ROLE_HOME }, { "smarthub", ROLE_HOME }, { "hub", ROLE_HOME }, { "smart", ROLE_HOME },
    { "back", ROLE_BACK }, { "return", ROLE_BACK }, { "ret", ROLE_BACK },
    { "exit", ROLE_EXIT },
    { "info", ROLE_INFO }, { "display", ROLE_INFO }, { "information", ROLE_INFO },
    { "guide", ROLE_GUIDE }, { "epg", ROLE_GUIDE },
    { "settings", ROLE_SETTINGS }, { "tools", ROLE_SETTINGS }, { "options", ROLE_SETTINGS },
    { "setup", ROLE_SETTINGS },
    { "red", ROLE_RED }, { "green", ROLE_GREEN }, { "yellow", ROLE_YELLOW }, { "blue", ROLE_BLUE },
    { "play", ROLE_PLAY }, { "pause", ROLE_PAUSE }, { "stop", ROLE_STOP },
    { "rewind", ROLE_REWIND }, { "rew", ROLE_REWIND }, { "rw", ROLE_REWIND },
    { "fastforward", ROLE_FFWD }, { "ff", ROLE_FFWD }, { "fwd", ROLE_FFWD }, { "forward", ROLE_FFWD },
    { "prev", ROLE_PREV }, { "previous", ROLE_PREV }, { "skipback", ROLE_PREV },
    { "next", ROLE_NEXT }, { "skip", ROLE_NEXT }, { "skipforward", ROLE_NEXT },
    { "rec", ROLE_RECORD }, { "record", ROLE_RECORD },
};

/* Lower case, drop spaces, '_' and '-' between letters, and anything in parentheses. */
static void normalise(const char *in, char *out, int size)
{
    int n = 0, depth = 0;
    for (const char *p = in; *p && n < size - 1; p++) {
        char c = *p;
        if (c == '(') { depth++; continue; }
        if (c == ')') { if (depth) depth--; continue; }
        if (depth || c == ' ' || c == '_' || c == '.')
            continue;
        /* '-' is "minus" at the end (Vol -), a separator elsewhere (vol-up). */
        if (c == '-' && p[1] != '\0') {
            const char *q = p + 1;
            while (*q == ' ')
                q++;
            if (*q != '\0' && *q != '(')
                continue;
        }
        out[n++] = (char)tolower((unsigned char)c);
    }
    out[n] = '\0';
}

KeyRole layout_role(const char *name)
{
    char key[REMOTE_NAME_MAX];
    normalise(name, key, sizeof(key));
    if (key[0] >= '0' && key[0] <= '9' && key[1] == '\0')
        return (KeyRole)(ROLE_DIGIT_0 + (key[0] - '0'));
    for (size_t i = 0; i < sizeof(k_aliases) / sizeof(k_aliases[0]); i++)
        if (strcmp(key, k_aliases[i].alias) == 0)
            return k_aliases[i].role;
    return ROLE_OTHER;
}

const char *layout_role_name(KeyRole role)
{
    static const char *const names[ROLE_COUNT] = {
        "other", "power", "input", "mute", "vol+", "vol-", "ch+", "ch-",
        "up", "down", "left", "right", "ok", "menu", "home", "back", "exit", "info",
        "guide", "settings", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
        "red", "green", "yellow", "blue", "play", "pause", "stop", "rewind", "ffwd",
        "prev", "next", "record",
    };
    return role < ROLE_COUNT ? names[role] : "?";
}

/* ---- layout ------------------------------------------------------------ */

static void add(RemoteLayout *l, int button, KeyRole role, KeyShape shape, int page,
                int x, int y, int w, int h)
{
    LayoutKey *k = &l->keys[l->count++];
    k->button = (short)button;
    k->role = (unsigned char)role;
    k->shape = (unsigned char)shape;
    k->page = (unsigned char)page;
    k->x = (short)x;
    k->y = (short)y;
    k->w = (short)w;
    k->h = (short)h;
    if (page + 1 > l->pages)
        l->pages = page + 1;
}

static void add_round(RemoteLayout *l, int button, KeyRole role, int cx, int cy, int d)
{
    add(l, button, role, SHAPE_ROUND, 0, cx - d / 2, cy - d / 2, d, d);
}

/* Generic grid: 4 columns x 5 rows per page. */
#define GRID_COLS 4
#define GRID_ROWS 5
#define GRID_W    108
#define GRID_H    30
#define GRID_GX   8
#define GRID_GY   7
#define GRID_X0   12

static void add_grid(RemoteLayout *l, int button, KeyRole role, int first_page, int index)
{
    int per_page = GRID_COLS * GRID_ROWS;
    int page = first_page + index / per_page;
    int slot = index % per_page;
    if (page >= LAYOUT_MAX_PAGES)
        return;
    add(l, button, role, SHAPE_WIDE, page,
        GRID_X0 + (slot % GRID_COLS) * (GRID_W + GRID_GX),
        LAYOUT_TOP + 2 + (slot / GRID_COLS) * (GRID_H + GRID_GY), GRID_W, GRID_H);
}

void layout_build(const Remote *r, RemoteLayout *l)
{
    int by_role[ROLE_COUNT];
    int leftover[REMOTE_MAX_BUTTONS];
    int leftovers = 0, recognised = 0;

    memset(l, 0, sizeof(*l));
    for (int i = 0; i < ROLE_COUNT; i++)
        by_role[i] = -1;

    for (int i = 0; i < r->button_count; i++) {
        KeyRole role = layout_role(r->buttons[i].name);
        if (role != ROLE_OTHER && by_role[role] < 0) {
            by_role[role] = i;
            recognised++;
        } else {
            leftover[leftovers++] = i;
        }
    }

    if (recognised < 3) {
        /* Nothing that looks like a remote: plain grid. */
        for (int i = 0; i < r->button_count; i++)
            add_grid(l, i, layout_role(r->buttons[i].name), 0, i);
        return;
    }
    l->faceplate = 1;
    l->pages = 1;

    /* Left: power / input / mute, then the number pad. */
    static const KeyRole top_row[3] = { ROLE_POWER, ROLE_INPUT, ROLE_MUTE };
    for (int i = 0; i < 3; i++)
        if (by_role[top_row[i]] >= 0)
            add_round(l, by_role[top_row[i]], top_row[i], 32 + i * 50, 56, 32);

    int has_digits = 0;
    for (int d = 0; d <= 9; d++)
        has_digits |= by_role[ROLE_DIGIT_0 + d] >= 0;

    /* Keypad slots: 3 x 4, 40 x 24 keys. */
    #define PAD_X(c) (14 + (c) * 48)
    #define PAD_Y(r) (84 + (r) * 31)
    int pad_used[12] = { 0 };
    if (has_digits) {
        for (int d = 1; d <= 9; d++) {
            int b = by_role[ROLE_DIGIT_0 + d];
            if (b >= 0) {
                add(l, b, (KeyRole)(ROLE_DIGIT_0 + d), SHAPE_RECT, 0,
                    PAD_X((d - 1) % 3), PAD_Y((d - 1) / 3), 40, 26);
                pad_used[d - 1] = 1;
            }
        }
        if (by_role[ROLE_DIGIT_0] >= 0) {
            add(l, by_role[ROLE_DIGIT_0], ROLE_DIGIT_0, SHAPE_RECT, 0, PAD_X(1), PAD_Y(3), 40, 26);
            pad_used[10] = 1;
        }
    }

    /* Centre: navigation ring with OK and four corner keys. */
    static const struct { KeyRole role; int dx, dy; } arrows[4] = {
        { ROLE_UP, 0, -1 }, { ROLE_DOWN, 0, 1 }, { ROLE_LEFT, -1, 0 }, { ROLE_RIGHT, 1, 0 },
    };
    for (int i = 0; i < 4; i++) {
        int b = by_role[arrows[i].role];
        if (b < 0)
            continue;
        int cx = DPAD_CX + arrows[i].dx * 40, cy = DPAD_CY + arrows[i].dy * 40;
        add(l, b, arrows[i].role, SHAPE_DPAD, 0, cx - 15, cy - 15, 30, 30);
        l->has_dpad = 1;
    }
    if (by_role[ROLE_OK] >= 0) {
        add(l, by_role[ROLE_OK], ROLE_OK, SHAPE_OK, 0,
            DPAD_CX - DPAD_OK_R, DPAD_CY - DPAD_OK_R, DPAD_OK_R * 2, DPAD_OK_R * 2);
        l->has_dpad = 1;
    }

    /* Corner keys around the ring, by preference. */
    static const int corner_x[4] = { DPAD_CX - 64, DPAD_CX + 64, DPAD_CX - 64, DPAD_CX + 64 };
    static const int corner_y[4] = { DPAD_CY - 70, DPAD_CY - 70, DPAD_CY + 70, DPAD_CY + 70 };
    static const struct { KeyRole role; int corner; } corner_pref[] = {
        { ROLE_MENU, 0 }, { ROLE_INFO, 1 }, { ROLE_BACK, 2 }, { ROLE_EXIT, 3 },
        { ROLE_HOME, 0 }, { ROLE_GUIDE, 1 }, { ROLE_SETTINGS, 3 },
    };
    int corner_used[4] = { 0 };
    int extra[8], extras = 0;  /* secondary keys that found no corner */
    for (size_t i = 0; i < sizeof(corner_pref) / sizeof(corner_pref[0]); i++) {
        int b = by_role[corner_pref[i].role];
        if (b < 0)
            continue;
        int c = corner_pref[i].corner;
        if (corner_used[c]) {
            c = -1;
            for (int k = 0; k < 4 && c < 0; k++)
                if (!corner_used[k])
                    c = k;
        }
        if (c < 0) {
            extra[extras++] = b;
            continue;
        }
        corner_used[c] = 1;
        add_round(l, b, corner_pref[i].role, corner_x[c], corner_y[c], 28);
    }

    /* VOL and CH rockers: on the right, or in the middle when there is no ring. */
    int vol_x = VOL_X, ch_x = CH_X;
    if (!l->has_dpad) {
        vol_x = DPAD_CX - ROCKER_W - 12;
        ch_x = DPAD_CX + 12;
    }
    l->vol_x = vol_x;
    l->ch_x = ch_x;
    if (by_role[ROLE_VOL_UP] >= 0 || by_role[ROLE_VOL_DOWN] >= 0) {
        l->has_vol = 1;
        if (by_role[ROLE_VOL_UP] >= 0)
            add(l, by_role[ROLE_VOL_UP], ROLE_VOL_UP, SHAPE_ROCKER_UP, 0,
                vol_x, ROCKER_Y, ROCKER_W, ROCKER_H / 2);
        if (by_role[ROLE_VOL_DOWN] >= 0)
            add(l, by_role[ROLE_VOL_DOWN], ROLE_VOL_DOWN, SHAPE_ROCKER_DOWN, 0,
                vol_x, ROCKER_Y + ROCKER_H / 2, ROCKER_W, ROCKER_H / 2);
    }
    if (by_role[ROLE_CH_UP] >= 0 || by_role[ROLE_CH_DOWN] >= 0) {
        l->has_ch = 1;
        if (by_role[ROLE_CH_UP] >= 0)
            add(l, by_role[ROLE_CH_UP], ROLE_CH_UP, SHAPE_ROCKER_UP, 0,
                ch_x, ROCKER_Y, ROCKER_W, ROCKER_H / 2);
        if (by_role[ROLE_CH_DOWN] >= 0)
            add(l, by_role[ROLE_CH_DOWN], ROLE_CH_DOWN, SHAPE_ROCKER_DOWN, 0,
                ch_x, ROCKER_Y + ROCKER_H / 2, ROCKER_W, ROCKER_H / 2);
    }

    /* Right, below the rockers: colour keys, then media keys packed in rows of 5. */
    static const KeyRole colors[4] = { ROLE_RED, ROLE_GREEN, ROLE_YELLOW, ROLE_BLUE };
    for (int i = 0; i < 4; i++)
        if (by_role[colors[i]] >= 0)
            add(l, by_role[colors[i]], colors[i], SHAPE_COLOR, 0, 334 + i * 35, 156, 30, 12);

    static const KeyRole media[] = {
        ROLE_REWIND, ROLE_PLAY, ROLE_PAUSE, ROLE_STOP, ROLE_FFWD, ROLE_PREV, ROLE_RECORD, ROLE_NEXT,
    };
    int m = 0;
    for (size_t i = 0; i < sizeof(media) / sizeof(media[0]); i++) {
        int b = by_role[media[i]];
        if (b < 0)
            continue;
        if (m < 10)
            add_round(l, b, media[i], 346 + (m % 5) * 28, 184 + (m / 5) * 26, 24);
        else
            extra[extras++] = b;
        m++;
    }

    /* Free keypad slots (all of them without digits, else beside 0) take the rest. */
    int rest[REMOTE_MAX_BUTTONS], rests = 0;
    for (int i = 0; i < extras; i++)
        rest[rests++] = extra[i];
    for (int i = 0; i < leftovers; i++)
        rest[rests++] = leftover[i];

    int next = 0;
    for (int slot = 0; slot < 12 && next < rests; slot++) {
        if (pad_used[slot] || (has_digits && slot < 9))
            continue; /* keep the digit grid regular */
        add(l, rest[next], layout_role(r->buttons[rest[next]].name), SHAPE_RECT, 0,
            PAD_X(slot % 3), PAD_Y(slot / 3), 40, 26);
        next++;
    }
    for (int i = 0; next < rests; i++, next++)
        add_grid(l, rest[next], layout_role(r->buttons[rest[next]].name), 1, i);
    #undef PAD_X
    #undef PAD_Y

    /* Without a ring the faceplate only fills the left side: centre it. */
    if (!l->has_dpad) {
        int min_x = LAYOUT_SCREEN_W, max_x = 0;
        for (int i = 0; i < l->count; i++) {
            const LayoutKey *k = &l->keys[i];
            if (k->page != 0)
                continue;
            if (k->x < min_x)
                min_x = k->x;
            if (k->x + k->w > max_x)
                max_x = k->x + k->w;
        }
        int shift = (LAYOUT_SCREEN_W - (min_x + max_x)) / 2;
        if (max_x > min_x && shift > 0) {
            for (int i = 0; i < l->count; i++)
                if (l->keys[i].page == 0)
                    l->keys[i].x += shift;
            l->vol_x += shift;
            l->ch_x += shift;
        }
    }
}

int layout_first_on_page(const RemoteLayout *l, int page)
{
    for (int i = 0; i < l->count; i++)
        if (l->keys[i].page == page)
            return i;
    return -1;
}

int layout_move(const RemoteLayout *l, int from, int dx, int dy)
{
    if (from < 0 || from >= l->count)
        return from;
    const LayoutKey *a = &l->keys[from];
    int ax = a->x * 2 + a->w, ay = a->y * 2 + a->h; /* doubled centres */
    int best = from;
    long best_score = 0;
    for (int i = 0; i < l->count; i++) {
        const LayoutKey *b = &l->keys[i];
        if (i == from || b->page != a->page)
            continue;
        int ddx = b->x * 2 + b->w - ax, ddy = b->y * 2 + b->h - ay;
        int along = dx ? ddx * dx : ddy * dy;
        int across = dx ? ddy : ddx;
        if (across < 0)
            across = -across;
        if (along <= 4)
            continue;
        /* Prefer keys straight ahead; sideways distance costs more. */
        long score = (long)along + (long)across * 2;
        if (best == from || score < best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
}
