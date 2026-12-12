/* Host unit tests for the remote faceplate layout and key navigation. */
#include <stdio.h>
#include <string.h>

#include "storage/remote.h"
#include "ui/layout.h"

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

static Remote g_r;
static RemoteLayout g_l;

static int key_of(const char *name)
{
    for (int i = 0; i < g_l.count; i++)
        if (strcmp(g_r.buttons[g_l.keys[i].button].name, name) == 0)
            return i;
    return -1;
}

static int overlap(const LayoutKey *a, const LayoutKey *b)
{
    return a->page == b->page && a->x < b->x + b->w && b->x < a->x + a->w &&
           a->y < b->y + b->h && b->y < a->y + a->h;
}

/* Every button exactly once, inside the screen area, no overlaps. */
static void check_sane(const char *what)
{
    int seen[REMOTE_MAX_BUTTONS] = { 0 };
    int ok = g_l.count == g_r.button_count;
    for (int i = 0; i < g_l.count; i++) {
        const LayoutKey *k = &g_l.keys[i];
        seen[k->button]++;
        if (k->x < 0 || k->x + k->w > 480 || k->y < LAYOUT_TOP || k->y + k->h > LAYOUT_BOTTOM) {
            printf("  %s: '%s' out of bounds (%d,%d %dx%d)\n", what, g_r.buttons[k->button].name,
                   k->x, k->y, k->w, k->h);
            ok = 0;
        }
        if (k->page >= g_l.pages)
            ok = 0;
        for (int j = i + 1; j < g_l.count; j++) {
            if (overlap(k, &g_l.keys[j])) {
                printf("  %s: '%s' overlaps '%s'\n", what, g_r.buttons[k->button].name,
                       g_r.buttons[g_l.keys[j].button].name);
                ok = 0;
            }
        }
    }
    for (int b = 0; b < g_r.button_count; b++)
        ok = ok && seen[b] == 1;
    CHECK(ok);
}

static void load(const char *path)
{
    CHECK(remote_load_file(&g_r, path) == 0);
    layout_build(&g_r, &g_l);
}

static void test_roles(void)
{
    printf("roles\n");
    CHECK(layout_role("Power") == ROLE_POWER);
    CHECK(layout_role("Power (works)") == ROLE_POWER);
    CHECK(layout_role("ON/OFF") == ROLE_POWER);
    CHECK(layout_role("Vol +") == ROLE_VOL_UP);
    CHECK(layout_role("Vol -") == ROLE_VOL_DOWN);
    CHECK(layout_role("vol-up") == ROLE_VOL_UP);
    CHECK(layout_role("VOLUME_DOWN") == ROLE_VOL_DOWN);
    CHECK(layout_role("Ch -") == ROLE_CH_DOWN);
    CHECK(layout_role("P+") == ROLE_CH_UP);
    CHECK(layout_role("Source") == ROLE_INPUT);
    CHECK(layout_role("Return") == ROLE_BACK);
    CHECK(layout_role("Tools") == ROLE_SETTINGS);
    CHECK(layout_role("7") == ROLE_DIGIT_7);
    CHECK(layout_role("0") == ROLE_DIGIT_0);
    CHECK(layout_role("10") == ROLE_OTHER);
    CHECK(layout_role("Learned 01") == ROLE_OTHER);
    CHECK(layout_role("Fast Forward") == ROLE_FFWD);
    CHECK(strcmp(layout_role_name(ROLE_VOL_UP), "vol+") == 0);
}

static void test_samsung(void)
{
    printf("samsung faceplate\n");
    load("remotes/samsung_tv.txt");
    check_sane("samsung");
    CHECK(g_l.faceplate && g_l.has_dpad && g_l.has_vol && g_l.has_ch);
    CHECK(g_l.pages == 1);

    int power = key_of("Power"), source = key_of("Source"), mute = key_of("Mute");
    int up = key_of("Up"), ok = key_of("OK"), down = key_of("Down"), left = key_of("Left");
    int volp = key_of("Vol +"), volm = key_of("Vol -"), chp = key_of("Ch +");
    CHECK(power >= 0 && g_l.keys[power].shape == SHAPE_ROUND);
    CHECK(g_l.keys[ok].shape == SHAPE_OK);
    CHECK(g_l.keys[key_of("5")].shape == SHAPE_RECT);

    /* Spatial navigation. */
    CHECK(layout_move(&g_l, power, 1, 0) == source);
    CHECK(layout_move(&g_l, source, 1, 0) == mute);
    CHECK(layout_move(&g_l, up, 0, 1) == ok);
    CHECK(layout_move(&g_l, ok, 0, 1) == down);
    CHECK(layout_move(&g_l, ok, -1, 0) == left);
    CHECK(layout_move(&g_l, volp, 0, 1) == volm);
    CHECK(layout_move(&g_l, volp, 1, 0) == chp);
    CHECK(layout_move(&g_l, key_of("1"), 0, -1) == power);
    CHECK(layout_move(&g_l, key_of("2"), 0, 1) == key_of("5"));
    CHECK(layout_move(&g_l, power, -1, 0) == power);   /* nothing further left */
    CHECK(layout_move(&g_l, power, 0, -1) == power);   /* nothing above */

    /* Every key can reach every other one through the arrow keys. */
    int reached[REMOTE_MAX_BUTTONS] = { 0 }, queue[REMOTE_MAX_BUTTONS], head = 0, tail = 0;
    reached[0] = 1;
    queue[tail++] = 0;
    static const int dirs[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    while (head < tail) {
        int k = queue[head++];
        for (int d = 0; d < 4; d++) {
            int n = layout_move(&g_l, k, dirs[d][0], dirs[d][1]);
            if (!reached[n]) {
                reached[n] = 1;
                queue[tail++] = n;
            }
        }
    }
    CHECK(tail == g_l.count);
}

static void test_others(void)
{
    static const char *const files[] = {
        "remotes/lg_tv.txt", "remotes/sony_tv.txt", "remotes/philips_tv_rc5.txt",
        "remotes/philips_tv_rc6.txt", "tests/fixtures/zz_pronto_test.txt",
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        printf("%s\n", files[i]);
        load(files[i]);
        check_sane(files[i]);
        CHECK(g_l.faceplate);
    }
    /* LG has no digits: its extra keys fill the keypad, nothing spills over. */
    load("remotes/lg_tv.txt");
    CHECK(g_l.pages == 1);
    CHECK(g_l.keys[key_of("Back")].shape == SHAPE_ROUND);
}

static void test_generic_and_overflow(void)
{
    printf("generic grid + overflow pages\n");
    static char text[16384];
    int len = snprintf(text, sizeof(text), "name = Learned\nprotocol = samsung32\naddress = 7\n[buttons]\n");
    for (int i = 0; i < 45; i++)
        len += snprintf(text + len, sizeof(text) - len, "Learned %02d = %d\n", i + 1, i);
    remote_parse(&g_r, text, len);
    layout_build(&g_r, &g_l);
    check_sane("generic");
    CHECK(!g_l.faceplate);
    CHECK(g_l.pages == 3);          /* 20 per page */
    CHECK(layout_first_on_page(&g_l, 2) >= 0 && layout_first_on_page(&g_l, 3) < 0);

    /* A full remote: faceplate keys plus many extras and duplicates. */
    len = snprintf(text, sizeof(text), "name = Big\nprotocol = nec\naddress = 4\n[buttons]\n");
    static const char *const names[] = {
        "Power", "Power", "Vol +", "Vol -", "Ch +", "Ch -", "Mute", "Input", "Up", "Down",
        "Left", "Right", "OK", "Menu", "Home", "Back", "Exit", "Info", "Guide", "Settings",
        "Red", "Green", "Yellow", "Blue", "Play", "Pause", "Stop", "Rew", "FF", "Prev",
        "Next", "Rec",
    };
    int n = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++, n++)
        len += snprintf(text + len, sizeof(text) - len, "%s = %d\n", names[i], n);
    for (int d = 0; d <= 9; d++, n++)
        len += snprintf(text + len, sizeof(text) - len, "%d = %d\n", d, n);
    for (; n < REMOTE_MAX_BUTTONS; n++)
        len += snprintf(text + len, sizeof(text) - len, "Extra %d = %d\n", n, n);
    CHECK(remote_parse(&g_r, text, len) == 0);
    CHECK(g_r.button_count == REMOTE_MAX_BUTTONS);
    layout_build(&g_r, &g_l);
    check_sane("big");
    CHECK(g_l.faceplate && g_l.pages >= 2);
    CHECK(layout_first_on_page(&g_l, 1) >= 0);
}

int main(void)
{
    test_roles();
    test_samsung();
    test_others();
    test_generic_and_overflow();
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
