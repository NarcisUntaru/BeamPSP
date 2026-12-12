#include "ui.h"
#include "layout.h"
#include "osk.h"
#include "theme.h"
#include "../gfx/gfx.h"
#include "../ir/irda.h"
#include "../ir/irrx.h"
#include "../ir/sender.h"
#include "../storage/learned.h"
#include "../storage/settings.h"
#include "../util/log.h"
#include "../version.h"

#include <ctype.h>
#include <math.h>
#include <pspctrl.h>
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define REPEAT_DELAY   16  /* frames before a held D-pad repeats */
#define REPEAT_RATE    5   /* frames between repeats */
#define NAV_MASK       (PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT)

#define LEARN_DIR         "ms0:/PSP/GAME/BeamPSP"
#define LEARN_DURATION_US 3000000
#define SETTINGS_PATH     LEARN_DIR "/" SETTINGS_FILE_NAME
#define LOW_BATTERY_PCT   10

/* Remote list: carousel, one big card in the middle. */
#define CAR_W      210     /* centre card */
#define CAR_H      150
#define CAR_CY     122
#define CAR_STEP   190     /* distance between card centres */
#define CAR_SIDE   0.72f   /* scale of the neighbours */
#define CAR_DOTS_Y 216

typedef enum { SCREEN_REMOTES, SCREEN_REMOTE, SCREEN_LEARN, SCREEN_SETTINGS } Screen;

enum { SET_PULSE, SET_REPEATS, SET_CARRIER, SET_OPEN_LAST, SET_COUNT };

typedef struct {
    Screen screen;
    int card_sel;             /* remote list; lib->count = the Learn card */
    float card_pos;           /* animated carousel position, follows card_sel */
    Remote remote;            /* currently opened remote */
    RemoteLayout layout;
    int key_sel;              /* index into layout.keys */
    int key_pressed;          /* key drawn as pressed while sending, -1 = none */
    int flash;                /* frames left of the "sent" flash */
    int flash_key;            /* layout key that flashes */
    char status[96];
    unsigned int status_color;
    const char *busy;         /* overlay title while blocked, NULL = none */
    int learn_mode;           /* IrRxMode */
    int learn_baud;           /* index into irrx bauds */
    int learn_number;         /* captures taken this session */
    IrRxCapture capture;      /* last capture */
    Settings settings;        /* persistent, see settings.txt */
    int settings_dirty;       /* changed since the last save */
    int set_sel;              /* settings screen row */
    int low_battery_warned;
} UiState;

typedef struct {
    unsigned int old;
    int held_frames;
} Input;

typedef enum { H_CROSS, H_CIRCLE, H_TRIANGLE, H_SQUARE, H_DPAD, H_LEFTRIGHT, H_SELECT, H_START, H_LR } HintIcon;

typedef struct {
    HintIcon icon;
    const char *label;
} Hint;

static void set_status(UiState *s, unsigned int color, const char *text)
{
    snprintf(s->status, sizeof(s->status), "%s", text);
    s->status_color = color;
}

/* ---- preview driver (PPSSPP only, see tools/preview.sh) ---------------- */

#ifdef BEAMPSP_PREVIEW
#include "../ir/encoders/samsung.h"

#define PREVIEW_SCRIPT LEARN_DIR "/preview_script"

typedef struct {
    unsigned int buttons;  /* pressed for one frame */
    int frames;            /* frames to wait afterwards */
    const char *shot;      /* screenshot taken after the wait, or NULL */
} PreviewStep;

static const PreviewStep k_preview[] = {
    { 0,                  20, "01_remotes" },
    { PSP_CTRL_RIGHT,      2, "02_sliding" },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,     16, "03_samsung_card" },
    { PSP_CTRL_CROSS,      8, "04_remote" },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,      6, "05_nav_right" },
    { PSP_CTRL_DOWN,       3, NULL },
    { PSP_CTRL_DOWN,       6, "06_nav_ring" },
    { PSP_CTRL_CROSS,      4, "07_sent" },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,      6, "08_rocker" },
    { PSP_CTRL_CIRCLE,     3, NULL },
    { PSP_CTRL_LEFT,       3, NULL },
    { PSP_CTRL_LEFT,      16, "09_philips_card" },
    { PSP_CTRL_CROSS,      8, "10_philips" },
    { PSP_CTRL_CIRCLE,     3, NULL },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,     16, "11_errors_card" },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_RIGHT,     16, "12_learn_card" },
    { PSP_CTRL_TRIANGLE,   6, "13_learn" },
    { PSP_CTRL_CROSS,     10, "15_learn_result" },  /* 14 is the capture overlay */
    { PSP_CTRL_CIRCLE,    16, "16_back" },
    { PSP_CTRL_SQUARE,     6, "17_settings" },
    { PSP_CTRL_DOWN,       3, NULL },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_DOWN,       3, NULL },
    { PSP_CTRL_RIGHT,      6, "18_settings_changed" },
    { PSP_CTRL_CIRCLE,     6, NULL },
};
#define PREVIEW_STEPS ((int)(sizeof(k_preview) / sizeof(k_preview[0])))

static struct {
    int scripted;          /* run k_preview, else shoot on every key press */
    int step, wait, pressed;
    int shot_in;           /* interactive: frames until the next shot, 0 = none */
    int shot_number;
} g_pv;

static void preview_shot(const char *name)
{
    char path[96];
    snprintf(path, sizeof(path), LEARN_DIR "/%s.bmp", name);
    log_printf("preview shot %s: %d", path, gfx_screenshot(path));
}

static void preview_init(void)
{
    SceIoStat st;
    g_pv.scripted = sceIoGetstat(PREVIEW_SCRIPT, &st) >= 0;
    log_printf("preview mode: %s", g_pv.scripted ? "scripted" : "interactive");
    if (g_pv.scripted)
        return;
    /* Interactive: start a fresh series of shots. */
    for (int i = 0; i < 1000; i++) {
        char path[96];
        snprintf(path, sizeof(path), LEARN_DIR "/shot_%03d.bmp", i);
        if (sceIoRemove(path) < 0 && i > 0)
            break;
    }
    g_pv.shot_in = 10;
}

/* Buttons to fake this frame (scripted mode). */
static unsigned int preview_buttons(void)
{
    if (!g_pv.scripted || g_pv.step >= PREVIEW_STEPS || g_pv.pressed)
        return 0;
    g_pv.pressed = 1;
    g_pv.wait = k_preview[g_pv.step].frames;
    return k_preview[g_pv.step].buttons;
}

/* After a frame was shown. */
static void preview_after_frame(unsigned int pressed, volatile int *running)
{
    if (!g_pv.scripted) {
        if (pressed)
            g_pv.shot_in = 3;
        if (g_pv.shot_in > 0 && --g_pv.shot_in == 0) {
            char name[32];
            snprintf(name, sizeof(name), "shot_%03d", g_pv.shot_number++);
            preview_shot(name);
        }
        return;
    }
    if (!g_pv.pressed || --g_pv.wait > 0)
        return;
    if (k_preview[g_pv.step].shot) {
        char name[48];
        snprintf(name, sizeof(name), "preview_%s", k_preview[g_pv.step].shot);
        preview_shot(name);
    }
    g_pv.pressed = 0;
    if (++g_pv.step >= PREVIEW_STEPS) {
        log_printf("preview done");
        *running = 0;
    }
}

/* PPSSPP has no IR port: fake a decoded Samsung capture. */
static void preview_fake_capture(IrRxCapture *c)
{
    c->result = 0;
    c->count = 2412;
    c->bursts = 68;
    c->polls = 123456;
    c->timer_us = c->systime_us = 3000000;
    samsung_encode(&c->timing, 0x07, 0x02);
    for (int i = 0; i < c->timing.count; i++)
        c->timing.us[i] += (i % 2 == 0 ? 37 : -41) + (i * 7) % 23;
    c->decoded.protocol = PROTO_SAMSUNG32;
    c->decoded.address = 0x07;
    c->decoded.command = 0x02;
    c->carrier_hz = 37900;
}
#endif

/* ---- input ------------------------------------------------------------ */

/* Pressed this frame, plus auto-repeat for the D-pad while held. */
static unsigned int read_input(Input *in)
{
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
#ifdef BEAMPSP_PREVIEW
    pad.Buttons |= preview_buttons();
#endif
    unsigned int pressed = pad.Buttons & ~in->old;
    unsigned int nav = pad.Buttons & NAV_MASK;

    if (nav && nav == (in->old & NAV_MASK)) {
        in->held_frames++;
        if (in->held_frames > REPEAT_DELAY && (in->held_frames - REPEAT_DELAY) % REPEAT_RATE == 0)
            pressed |= nav;
    } else {
        in->held_frames = 0;
    }
    in->old = pad.Buttons;
    return pressed;
}

static int cross_held(void)
{
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    return (pad.Buttons & PSP_CTRL_CROSS) != 0;
}

/* ---- common pieces ----------------------------------------------------- */

static int contains_nocase(const char *text, const char *word)
{
    size_t n = strlen(word);
    for (const char *p = text; *p; p++) {
        size_t i = 0;
        while (i < n && p[i] && tolower((unsigned char)p[i]) == word[i])
            i++;
        if (i == n)
            return 1;
    }
    return 0;
}

/* A device icon guessed from the remote's name. */
static AtlasRegion device_icon(const char *name, const char *file)
{
    if (strcmp(file, LEARNED_FILE_NAME) == 0)
        return ICON_LEARN;
    if (contains_nocase(name, "tv") || contains_nocase(name, "monitor"))
        return ICON_TV;
    if (contains_nocase(name, "sound") || contains_nocase(name, "audio") ||
        contains_nocase(name, "speaker") || contains_nocase(name, "amp") ||
        contains_nocase(name, "receiver") || contains_nocase(name, "hifi"))
        return ICON_SPEAKER;
    if (contains_nocase(name, "proj"))
        return ICON_PROJECTOR;
    if (contains_nocase(name, "air") || contains_nocase(name, "clima") ||
        contains_nocase(name, "klima") || contains_nocase(name, "a/c"))
        return ICON_AC;
    if (contains_nocase(name, "light") || contains_nocase(name, "lamp") ||
        contains_nocase(name, "led") || contains_nocase(name, "bulb"))
        return ICON_BULB;
    return ICON_REMOTE;
}

static int role_icon(KeyRole role, AtlasRegion *icon)
{
    static const struct { unsigned char role; unsigned char icon; } map[] = {
        { ROLE_POWER, ICON_POWER }, { ROLE_INPUT, ICON_INPUT }, { ROLE_MUTE, ICON_MUTE },
        { ROLE_VOL_UP, ICON_PLUS }, { ROLE_VOL_DOWN, ICON_MINUS },
        { ROLE_CH_UP, ICON_UP }, { ROLE_CH_DOWN, ICON_DOWN },
        { ROLE_UP, ICON_UP }, { ROLE_DOWN, ICON_DOWN }, { ROLE_LEFT, ICON_LEFT },
        { ROLE_RIGHT, ICON_RIGHT }, { ROLE_MENU, ICON_MENU }, { ROLE_HOME, ICON_HOME },
        { ROLE_BACK, ICON_BACK }, { ROLE_EXIT, ICON_EXIT }, { ROLE_INFO, ICON_INFO },
        { ROLE_GUIDE, ICON_GUIDE }, { ROLE_SETTINGS, ICON_SETTINGS },
        { ROLE_PLAY, ICON_PLAY }, { ROLE_PAUSE, ICON_PAUSE }, { ROLE_STOP, ICON_STOP },
        { ROLE_REWIND, ICON_REWIND }, { ROLE_FFWD, ICON_FFWD }, { ROLE_PREV, ICON_PREV },
        { ROLE_NEXT, ICON_NEXT }, { ROLE_RECORD, ICON_RECORD },
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (map[i].role == role) {
            *icon = (AtlasRegion)map[i].icon;
            return 1;
        }
    }
    return 0;
}

static void draw_background(void)
{
    gfx_gradient(0, 0, GFX_WIDTH, GFX_HEIGHT, C_BG_TOP, C_BG_BOTTOM);
}

static void draw_battery(float right)
{
    int pct = scePowerIsBatteryExist() ? scePowerGetBatteryLifePercent() : -1;
    if (pct < 0 || pct > 100)
        return;
    int charging = scePowerIsBatteryCharging() > 0;
    unsigned int color = charging ? C_OK : pct <= 15 ? C_ERROR : C_MUTED;
    float x = right - 22;
    gfx_icon(ICON_BATTERY, x + 11, 15, 22, color);
    gfx_rect(x + 3.5f, 12, 13.0f * pct / 100, 6, color);
    gfx_textf(FONT_REGULAR, x - 4, 20, 0.5f, charging ? C_OK : C_MUTED, ALIGN_RIGHT,
              charging ? "+%d%%" : "%d%%", pct);
}

static void draw_header(const char *crumb)
{
    gfx_rect(0, 0, GFX_WIDTH, HEADER_H, 0x30000000);
    gfx_rect(0, HEADER_H, GFX_WIDTH, 1, 0x18FFFFFF);
    gfx_logo(19, 15, 22, C_ACCENT);
    float x = gfx_text(FONT_BOLD, 37, 20, 0.7f, C_TEXT, ALIGN_LEFT, "BeamPSP");
    if (crumb) {
        gfx_circle(x + 9, 15, 2, C_FAINT);
        gfx_text_fit(FONT_REGULAR, x + 18, 20, 0.64f, C_MUTED, ALIGN_LEFT, 290 - x, crumb);
    }
    draw_battery(GFX_WIDTH - 10);
}

/* Small PSP button symbol for the hint bar; returns its width. */
static float draw_hint_icon(HintIcon icon, float x, float cy)
{
    static const struct { unsigned char region; unsigned int color; } sym[] = {
        { ICON_PSP_CROSS, C_PSP_CROSS }, { ICON_PSP_CIRCLE, C_PSP_CIRCLE },
        { ICON_PSP_TRIANGLE, C_PSP_TRIANGLE }, { ICON_PSP_SQUARE, C_PSP_SQUARE },
    };
    if (icon <= H_SQUARE) {
        gfx_circle(x + 8, cy, 8, C_KEY);
        gfx_icon((AtlasRegion)sym[icon].region, x + 8, cy, 12, sym[icon].color);
        return 16;
    }
    if (icon == H_DPAD) {
        gfx_circle(x + 8, cy, 8, C_KEY);
        gfx_icon(ICON_DPAD, x + 8, cy, 13, C_TEXT);
        return 16;
    }
    if (icon == H_LEFTRIGHT) {
        gfx_rrect(x, cy - 7, 26, 14, 7, C_KEY);
        gfx_icon(ICON_LEFT, x + 8, cy, 11, C_TEXT);
        gfx_icon(ICON_RIGHT, x + 18, cy, 11, C_TEXT);
        return 26;
    }
    const char *label = icon == H_SELECT ? "SELECT" : icon == H_START ? "START" : "L / R";
    float w = gfx_text_width(FONT_BOLD, 0.4f, label) + 10;
    gfx_rrect(x, cy - 7, w, 14, 7, C_KEY);
    gfx_text(FONT_BOLD, x + w / 2, cy + 3.5f, 0.4f, C_TEXT, ALIGN_CENTER, label);
    return w;
}

static void draw_footer(const Hint *hints, int count)
{
    gfx_rect(0, FOOTER_Y, GFX_WIDTH, GFX_HEIGHT - FOOTER_Y, 0x40000000);
    float x = 10, cy = FOOTER_Y + 10.5f;
    for (int i = 0; i < count; i++) {
        x += draw_hint_icon(hints[i].icon, x, cy) + 5;
        x = gfx_text(FONT_REGULAR, x, cy + 4, 0.52f, C_MUTED, ALIGN_LEFT, hints[i].label) + 14;
    }
}

static void draw_status(const UiState *s, float x, float max_w)
{
    gfx_text_fit(FONT_REGULAR, x, INFO_BASE, 0.55f, s->status_color, ALIGN_LEFT, max_w, s->status);
}

/* Dimmed screen with a centred card, while the app is busy. */
static void draw_overlay(const char *title, const char *line)
{
    gfx_rect(0, 0, GFX_WIDTH, GFX_HEIGHT, 0xA0000000);
    float w = 300, h = 120, x = (GFX_WIDTH - w) / 2, y = (GFX_HEIGHT - h) / 2;
    gfx_rrect(x, y, w, h, 14, C_SURFACE);
    gfx_glow(GFX_WIDTH / 2.0f, y + 40, 34, gfx_alpha(C_ACCENT, 0x60));
    gfx_circle(GFX_WIDTH / 2.0f, y + 40, 22, gfx_alpha(C_ACCENT, 0x40));
    gfx_icon(ICON_LEARN, GFX_WIDTH / 2.0f, y + 40, 28, C_ACCENT);
    gfx_text(FONT_BOLD, GFX_WIDTH / 2.0f, y + 86, 0.72f, C_TEXT, ALIGN_CENTER, title);
    gfx_text(FONT_REGULAR, GFX_WIDTH / 2.0f, y + 104, 0.55f, C_MUTED, ALIGN_CENTER, line);
}

/* ---- remote list (carousel) ------------------------------------------- */

static unsigned int lerp_color(unsigned int a, unsigned int b, float t)
{
    unsigned int out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        float ca = (float)((a >> shift) & 0xFF), cb = (float)((b >> shift) & 0xFF);
        out |= ((unsigned int)(ca + (cb - ca) * t + 0.5f) & 0xFF) << shift;
    }
    return out;
}

/* "Philips TV RC5 (untested)" -> brand "PHILIPS", rest "TV RC5", untested 1. */
static void split_name(const char *name, char *brand, int brand_size, char *rest, int rest_size,
                       int *untested)
{
    char tmp[REMOTE_NAME_MAX];
    snprintf(tmp, sizeof(tmp), "%s", name);
    *untested = 0;
    for (char *p = tmp; *p; p++) {
        if (strncasecmp(p, "(untested)", 10) == 0) {
            memmove(p, p + 10, strlen(p + 10) + 1);
            *untested = 1;
            break;
        }
    }
    char *p = tmp;
    while (*p == ' ')
        p++;
    int n = 0;
    while (*p && *p != ' ' && n < brand_size - 1)
        brand[n++] = (char)toupper((unsigned char)*p++);
    brand[n] = 0;
    while (*p == ' ')
        p++;
    snprintf(rest, rest_size, "%s", p);
    n = (int)strlen(rest);
    while (n > 0 && rest[n - 1] == ' ')
        rest[--n] = 0;
}

/* One carousel card centred at (cx, CAR_CY); focus 1 = the selected card. */
static void draw_carousel_card(float cx, float scale, float focus, AtlasRegion icon,
                               const char *brand, const char *rest, const char *details,
                               int untested, int errors)
{
    float w = CAR_W * scale, h = CAR_H * scale;
    float x = cx - w / 2, y = CAR_CY - h / 2;

    if (focus > 0.01f) {
        gfx_glow(cx, CAR_CY, w * 0.8f, gfx_alpha(C_ACCENT, (unsigned)(0x38 * focus)));
        gfx_rrect(x - 2, y - 2, w + 4, h + 4, 16 * scale, gfx_alpha(C_ACCENT, (unsigned)(0xFF * focus)));
    }
    gfx_rrect(x, y + 3, w, h, 14 * scale, 0x50000000);
    gfx_rrect(x, y, w, h, 14 * scale, lerp_color(0xFF2E221C, C_SURFACE_HI, focus));

    /* Device icon, top left. */
    float ix = x + 26 * scale, iy = y + 26 * scale;
    gfx_circle(ix, iy, 16 * scale, gfx_alpha(C_ACCENT, (unsigned)(0x30 + 0x30 * focus)));
    gfx_icon(icon, ix, iy, 20 * scale, lerp_color(C_ACCENT, C_TEXT, focus));

    /* Badge, top right. */
    if (errors || untested) {
        char text[16];
        if (errors)
            snprintf(text, sizeof(text), "%d error%s", errors, errors > 1 ? "s" : "");
        else
            snprintf(text, sizeof(text), "UNTESTED");
        unsigned int c = errors ? C_ERROR : C_MUTED;
        float ts = 0.4f * scale;
        float bw = gfx_text_width(FONT_BOLD, ts, text) + (errors ? 20 : 12) * scale;
        float bx = x + w - bw - 10 * scale, by = y + 11 * scale, bh = 15 * scale;
        gfx_rrect(bx, by, bw, bh, bh / 2, gfx_alpha(c, 0x38));
        if (errors)
            gfx_icon(ICON_WARNING, bx + 9 * scale, by + bh / 2, 10 * scale, c);
        gfx_text(FONT_BOLD, bx + bw - 6 * scale, by + 11 * scale, ts, c, ALIGN_RIGHT, text);
    }

    /* Brand name, big. */
    unsigned int fg = lerp_color(C_MUTED, C_TEXT, focus);
    float size = 1.3f * scale, max_w = w - 28 * scale;
    while (size > 0.6f * scale && gfx_text_width(FONT_BOLD, size, brand) > max_w)
        size -= 0.02f;
    gfx_text_fit(FONT_BOLD, cx, y + h * 0.6f, size, fg, ALIGN_CENTER, max_w, brand);
    if (rest[0])
        gfx_text_fit(FONT_REGULAR, cx, y + h * 0.6f + 20 * scale, 0.62f * scale,
                     lerp_color(C_FAINT, C_MUTED, focus), ALIGN_CENTER, max_w, rest);

    /* Details at the bottom, separated by a thin line. */
    gfx_rect(x + 16 * scale, y + h - 30 * scale, w - 32 * scale, 1, gfx_alpha(C_TEXT, 0x14));
    gfx_text_fit(FONT_REGULAR, cx, y + h - 12 * scale, 0.5f * scale, C_FAINT, ALIGN_CENTER, max_w, details);
}

static void draw_remotes(const UiState *s, const Library *lib)
{
    draw_header("Remotes");
    int items = lib->count + 1;  /* + the Learn card */

    /* Far cards first, the selected one last (on top). */
    int order[LIBRARY_MAX_REMOTES + 1], n = 0;
    for (int i = 0; i < items; i++)
        if (fabsf(i - s->card_pos) < 2.6f)
            order[n++] = i;
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (fabsf(order[b] - s->card_pos) > fabsf(order[a] - s->card_pos)) {
                int t = order[a]; order[a] = order[b]; order[b] = t;
            }

    for (int k = 0; k < n; k++) {
        int i = order[k];
        float d = i - s->card_pos;
        float ad = fabsf(d) < 1 ? fabsf(d) : 1;
        float scale = 1.0f - (1.0f - CAR_SIDE) * ad;
        float focus = 1.0f - ad;
        float cx = GFX_WIDTH / 2.0f + d * CAR_STEP;
        if (i == lib->count) {
            draw_carousel_card(cx, scale, focus, ICON_LEARN, "LEARN", "Capture a new remote",
                               "Point a remote at the PSP", 0, 0);
            continue;
        }
        const LibraryEntry *e = &lib->entries[i];
        char brand[24], rest[REMOTE_NAME_MAX], details[48];
        int untested;
        split_name(e->name, brand, sizeof(brand), rest, sizeof(rest), &untested);
        if (strcmp(e->file, LEARNED_FILE_NAME) == 0 && !rest[0])
            snprintf(rest, sizeof(rest), "Captured with Learn");
        if (e->protocol != PROTO_NONE)
            snprintf(details, sizeof(details), "%d button%s  -  %s", e->buttons,
                     e->buttons == 1 ? "" : "s", ir_protocol_info(e->protocol)->name);
        else
            snprintf(details, sizeof(details), "%d button%s", e->buttons, e->buttons == 1 ? "" : "s");
        draw_carousel_card(cx, scale, focus, device_icon(e->name, e->file), brand, rest, details,
                           untested, e->errors);
    }

    /* Position dots, or "3 / 24" when there are too many. */
    if (items <= 16) {
        float x0 = GFX_WIDTH / 2.0f - (items - 1) * 6;
        for (int i = 0; i < items; i++)
            gfx_circle(x0 + i * 12, CAR_DOTS_Y, i == s->card_sel ? 3.5f : 2.5f,
                       i == s->card_sel ? C_ACCENT : C_FAINT);
    } else {
        gfx_textf(FONT_REGULAR, GFX_WIDTH / 2.0f, CAR_DOTS_Y + 4, 0.5f, C_MUTED, ALIGN_CENTER,
                  "%d / %d", s->card_sel + 1, items);
    }

    if (s->card_sel < lib->count && lib->entries[s->card_sel].errors) {
        const LibraryEntry *e = &lib->entries[s->card_sel];
        char line[128];
        snprintf(line, sizeof(line), "%s line %d: %s", e->file, e->first_error.line, e->first_error.message);
        gfx_text_fit(FONT_REGULAR, GFX_WIDTH / 2.0f, INFO_BASE, 0.52f, C_ERROR, ALIGN_CENTER, GFX_WIDTH - 24, line);
    } else if (lib->count == 0) {
        gfx_text_fit(FONT_REGULAR, GFX_WIDTH / 2.0f, INFO_BASE, 0.52f, C_MUTED, ALIGN_CENTER, GFX_WIDTH - 24,
                     "No remotes yet: put *.txt files in PSP/GAME/BeamPSP/remotes");
    } else {
        gfx_text_fit(FONT_REGULAR, GFX_WIDTH / 2.0f, INFO_BASE, 0.55f, s->status_color, ALIGN_CENTER,
                     GFX_WIDTH - 24, s->status);
    }

    static const Hint h[] = {
        { H_CROSS, "Open" }, { H_LEFTRIGHT, "Browse" }, { H_TRIANGLE, "Learn" },
        { H_SQUARE, "Settings" }, { H_START, "Exit" },
    };
    draw_footer(h, 5);
}

/* ---- remote screen ------------------------------------------------------ */

static void key_center(const LayoutKey *k, float *cx, float *cy)
{
    *cx = k->x + k->w / 2.0f;
    *cy = k->y + k->h / 2.0f;
}

/* Rocker body with its label; the halves are drawn as keys. */
static void draw_rocker(int x, const char *label)
{
    gfx_rrect(x, ROCKER_Y + 2, ROCKER_W, ROCKER_H, ROCKER_W / 2.0f, 0x40000000);
    gfx_rrect(x, ROCKER_Y, ROCKER_W, ROCKER_H, ROCKER_W / 2.0f, C_KEY);
    gfx_text(FONT_BOLD, x + ROCKER_W / 2.0f, ROCKER_Y + ROCKER_H / 2.0f + 4, 0.45f, C_FAINT,
             ALIGN_CENTER, label);
}

#define FLASH_FRAMES 16

static void draw_key(const UiState *s, int index)
{
    const LayoutKey *k = &s->layout.keys[index];
    const RemoteButton *b = &s->remote.buttons[k->button];
    int sel = index == s->key_sel;
    int pressed = index == s->key_pressed || (index == s->flash_key && s->flash > FLASH_FRAMES / 2);
    float cx, cy;
    key_center(k, &cx, &cy);
    AtlasRegion icon;
    int has_icon = role_icon((KeyRole)k->role, &icon);
    unsigned int fg = sel ? C_TEXT : C_MUTED;
    unsigned int fill = pressed ? C_ACCENT : sel ? C_KEY_HI : C_KEY;

    switch (k->shape) {
    case SHAPE_ROUND: {
        float r = k->w / 2.0f;
        unsigned int base = k->role == ROLE_POWER ? C_POWER : fill;
        if (sel) {
            gfx_glow(cx, cy, r * 2.2f, gfx_alpha(C_ACCENT, 0x50));
            gfx_circle(cx, cy, r + 2.5f, C_ACCENT);
        }
        gfx_circle(cx, cy + 1.5f, r, 0x40000000);
        gfx_circle(cx, cy, r, pressed ? C_ACCENT : base);
        if (has_icon) {
            unsigned int c = k->role == ROLE_POWER ? C_TEXT : k->role == ROLE_RECORD ? C_POWER : fg;
            gfx_icon(icon, cx, cy, r * 1.15f, c);
        }
        break;
    }
    case SHAPE_RECT:
        if (sel)
            gfx_rrect(k->x - 2, k->y - 2, k->w + 4, k->h + 4, 9, C_ACCENT);
        else
            gfx_rrect(k->x, k->y + 1.5f, k->w, k->h, 7, 0x40000000);
        gfx_rrect(k->x, k->y, k->w, k->h, 7, fill);
        if (k->role >= ROLE_DIGIT_0 && k->role <= ROLE_DIGIT_9)
            gfx_textf(FONT_BOLD, cx, cy + 5, 0.68f, C_TEXT, ALIGN_CENTER, "%d", k->role - ROLE_DIGIT_0);
        else if (has_icon)
            gfx_icon(icon, cx, cy, 15, fg);
        else
            gfx_text_fit(FONT_BOLD, cx, cy + 4, 0.42f, fg, ALIGN_CENTER, k->w - 6, b->name);
        break;
    case SHAPE_ROCKER_UP:
    case SHAPE_ROCKER_DOWN: {
        float iy = k->shape == SHAPE_ROCKER_UP ? k->y + 20 : k->y + k->h - 20;
        if (sel || pressed)
            gfx_circle(cx, iy, 17, pressed ? C_ACCENT : C_KEY_HI);
        if (sel)
            gfx_ring(cx, iy, 18, C_ACCENT);
        if (has_icon)
            gfx_icon(icon, cx, iy, 18, sel ? C_TEXT : C_MUTED);
        break;
    }
    case SHAPE_DPAD:
        if (sel || pressed) {
            gfx_glow(cx, cy, 30, gfx_alpha(C_ACCENT, 0x70));
            gfx_circle(cx, cy, 14, pressed ? C_ACCENT : C_KEY_HI);
        }
        if (has_icon)
            gfx_icon(icon, cx, cy, 20, pressed ? C_TEXT : sel ? C_ACCENT : C_MUTED);
        break;
    case SHAPE_OK:
        if (sel)
            gfx_circle(cx, cy, DPAD_OK_R + 2.5f, C_ACCENT);
        gfx_circle(cx, cy, DPAD_OK_R, pressed ? C_ACCENT : sel ? C_KEY_HI : 0xFF5A4639);
        gfx_text(FONT_BOLD, cx, cy + 5, 0.66f, sel ? C_TEXT : C_MUTED, ALIGN_CENTER, "OK");
        break;
    case SHAPE_COLOR: {
        static const unsigned int colors[4] = { C_KEY_RED, C_KEY_GREEN, C_KEY_YELLOW, C_KEY_BLUE };
        if (sel)
            gfx_rrect(k->x - 2, k->y - 2, k->w + 4, k->h + 4, 8, C_TEXT);
        gfx_rrect(k->x, k->y, k->w, k->h, 6, colors[k->role - ROLE_RED]);
        break;
    }
    default: /* SHAPE_WIDE */
        if (sel)
            gfx_rrect(k->x - 2, k->y - 2, k->w + 4, k->h + 4, 10, C_ACCENT);
        gfx_rrect(k->x, k->y, k->w, k->h, 8, fill);
        if (has_icon) {
            gfx_icon(icon, k->x + 16, cy, 15, sel ? C_TEXT : C_ACCENT);
            gfx_text_fit(FONT_REGULAR, k->x + 30, cy + 4.5f, 0.55f, C_TEXT, ALIGN_LEFT, k->w - 36, b->name);
        } else {
            gfx_text_fit(FONT_REGULAR, cx, cy + 4.5f, 0.55f, C_TEXT, ALIGN_CENTER, k->w - 12, b->name);
        }
        break;
    }

    /* Fading glow after a successful send. */
    if (index == s->flash_key && s->flash > 0) {
        float r = (k->w > k->h ? k->w : k->h) * 0.9f + 8;
        if (k->shape == SHAPE_ROCKER_UP || k->shape == SHAPE_ROCKER_DOWN)
            r = 30;
        float cy2 = cy;
        if (k->shape == SHAPE_ROCKER_UP)
            cy2 = k->y + 20;
        else if (k->shape == SHAPE_ROCKER_DOWN)
            cy2 = k->y + k->h - 20;
        gfx_glow(cx, cy2, r, gfx_alpha(C_ACCENT, (unsigned)(0x90 * s->flash / FLASH_FRAMES)));
    }
}

static int current_page(const UiState *s)
{
    return s->layout.count ? s->layout.keys[s->key_sel].page : 0;
}

static void draw_remote(const UiState *s)
{
    const RemoteLayout *l = &s->layout;
    int page = current_page(s);
    draw_header(s->remote.name);

    /* Page tabs (Remote / More ...). */
    if (l->pages > 1) {
        float x = 300;
        for (int p = 0; p < l->pages; p++) {
            char label[24];
            if (!l->faceplate)
                snprintf(label, sizeof(label), "Page %d", p + 1);
            else if (p == 0)
                snprintf(label, sizeof(label), "Remote");
            else if (l->pages > 2)
                snprintf(label, sizeof(label), "More %d", p);
            else
                snprintf(label, sizeof(label), "More");
            float w = gfx_text_width(FONT_BOLD, 0.45f, label) + 14;
            if (p == page)
                gfx_rrect(x, 8, w, 15, 7.5f, gfx_alpha(C_ACCENT, 0xC0));
            gfx_text(FONT_BOLD, x + w / 2, 19, 0.45f, p == page ? C_TEXT : C_FAINT, ALIGN_CENTER, label);
            x += w + 2;
        }
    }

    if (l->count == 0) {
        gfx_text(FONT_REGULAR, GFX_WIDTH / 2.0f, 130, 0.65f, C_MUTED, ALIGN_CENTER, "This remote has no buttons.");
    } else if (page == 0 && l->faceplate) {
        /* Faceplate decorations under the keys. */
        if (l->has_dpad) {
            gfx_circle(DPAD_CX, DPAD_CY + 2, DPAD_R + 1, 0x40000000);
            gfx_circle(DPAD_CX, DPAD_CY, DPAD_R, C_KEY);
            gfx_circle(DPAD_CX, DPAD_CY, DPAD_OK_R + 4, C_GROOVE);
        }
        if (l->has_vol)
            draw_rocker(l->vol_x, "VOL");
        if (l->has_ch)
            draw_rocker(l->ch_x, "CH");
    }
    for (int i = 0; i < l->count; i++)
        if (l->keys[i].page == page && i != s->key_sel)
            draw_key(s, i);
    if (l->count)
        draw_key(s, s->key_sel); /* on top, so its glow is not covered */

    /* Info line: selected key + code, status on the right. */
    gfx_rect(0, 229, GFX_WIDTH, 1, 0x14FFFFFF);
    if (l->count) {
        const RemoteButton *b = &s->remote.buttons[l->keys[s->key_sel].button];
        gfx_text_fit(FONT_BOLD, 12, INFO_BASE, 0.6f, C_TEXT, ALIGN_LEFT, 150, b->name);
        float end = 12 + gfx_text_width(FONT_BOLD, 0.6f, b->name);
        if (end > 162)
            end = 162;
        char code[48];
        if (b->protocol == PROTO_RAW)
            snprintf(code, sizeof(code), "raw, %d durations", b->raw_count);
        else
            snprintf(code, sizeof(code), "%s  %02X  %02X", ir_protocol_info(b->protocol)->name,
                     b->address, b->command);
        gfx_text(FONT_REGULAR, end + 10, INFO_BASE, 0.5f, C_FAINT, ALIGN_LEFT, code);
    }
    gfx_text_fit(FONT_REGULAR, GFX_WIDTH - 12, INFO_BASE, 0.55f, s->status_color, ALIGN_RIGHT, 200, s->status);

    if (l->pages > 1) {
        static const Hint h[] = {
            { H_CROSS, "Send" }, { H_CIRCLE, "Back" }, { H_DPAD, "Move" }, { H_LR, "Page" },
            { H_SELECT, "IR pulse" },
        };
        draw_footer(h, 5);
    } else {
        static const Hint h[] = {
            { H_CROSS, "Send (hold to repeat)" }, { H_CIRCLE, "Back" }, { H_DPAD, "Move" },
            { H_SELECT, "IR pulse" },
        };
        draw_footer(h, 4);
    }
}

/* ---- learn screen ------------------------------------------------------- */

/* The captured signal as a pulse train in a box. */
static void draw_waveform(const IrTiming *t, float x, float y, float w, float h)
{
    gfx_rrect(x, y, w, h, 6, 0x40000000);
    int total = 0;
    for (int i = 0; i < t->count; i++)
        total += t->us[i];
    if (total <= 0)
        return;
    float px = x + 6, scale = (w - 12) / total, base = y + h - 8, top = y + 8;
    for (int i = 0; i < t->count; i++) {
        float len = t->us[i] * scale;
        if (i % 2 == 0)
            gfx_rect(px, top, len < 1 ? 1 : len, base - top, C_ACCENT);
        else
            gfx_rect(px, base - 1, len, 1, gfx_alpha(C_ACCENT, 0x80));
        px += len;
    }
}

static void draw_learn(const UiState *s)
{
    const IrRxCapture *c = &s->capture;
    draw_header("Learn");

    /* Left card: how to capture and the (experimental) settings. */
    gfx_rrect(12, 40, 196, 186, 12, C_SURFACE);
    gfx_glow(110, 86, 44, gfx_alpha(C_ACCENT, 0x40));
    gfx_circle(110, 86, 28, gfx_alpha(C_ACCENT, 0x30));
    gfx_icon(ICON_LEARN, 110, 86, 34, C_ACCENT);
    gfx_text(FONT_BOLD, 110, 138, 0.62f, C_TEXT, ALIGN_CENTER, "Aim a remote at the PSP");
    gfx_text(FONT_REGULAR, 110, 154, 0.5f, C_MUTED, ALIGN_CENTER, "IR port: top edge, left of L");
    gfx_text(FONT_REGULAR, 110, 168, 0.5f, C_MUTED, ALIGN_CENTER, "then press CROSS and a button.");

    gfx_rect(24, 180, 172, 1, 0x14FFFFFF);
    gfx_text(FONT_REGULAR, 24, 198, 0.5f, C_FAINT, ALIGN_LEFT, "Method");
    gfx_text(FONT_BOLD, 196, 198, 0.5f, C_TEXT, ALIGN_RIGHT, irrx_mode_name((IrRxMode)s->learn_mode));
    gfx_text(FONT_REGULAR, 24, 215, 0.5f, C_FAINT, ALIGN_LEFT, "Baud");
    gfx_textf(FONT_BOLD, 196, 215, 0.5f, C_TEXT, ALIGN_RIGHT, "%d", irrx_baud(s->learn_baud));

    /* Right card: the last capture. */
    float x = 218, w = 250;
    gfx_rrect(x, 40, w, 186, 12, C_SURFACE);
    gfx_text(FONT_REGULAR, x + 14, 60, 0.5f, C_FAINT, ALIGN_LEFT,
             s->learn_number ? "LAST CAPTURE" : "NO CAPTURE YET");
    if (s->learn_number == 0) {
        gfx_icon(ICON_REMOTE, x + w / 2, 124, 40, C_FAINT);
        gfx_text(FONT_REGULAR, x + w / 2, 166, 0.55f, C_MUTED, ALIGN_CENTER, "Captured signals show up here.");
    } else {
        gfx_textf(FONT_REGULAR, x + w - 14, 60, 0.5f, C_FAINT, ALIGN_RIGHT, "#%d", s->learn_number);
        if (c->decoded.protocol != PROTO_NONE) {
            gfx_icon(ICON_CHECK, x + 22, 82, 16, C_OK);
            gfx_text(FONT_BOLD, x + 36, 88, 0.85f, C_OK, ALIGN_LEFT, ir_protocol_info(c->decoded.protocol)->name);
            gfx_textf(FONT_REGULAR, x + 14, 108, 0.58f, C_TEXT, ALIGN_LEFT, "Address  0x%02X", c->decoded.address);
            gfx_textf(FONT_REGULAR, x + 130, 108, 0.58f, C_TEXT, ALIGN_LEFT, "Command  0x%02X", c->decoded.command);
        } else if (c->timing.count > 0) {
            gfx_icon(ICON_WARNING, x + 22, 82, 16, C_WARN);
            gfx_text(FONT_BOLD, x + 36, 88, 0.75f, C_WARN, ALIGN_LEFT, "Unknown protocol");
            gfx_text(FONT_REGULAR, x + 14, 108, 0.55f, C_MUTED, ALIGN_LEFT, "Can be saved as a raw signal.");
        } else {
            gfx_icon(ICON_EXIT, x + 22, 82, 14, C_ERROR);
            gfx_text(FONT_BOLD, x + 36, 88, 0.75f, C_ERROR, ALIGN_LEFT,
                     c->result < 0 ? "Capture failed" : "No signal");
            gfx_text(FONT_REGULAR, x + 14, 108, 0.55f, C_MUTED, ALIGN_LEFT, "Try again closer to the PSP.");
        }
        if (c->carrier_hz > 0)
            gfx_textf(FONT_REGULAR, x + 14, 126, 0.52f, C_MUTED, ALIGN_LEFT, "Carrier ~%d.%d kHz",
                      c->carrier_hz / 1000, c->carrier_hz % 1000 / 100);
        else
            gfx_text(FONT_REGULAR, x + 14, 126, 0.52f, C_MUTED, ALIGN_LEFT, "Carrier unknown (38 kHz)");
        gfx_textf(FONT_REGULAR, x + w - 14, 126, 0.52f, C_MUTED, ALIGN_RIGHT, "%d durations", c->timing.count);
        draw_waveform(&c->timing, x + 12, 136, w - 24, 50);
        gfx_textf(FONT_REGULAR, x + 14, 206, 0.45f, C_FAINT, ALIGN_LEFT,
                  "%d bytes  -  %d bursts  -  errors %d/%d/%d/%d  -  %d dropped", c->count, c->bursts,
                  c->errors[0], c->errors[1], c->errors[2], c->errors[3], c->dropped);
        gfx_textf(FONT_REGULAR, x + 14, 219, 0.45f, C_FAINT, ALIGN_LEFT, "timer %d / %d us  -  result 0x%X",
                  c->timer_us, c->systime_us, (unsigned int)c->result);
    }

    draw_status(s, 12, GFX_WIDTH - 24);
    if (c->timing.count > 0 && s->learn_number > 0) {
        static const Hint h[] = {
            { H_CROSS, "Capture" }, { H_TRIANGLE, "Save" }, { H_SQUARE, "Method" },
            { H_SELECT, "Baud" }, { H_CIRCLE, "Back" },
        };
        draw_footer(h, 5);
    } else {
        static const Hint h[] = {
            { H_CROSS, "Capture" }, { H_SQUARE, "Method" }, { H_SELECT, "Baud" }, { H_CIRCLE, "Back" },
        };
        draw_footer(h, 4);
    }
}

/* ---- settings screen ---------------------------------------------------- */

static const char *carrier_name(int hz, char *buf, int size)
{
    if (hz == 0)
        return "Auto (from remote)";
    snprintf(buf, size, "%d kHz", hz / 1000);
    return buf;
}

static void draw_settings(const UiState *s)
{
    draw_header("Settings");
    static const struct { unsigned char icon; const char *label; const char *help; } rows[SET_COUNT] = {
        { ICON_LEARN,  "IR pulse",           "Width of every IR flash. 8 us works best on most TVs." },
        { ICON_FFWD,   "Extra repeats",      "Repeat frames added to every press, for TVs that miss short presses." },
        { ICON_REMOTE, "Carrier",            "Auto uses the carrier from the remote file." },
        { ICON_HOME,   "Open last remote",   "Skip the list at start and open the last used remote." },
    };
    const Settings *st = &s->settings;
    for (int i = 0; i < SET_COUNT; i++) {
        float x = 16, y = 42 + i * 40, w = GFX_WIDTH - 32, h = 34;
        int sel = i == s->set_sel;
        if (sel) {
            gfx_glow(GFX_WIDTH / 2.0f, y + h / 2, 160, gfx_alpha(C_ACCENT, 0x20));
            gfx_rrect(x - 2, y - 2, w + 4, h + 4, 11, C_ACCENT);
        }
        gfx_rrect(x, y, w, h, 9, sel ? C_SURFACE_HI : C_SURFACE);
        gfx_circle(x + 19, y + h / 2, 11, gfx_alpha(C_ACCENT, sel ? 0x55 : 0x30));
        gfx_icon((AtlasRegion)rows[i].icon, x + 19, y + h / 2, 14, sel ? C_TEXT : C_ACCENT);
        gfx_text(FONT_BOLD, x + 38, y + 22, 0.6f, sel ? C_TEXT : C_MUTED, ALIGN_LEFT, rows[i].label);

        char buf[32];
        const char *value = "";
        switch (i) {
        case SET_PULSE:
            value = irda_pulse_name(irda_pulse());
            break;
        case SET_REPEATS:
            snprintf(buf, sizeof(buf), st->extra_repeats ? "+%d" : "None", st->extra_repeats);
            value = buf;
            break;
        case SET_CARRIER:
            value = carrier_name(st->carrier_hz, buf, sizeof(buf));
            break;
        case SET_OPEN_LAST:
            value = st->open_last ? "On" : "Off";
            break;
        }
        float right = x + w - 14;
        if (sel) {
            gfx_icon(ICON_RIGHT, right - 4, y + h / 2, 14, C_ACCENT);
            right -= 18;
        }
        float vx = gfx_text(FONT_REGULAR, right, y + 22, 0.6f, sel ? C_TEXT : C_MUTED, ALIGN_RIGHT, value);
        (void)vx;
        if (sel) {
            float vw = gfx_text_width(FONT_REGULAR, 0.6f, value);
            gfx_icon(ICON_LEFT, right - vw - 12, y + h / 2, 14, C_ACCENT);
        }
    }

    const char *help = rows[s->set_sel].help;
    if (s->set_sel == SET_CARRIER && st->carrier_hz)
        help = "Forces this carrier on every remote. Use it only if a TV does not react.";
    gfx_text_fit(FONT_REGULAR, 18, 214, 0.52f, C_MUTED, ALIGN_LEFT, GFX_WIDTH - 36, help);
    if (s->status[0])
        draw_status(s, 18, GFX_WIDTH - 36);
    else
        gfx_text(FONT_REGULAR, 18, INFO_BASE, 0.5f, C_FAINT, ALIGN_LEFT,
                 "Saved to settings.txt  -  BeamPSP " BEAMPSP_VERSION);

    static const Hint h[] = {
        { H_DPAD, "Select" }, { H_LEFTRIGHT, "Change" }, { H_CIRCLE, "Back" },
    };
    draw_footer(h, 3);
}

static void render(const UiState *s, const Library *lib)
{
    gfx_begin(C_BG_BOTTOM);
    draw_background();
    if (s->screen == SCREEN_REMOTES)
        draw_remotes(s, lib);
    else if (s->screen == SCREEN_LEARN)
        draw_learn(s);
    else if (s->screen == SCREEN_SETTINGS)
        draw_settings(s);
    else
        draw_remote(s);
    if (s->busy)
        draw_overlay(s->busy, s->status);
    gfx_end();
}

/* ---- actions ------------------------------------------------------------ */

static void learn_capture(UiState *s, const Library *lib)
{
    s->busy = "Listening for 3 seconds...";
    set_status(s, C_MUTED, "Press a button on the remote now.");
    render(s, lib);
#ifdef BEAMPSP_PREVIEW
    if (g_pv.scripted)
        preview_shot("preview_14_overlay");
#endif

    int baud = irrx_baud(s->learn_baud);
    int ret = irrx_capture((IrRxMode)s->learn_mode, baud, LEARN_DURATION_US, &s->capture);
#ifdef BEAMPSP_PREVIEW
    preview_fake_capture(&s->capture);
    ret = 0;
#endif
    s->learn_number++;
    s->busy = NULL;

    char path[64], msg[96];
    snprintf(path, sizeof(path), LEARN_DIR "/capture_%02d.bin", s->learn_number);
    int saved = irrx_save(&s->capture, path);

    if (ret == -2)
        set_status(s, C_ERROR, "Hardware timer check failed, try the driver method.");
    else if (ret < 0)
        set_status(s, C_ERROR, "Capture failed, see log.txt");
    else if (s->capture.timing.count > 0) {
        snprintf(msg, sizeof(msg), "Captured. Press TRIANGLE to save it%s.",
                 saved < 0 ? " (capture file failed)" : "");
        set_status(s, C_OK, msg);
        s->flash = FLASH_FRAMES;
        s->flash_key = s->key_sel;
    } else {
        set_status(s, C_MUTED, "Nothing received.");
    }
}

/*
 * Ask for a name with the on-screen keyboard, then append the last capture
 * to remotes/learned.txt and rescan the list.
 */
static void learn_save(UiState *s, Library *lib, volatile int *running)
{
    char path[LIBRARY_PATH_MAX + 32], name[REMOTE_NAME_MAX], typed[REMOTE_NAME_MAX], msg[96];
    snprintf(path, sizeof(path), "%s/" LEARNED_FILE_NAME, lib->dir);

    learned_next_name(path, name, sizeof(name));
    if (!osk_input("Button name", name, typed, sizeof(typed), running)) {
        set_status(s, C_MUTED, "Not saved.");
        return;
    }
    int ret = learned_append(path, &s->capture.decoded, &s->capture.timing,
                             s->capture.carrier_hz, typed, name, sizeof(name));
    log_printf("learn save to %s: %d (%s)", path, ret, ret == 0 ? name : "-");
    if (ret == 0) {
        snprintf(msg, sizeof(msg), "Saved '%s' to the Learned remote.", name);
        set_status(s, C_OK, msg);
        library_scan(lib, lib->dir);
        s->card_sel = 0;
        s->card_pos = 0;
    } else {
        set_status(s, C_ERROR, ret == -2 ? "learned.txt is full (64 buttons)."
                             : ret == -3 ? "Nothing to save." : "Could not write learned.txt.");
    }
}

static void open_remote(UiState *s, const Library *lib)
{
    library_load(lib, s->card_sel, &s->remote);
    if (strcmp(s->settings.last_remote, lib->entries[s->card_sel].file) != 0) {
        snprintf(s->settings.last_remote, sizeof(s->settings.last_remote), "%s",
                 lib->entries[s->card_sel].file);
        s->settings_dirty = 1;
    }
    layout_build(&s->remote, &s->layout);
    s->screen = SCREEN_REMOTE;
    s->key_sel = 0;
    s->key_pressed = -1;
    /* Start on the power key if there is one. */
    for (int i = 0; i < s->layout.count; i++)
        if (s->layout.keys[i].role == ROLE_POWER && s->layout.keys[i].page == 0)
            s->key_sel = i;
    set_status(s, C_FAINT, "");
    log_printf("open remote '%s' (%s): %d keys, %d page(s), faceplate %d", s->remote.name,
               lib->entries[s->card_sel].file, s->layout.count, s->layout.pages, s->layout.faceplate);
}

static void ensure_irda_open(UiState *s);

/* Send the selected key; keeps repeating while CROSS stays held. */
static void send_selected(UiState *s, const Library *lib, volatile int *running)
{
    const RemoteButton *b = &s->remote.buttons[s->layout.keys[s->key_sel].button];
    char msg[96];

    ensure_irda_open(s);
    s->key_pressed = s->key_sel;
    set_status(s, C_ACCENT, "Sending...");
    render(s, lib);

    IrSendInfo info;
    int ret;
#ifdef BEAMPSP_PREVIEW
    if (!irda_is_open()) {
        memset(&info, 0, sizeof(info));
        info.frames = 1;
        info.carrier_hz = remote_button_carrier(&s->remote, b);
        sceKernelDelayThread(150000);
        ret = IR_SEND_OK;
    } else
#endif
    {
        ret = ir_send_start(&s->remote, b, &info);
        if (ret == IR_SEND_OK) {
            while (*running && cross_held()) {
                snprintf(msg, sizeof(msg), "Repeating...  %d", info.frames);
                set_status(s, C_ACCENT, msg);
                render(s, lib);
                ret = ir_send_continue(&info);
                if (ret != IR_SEND_OK)
                    break;
            }
            int fin = ir_send_finish(&info);
            if (ret == IR_SEND_OK)
                ret = fin;
        }
    }
    s->key_pressed = -1;

    if (ret == IR_SEND_OK) {
        if (info.frames > 1)
            snprintf(msg, sizeof(msg), "Sent  x%d", info.frames);
        else
            snprintf(msg, sizeof(msg), "Sent");
        set_status(s, C_OK, msg);
    } else {
        set_status(s, C_ERROR, ir_send_error_text(ret));
        log_printf("send '%s' failed: %s (io %d)", b->name, ir_send_error_text(ret), info.io_result);
    }
}

/* Remote list: move the carousel selection by dx (no wrap). */
static void move_card(UiState *s, const Library *lib, int dx)
{
    int sel = s->card_sel + dx;
    if (sel >= 0 && sel <= lib->count)
        s->card_sel = sel;
}

/* ---- settings / power ---------------------------------------------------- */

static void save_settings(UiState *s)
{
    if (!s->settings_dirty)
        return;
    int ret = settings_save(SETTINGS_PATH, &s->settings);
    log_printf("settings saved: %d", ret);
    s->settings_dirty = 0;
}

static void apply_settings(UiState *s)
{
    Settings *st = &s->settings;
    if (st->pulse >= 0 && st->pulse < irda_pulse_count())
        irda_set_pulse(st->pulse);
    if (st->learn_mode < 0 || st->learn_mode >= IRRX_MODE_COUNT)
        st->learn_mode = 0;
    if (st->learn_baud < 0 || st->learn_baud >= irrx_baud_count())
        st->learn_baud = 0;
    s->learn_mode = st->learn_mode;
    s->learn_baud = st->learn_baud;
    ir_send_set_options(st->extra_repeats, st->carrier_hz);
}

/* Settings screen: LEFT / RIGHT change the selected row by dir. */
static void change_setting(UiState *s, int dir)
{
    Settings *st = &s->settings;
    switch (s->set_sel) {
    case SET_PULSE: {
        int n = irda_pulse_count();
        int next = (irda_pulse() + dir + n) % n;
        irda_set_pulse(next);
        st->pulse = next;
        log_printf("pulse -> %s", irda_pulse_name(next));
        break;
    }
    case SET_REPEATS:
        st->extra_repeats += dir;
        if (st->extra_repeats < 0)
            st->extra_repeats = SETTINGS_MAX_EXTRA_REPEATS;
        if (st->extra_repeats > SETTINGS_MAX_EXTRA_REPEATS)
            st->extra_repeats = 0;
        break;
    case SET_CARRIER: {
        int i = 0;
        while (i < SETTINGS_CARRIER_COUNT && k_settings_carriers[i] != st->carrier_hz)
            i++;
        i = (i + dir + SETTINGS_CARRIER_COUNT) % SETTINGS_CARRIER_COUNT;
        st->carrier_hz = k_settings_carriers[i];
        break;
    }
    case SET_OPEN_LAST:
        st->open_last = !st->open_last;
        break;
    }
    ir_send_set_options(st->extra_repeats, st->carrier_hz);
    s->settings_dirty = 1;
}

static volatile int g_power_info = 0;     /* last PSP_POWER_CB_* flags */
static volatile int g_sleep_request = 0;  /* power switch pushed */
static volatile int g_resumed = 0;        /* woke up from sleep */

void ui_notify_power(int info)
{
    if (info & PSP_POWER_CB_POWER_SWITCH)
        g_sleep_request = 1;
    if (info & (PSP_POWER_CB_RESUMING | PSP_POWER_CB_RESUME_COMPLETE))
        g_resumed = 1;
    g_power_info = info;
}

/*
 * The IrDA driver refuses to sleep while irda0: is open: close it when the
 * power switch is pushed (the pending sleep then goes ahead), reopen it
 * after resume. If the PSP did not go to sleep by itself, ask for it.
 */
static void handle_power(UiState *s)
{
    static int last_info = 0, parked = 0, wait_frames = 0;
    int info = g_power_info;
    if (info != last_info) {
        log_printf("power event 0x%08X", info);
        last_info = info;
    }

    if (g_sleep_request) {
        g_sleep_request = 0;
        if (irda_is_open()) {
            log_printf("power switch: closing irda0: so the PSP can sleep");
            irda_close();
            parked = 1;
            wait_frames = 120;
        }
    }
    if (g_resumed) {
        g_resumed = 0;
        wait_frames = 0;
        if (parked || !irda_is_open()) {
            log_printf("resumed: reopening irda0:");
            irda_close();
            irda_open();
            apply_settings(s);
            parked = 0;
            set_status(s, C_MUTED, "Woke up from sleep: IR port reopened.");
        }
    }
    if (wait_frames > 0 && --wait_frames == 0 && parked && !irda_is_open()) {
        int ret = scePowerRequestSuspend();
        log_printf("no sleep after closing irda0:, scePowerRequestSuspend: 0x%08X", ret);
    }
}

/* Before a send: reopen the port if it was parked for a sleep that did not happen. */
static void ensure_irda_open(UiState *s)
{
    if (!irda_is_open()) {
        log_printf("irda0: closed before a send, reopening");
        irda_open();
        apply_settings(s);
    }
}

/* One warning per session when the battery runs low (the IR LED gets weaker). */
static void check_battery(UiState *s)
{
    if (s->low_battery_warned || !scePowerIsBatteryExist() || scePowerIsBatteryCharging())
        return;
    int pct = scePowerGetBatteryLifePercent();
    if (pct >= 0 && pct <= LOW_BATTERY_PCT) {
        s->low_battery_warned = 1;
        log_printf("battery low: %d%%", pct);
        set_status(s, C_WARN, "Battery low: the IR range gets shorter.");
    }
}

/* ---- main loop ---------------------------------------------------------- */

void ui_run(Library *lib, volatile int *running)
{
    static UiState s;
    Input in;
    memset(&s, 0, sizeof(s));
    memset(&in, 0, sizeof(in));
    s.key_pressed = -1;
    set_status(&s, C_FAINT, "");
#ifdef BEAMPSP_PREVIEW
    preview_init();
#endif

    int loaded = settings_load(SETTINGS_PATH, &s.settings);
    log_printf("settings: %s, last '%s', pulse %d, repeats +%d, carrier %d, open last %d",
               loaded == 0 ? "loaded" : "defaults", s.settings.last_remote, s.settings.pulse,
               s.settings.extra_repeats, s.settings.carrier_hz, s.settings.open_last);
    apply_settings(&s);
    for (int i = 0; i < lib->count; i++) {
        if (s.settings.last_remote[0] && strcmp(lib->entries[i].file, s.settings.last_remote) == 0) {
            s.card_sel = i;
            s.card_pos = (float)i;
            if (s.settings.open_last && lib->entries[i].errors == 0)
                open_remote(&s, lib);
        }
    }

    while (*running) {
        unsigned int pressed = read_input(&in);
        handle_power(&s);
        check_battery(&s);

        if (s.screen == SCREEN_REMOTES) {
            if (pressed & PSP_CTRL_START)
                break;
            if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER))  move_card(&s, lib, -1);
            if (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER)) move_card(&s, lib, 1);
            if (pressed & PSP_CTRL_SQUARE) {
                s.screen = SCREEN_SETTINGS;
                set_status(&s, C_FAINT, "");
            }
            int learn_card = s.card_sel == lib->count;
            if ((pressed & PSP_CTRL_CROSS) && !learn_card)
                open_remote(&s, lib);
            else if ((pressed & PSP_CTRL_TRIANGLE) || ((pressed & PSP_CTRL_CROSS) && learn_card)) {
                s.screen = SCREEN_LEARN;
                set_status(&s, C_FAINT, "Experimental: details also go to log.txt");
                log_printf("learn screen");
            }
        } else if (s.screen == SCREEN_SETTINGS) {
            if (pressed & PSP_CTRL_UP)
                s.set_sel = (s.set_sel + SET_COUNT - 1) % SET_COUNT;
            if (pressed & PSP_CTRL_DOWN)
                s.set_sel = (s.set_sel + 1) % SET_COUNT;
            if (pressed & PSP_CTRL_LEFT)
                change_setting(&s, -1);
            if (pressed & (PSP_CTRL_RIGHT | PSP_CTRL_CROSS))
                change_setting(&s, 1);
            if (pressed & PSP_CTRL_CIRCLE) {
                save_settings(&s);
                s.screen = SCREEN_REMOTES;
                set_status(&s, C_FAINT, "");
            }
        } else if (s.screen == SCREEN_LEARN) {
            if (pressed & PSP_CTRL_CIRCLE) {
                s.screen = SCREEN_REMOTES;
                set_status(&s, C_FAINT, "");
                save_settings(&s);
            }
            if (pressed & PSP_CTRL_SQUARE) {
                s.learn_mode = (s.learn_mode + 1) % IRRX_MODE_COUNT;
                s.settings.learn_mode = s.learn_mode;
                s.settings_dirty = 1;
            }
            if (pressed & PSP_CTRL_SELECT) {
                s.learn_baud = (s.learn_baud + 1) % irrx_baud_count();
                s.settings.learn_baud = s.learn_baud;
                s.settings_dirty = 1;
            }
            if (pressed & PSP_CTRL_CROSS) {
                learn_capture(&s, lib);
                in.old = 0xFFFFFFFF; /* ignore buttons pressed during the capture */
            }
            if ((pressed & PSP_CTRL_TRIANGLE) && s.learn_number > 0 && s.capture.timing.count > 0) {
                learn_save(&s, lib, running);
                in.old = 0xFFFFFFFF;
            }
        } else {
            RemoteLayout *l = &s.layout;
            if (pressed & PSP_CTRL_CIRCLE) {
                s.screen = SCREEN_REMOTES;
                set_status(&s, C_FAINT, "");
                save_settings(&s);
            }
            if (pressed & PSP_CTRL_UP)    s.key_sel = layout_move(l, s.key_sel, 0, -1);
            if (pressed & PSP_CTRL_DOWN)  s.key_sel = layout_move(l, s.key_sel, 0, 1);
            if (pressed & PSP_CTRL_LEFT)  s.key_sel = layout_move(l, s.key_sel, -1, 0);
            if (pressed & PSP_CTRL_RIGHT) s.key_sel = layout_move(l, s.key_sel, 1, 0);
            if (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
                int page = current_page(&s) + ((pressed & PSP_CTRL_RTRIGGER) ? 1 : -1);
                if (page >= 0 && page < l->pages) {
                    int k = layout_first_on_page(l, page);
                    if (k >= 0)
                        s.key_sel = k;
                }
            }
            if ((pressed & PSP_CTRL_CROSS) && l->count > 0 && s.screen == SCREEN_REMOTE)
                send_selected(&s, lib, running);
            if (pressed & PSP_CTRL_SELECT) {
                int next = (irda_pulse() + 1) % irda_pulse_count();
                char msg[64];
                if (irda_set_pulse(next) == 0) {
                    snprintf(msg, sizeof(msg), "IR pulse: %s", irda_pulse_name(next));
                    set_status(&s, C_OK, msg);
                    s.settings.pulse = next;
                    s.settings_dirty = 1;
                } else {
                    set_status(&s, C_ERROR, "Could not change the IR pulse");
                }
                log_printf("pulse -> %s", irda_pulse_name(next));
            }
        }

        /* Ease the carousel towards the selection. */
        s.card_pos += (s.card_sel - s.card_pos) * 0.28f;
        if (fabsf(s.card_sel - s.card_pos) < 0.005f)
            s.card_pos = (float)s.card_sel;

        render(&s, lib);
        if (s.flash > 0)
            s.flash--;
#ifdef BEAMPSP_PREVIEW
        preview_after_frame(pressed, running);
#endif
    }
    save_settings(&s);
}
