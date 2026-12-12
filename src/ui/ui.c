#include "ui.h"
#include "osk.h"
#include "theme.h"
#include "../gfx/gfx.h"
#include "../ir/irda.h"
#include "../ir/irrx.h"
#include "../ir/sender.h"
#include "../storage/learned.h"
#include "../util/log.h"
#include "../version.h"

#include <pspctrl.h>
#include <stdio.h>
#include <string.h>

#define REPEAT_DELAY   18  /* frames before a held D-pad repeats */
#define REPEAT_RATE    4   /* frames between repeats */

#define LEARN_DIR         "ms0:/PSP/GAME/BeamPSP"
#define LEARN_DURATION_US 3000000

typedef enum { SCREEN_REMOTES, SCREEN_BUTTONS, SCREEN_LEARN } Screen;

typedef struct {
    Screen screen;
    int remote_sel, remote_top;
    int button_sel, button_top;
    Remote remote;            /* currently opened remote */
    char status[96];
    unsigned int status_color;
    const char *busy;         /* overlay message while blocked, NULL = none */
    int learn_mode;           /* IrRxMode */
    int learn_baud;           /* index into irrx bauds */
    int learn_number;         /* captures taken this session */
    IrRxCapture capture;      /* last capture */
} UiState;

typedef struct {
    unsigned int old;
    int held_frames;
} Input;

typedef struct {
    GfxIcon icon;
    const char *label;
} Hint;

/* ---- preview driver (PPSSPP only, see tools/preview.sh) ---------------- */

#ifdef BEAMPSP_PREVIEW
#include "../ir/encoders/samsung.h"

typedef struct {
    unsigned int buttons;  /* pressed for one frame */
    int frames;            /* frames to wait afterwards */
    const char *shot;      /* screenshot taken after the wait, or NULL */
} PreviewStep;

static const PreviewStep k_preview[] = {
    { 0,                  20, "01_remotes" },
    { PSP_CTRL_DOWN,       3, NULL },
    { PSP_CTRL_DOWN,       3, NULL },
    { PSP_CTRL_DOWN,       6, "02_remotes_selected" },
    { PSP_CTRL_CROSS,      6, "03_buttons" },
    { PSP_CTRL_RIGHT,      3, NULL },
    { PSP_CTRL_DOWN,       6, "04_buttons_scrolled" },
    { PSP_CTRL_SELECT,     6, "05_pulse" },
    { PSP_CTRL_CROSS,     10, "06_send_error" },
    { PSP_CTRL_CIRCLE,     3, NULL },
    { PSP_CTRL_DOWN,       3, NULL },
    { PSP_CTRL_DOWN,       6, "07_remote_with_errors" },
    { PSP_CTRL_TRIANGLE,   6, "08_learn" },
    { PSP_CTRL_CROSS,     10, "10_learn_result" },  /* 09 is the capture overlay */
    { PSP_CTRL_SELECT,     6, NULL },
    { PSP_CTRL_SQUARE,     6, "11_learn_settings" },
};
#define PREVIEW_STEPS ((int)(sizeof(k_preview) / sizeof(k_preview[0])))

static struct {
    int step, wait, pressed;
    int done;
} g_pv;

/* Buttons to fake this frame. */
static unsigned int preview_buttons(void)
{
    if (g_pv.done || g_pv.step >= PREVIEW_STEPS)
        return 0;
    if (!g_pv.pressed) {
        g_pv.pressed = 1;
        g_pv.wait = k_preview[g_pv.step].frames;
        return k_preview[g_pv.step].buttons;
    }
    return 0;
}

static void preview_shot(const char *name)
{
    char path[96];
    snprintf(path, sizeof(path), LEARN_DIR "/preview_%s.bmp", name);
    log_printf("preview shot %s: %d", path, gfx_screenshot(path));
}

/* After a frame was shown: count down, screenshot, next step. */
static void preview_after_frame(volatile int *running)
{
    if (g_pv.done || !g_pv.pressed || --g_pv.wait > 0)
        return;
    if (k_preview[g_pv.step].shot)
        preview_shot(k_preview[g_pv.step].shot);
    g_pv.pressed = 0;
    if (++g_pv.step >= PREVIEW_STEPS) {
        g_pv.done = 1;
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

/* Pressed this frame, plus auto-repeat for UP/DOWN while held. */
static unsigned int read_input(Input *in)
{
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
#ifdef BEAMPSP_PREVIEW
    pad.Buttons |= preview_buttons();
#endif
    unsigned int pressed = pad.Buttons & ~in->old;
    unsigned int nav = pad.Buttons & (PSP_CTRL_UP | PSP_CTRL_DOWN);

    if (nav && nav == (in->old & (PSP_CTRL_UP | PSP_CTRL_DOWN))) {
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

static void set_status(UiState *s, unsigned int color, const char *text)
{
    snprintf(s->status, sizeof(s->status), "%s", text);
    s->status_color = color;
}

/* Keep `sel` in [0, count) and the scroll window around it. */
static void move_selection(int *sel, int *top, int count, int delta)
{
    if (count <= 0) {
        *sel = *top = 0;
        return;
    }
    *sel += delta;
    if (*sel < 0)
        *sel = 0;
    if (*sel >= count)
        *sel = count - 1;
    if (*sel < *top)
        *top = *sel;
    if (*sel >= *top + LIST_ROWS)
        *top = *sel - LIST_ROWS + 1;
}

/* ---- drawing helpers -------------------------------------------------- */

static void draw_header(const char *title)
{
    gfx_rect(0, 0, GFX_WIDTH, HEADER_H, C_PANEL);
    gfx_rect(0, HEADER_H, GFX_WIDTH, 2, C_ACCENT);
    float x = gfx_text(FONT_BOLD, 12, 20, 0.8f, C_ACCENT, ALIGN_LEFT, "BeamPSP");
    gfx_rect((int)x + 8, 9, 1, 14, C_DIM);
    gfx_text_fit(FONT_REGULAR, x + 16, 20, 0.7f, C_TEXT, 380 - x, title);
    gfx_text(FONT_REGULAR, GFX_WIDTH - 12, 20, 0.55f, C_DIM, ALIGN_RIGHT, BEAMPSP_VERSION);
}

static void draw_footer(const Hint *hints, int count)
{
    gfx_rect(0, FOOTER_Y, GFX_WIDTH, GFX_HEIGHT - FOOTER_Y, C_PANEL);
    int x = 10;
    for (int i = 0; i < count; i++) {
        x += gfx_icon(hints[i].icon, x, FOOTER_Y + 3, 18) + 4;
        x = (int)gfx_text(FONT_REGULAR, x, FOOTER_Y + 16, 0.55f, C_TEXT, ALIGN_LEFT, hints[i].label) + 14;
    }
}

static void draw_status(const UiState *s)
{
    gfx_text_fit(FONT_REGULAR, 12, STATUS_BASE, 0.6f, s->status_color, GFX_WIDTH - 24, s->status);
}

/* Row background for list item `row` (0 = first visible). Returns its top y. */
static int draw_row(int row, int selected)
{
    int y = LIST_Y + row * ROW_H;
    if (selected) {
        gfx_rect(6, y, LIST_W, ROW_H, C_SELECTED);
        gfx_rect(6, y, 3, ROW_H, C_ACCENT);
    }
    return y;
}

static void draw_scrollbar(int count, int top)
{
    if (count <= LIST_ROWS)
        return;
    int track = LIST_ROWS * ROW_H;
    int thumb = track * LIST_ROWS / count;
    if (thumb < 10)
        thumb = 10;
    int pos = (track - thumb) * top / (count - LIST_ROWS);
    gfx_rect(GFX_WIDTH - 9, LIST_Y, 3, track, C_PANEL);
    gfx_rect(GFX_WIDTH - 9, LIST_Y + pos, 3, thumb, C_DIM);
}

/* Centered box with a message, drawn over the screen while blocked. */
static void draw_overlay(const char *title, const char *line)
{
    gfx_rect(0, 0, GFX_WIDTH, GFX_HEIGHT, 0xA0000000);
    int w = 360, h = 70, x = (GFX_WIDTH - w) / 2, y = (GFX_HEIGHT - h) / 2;
    gfx_rect(x, y, w, h, C_PANEL);
    gfx_rect(x, y, w, 2, C_ACCENT);
    gfx_text(FONT_BOLD, GFX_WIDTH / 2.0f, y + 28, 0.75f, C_TEXT, ALIGN_CENTER, title);
    gfx_text(FONT_REGULAR, GFX_WIDTH / 2.0f, y + 52, 0.6f, C_DIM, ALIGN_CENTER, line);
}

/* ---- screens ---------------------------------------------------------- */

static void draw_remotes(const UiState *s, const Library *lib)
{
    draw_header("Remotes");

    if (lib->count == 0) {
        gfx_text(FONT_BOLD, GFX_WIDTH / 2.0f, 100, 0.8f, C_ERROR, ALIGN_CENTER, "No remotes found");
        gfx_text(FONT_REGULAR, GFX_WIDTH / 2.0f, 128, 0.6f, C_TEXT, ALIGN_CENTER,
                 "Put remote files (*.txt) in:");
        gfx_text_fit(FONT_REGULAR, 40, 148, 0.6f, C_DIM, GFX_WIDTH - 80, lib->dir);
        draw_status(s);
        static const Hint h[] = { { ICON_TRIANGLE, "Learn" }, { ICON_START, "Exit" } };
        draw_footer(h, 2);
        return;
    }

    for (int i = s->remote_top; i < lib->count && i < s->remote_top + LIST_ROWS; i++) {
        const LibraryEntry *e = &lib->entries[i];
        int sel = i == s->remote_sel;
        int y = draw_row(i - s->remote_top, sel);
        char count[24];
        snprintf(count, sizeof(count), "%d buttons", e->buttons);
        float cw = gfx_text_width(FONT_REGULAR, 0.55f, count);
        gfx_text(FONT_REGULAR, LIST_RIGHT, y + 13, 0.55f, C_DIM, ALIGN_RIGHT, count);
        float right = LIST_RIGHT - cw - 8;
        if (e->errors) {
            gfx_rect((int)right - 14, y + 3, 14, ROW_H - 6, C_ERROR);
            gfx_text(FONT_BOLD, right - 7, y + 13, 0.55f, C_TEXT, ALIGN_CENTER, "!");
            right -= 22;
        }
        gfx_text_fit(sel ? FONT_BOLD : FONT_REGULAR, 16, y + 13, 0.68f,
                     sel ? C_TEXT : C_TEXT_SOFT, right - 24, e->name);
    }
    draw_scrollbar(lib->count, s->remote_top);

    const LibraryEntry *e = &lib->entries[s->remote_sel];
    if (e->errors) {
        char line[128];
        snprintf(line, sizeof(line), "%s line %d: %s%s", e->file, e->first_error.line,
                 e->first_error.message, e->errors > 1 ? "  (more in log.txt)" : "");
        gfx_text_fit(FONT_REGULAR, 12, DETAIL_BASE, 0.55f, C_ERROR, GFX_WIDTH - 24, line);
    } else {
        gfx_text_fit(FONT_REGULAR, 12, DETAIL_BASE, 0.55f, C_DIM, GFX_WIDTH - 24, e->file);
    }
    draw_status(s);
    static const Hint h[] = {
        { ICON_CROSS, "Open" }, { ICON_DPAD, "Select" }, { ICON_TRIANGLE, "Learn" }, { ICON_START, "Exit" },
    };
    draw_footer(h, 4);
}

static void draw_buttons(const UiState *s)
{
    const Remote *r = &s->remote;
    draw_header(r->name);

    for (int i = s->button_top; i < r->button_count && i < s->button_top + LIST_ROWS; i++) {
        const RemoteButton *b = &r->buttons[i];
        const IrProtocolInfo *info = ir_protocol_info(b->protocol);
        int sel = i == s->button_sel;
        int y = draw_row(i - s->button_top, sel);
        unsigned int code_color = info->implemented ? C_DIM : C_ERROR;
        float code_w;
        if (b->protocol == PROTO_RAW) {
            char code[32];
            snprintf(code, sizeof(code), "raw, %d durations", b->raw_count);
            code_w = gfx_text_width(FONT_REGULAR, 0.55f, code);
            gfx_text(FONT_REGULAR, LIST_RIGHT, y + 13, 0.55f, code_color, ALIGN_RIGHT, code);
        } else {
            /* Fixed columns: protocol | address | command. */
            gfx_textf(FONT_REGULAR, LIST_RIGHT, y + 13, 0.55f, code_color, ALIGN_RIGHT, "%02X", b->command);
            gfx_textf(FONT_REGULAR, LIST_RIGHT - 30, y + 13, 0.55f, code_color, ALIGN_RIGHT,
                      b->address > 0xFF ? "%04X" : "%02X", b->address);
            gfx_text(FONT_REGULAR, LIST_RIGHT - 66, y + 13, 0.55f, code_color, ALIGN_RIGHT, info->name);
            code_w = 66 + gfx_text_width(FONT_REGULAR, 0.55f, info->name);
        }
        gfx_text_fit(sel ? FONT_BOLD : FONT_REGULAR, 16, y + 13, 0.68f,
                     sel ? C_TEXT : C_TEXT_SOFT, LIST_RIGHT - code_w - 30, b->name);
    }
    if (r->button_count == 0)
        gfx_text(FONT_REGULAR, GFX_WIDTH / 2.0f, 100, 0.65f, C_DIM, ALIGN_CENTER, "This remote has no buttons.");
    draw_scrollbar(r->button_count, s->button_top);

    char line[96];
    if (r->error_count)
        snprintf(line, sizeof(line), "%d buttons, %d line(s) skipped (see log.txt)",
                 r->button_count, r->error_count);
    else
        snprintf(line, sizeof(line), "%d buttons", r->button_count);
    gfx_text(FONT_REGULAR, 12, DETAIL_BASE, 0.55f, r->error_count ? C_ERROR : C_DIM, ALIGN_LEFT, line);
    snprintf(line, sizeof(line), "IR pulse: %s", irda_pulse_name(irda_pulse()));
    gfx_text(FONT_REGULAR, GFX_WIDTH - 12, DETAIL_BASE, 0.55f, C_DIM, ALIGN_RIGHT, line);

    draw_status(s);
    static const Hint h[] = {
        { ICON_CROSS, "Send (hold)" }, { ICON_CIRCLE, "Back" }, { ICON_DPAD, "Select / page" },
        { ICON_SELECT, "IR pulse" },
    };
    draw_footer(h, 4);
}

static void draw_learn(const UiState *s)
{
    const IrRxCapture *c = &s->capture;
    draw_header("Learn (experimental)");

    /* Left column: settings, help, capture summary. */
    float y = 52, lh = 15;
    gfx_text(FONT_REGULAR, 12, y, 0.62f, C_DIM, ALIGN_LEFT, "Mode");
    gfx_text(FONT_BOLD, 60, y, 0.62f, C_TEXT, ALIGN_LEFT, irrx_mode_name((IrRxMode)s->learn_mode));
    gfx_icon(ICON_SQUARE, 200, (int)y - 12, 16);
    y += lh + 3;
    gfx_text(FONT_REGULAR, 12, y, 0.62f, C_DIM, ALIGN_LEFT, "Baud");
    gfx_textf(FONT_BOLD, 60, y, 0.62f, C_TEXT, ALIGN_LEFT, "%d", irrx_baud(s->learn_baud));
    gfx_icon(ICON_SELECT, 200, (int)y - 12, 16);
    y += lh + 6;

    if (s->learn_number == 0) {
        static const char *const help[] = {
            "Press CROSS, then point a remote at the",
            "PSP's IR port (top edge) and press one",
            "of its buttons within 3 seconds.",
        };
        for (int i = 0; i < 3; i++, y += lh)
            gfx_text(FONT_REGULAR, 12, y, 0.6f, C_TEXT_SOFT, ALIGN_LEFT, help[i]);
    } else {
        gfx_textf(FONT_BOLD, 12, y, 0.62f, C_ACCENT, ALIGN_LEFT, "Capture #%d  (%s, %d)",
                  s->learn_number, irrx_mode_name(c->mode), c->baud);
        y += lh;
        if (c->decoded.protocol != PROTO_NONE) {
            gfx_textf(FONT_BOLD, 12, y, 0.62f, C_OK, ALIGN_LEFT, "%s  0x%02X  0x%02X",
                      ir_protocol_info(c->decoded.protocol)->name, c->decoded.address, c->decoded.command);
        } else if (c->timing.count > 0) {
            gfx_text(FONT_BOLD, 12, y, 0.62f, C_WARN, ALIGN_LEFT, "Unknown protocol (saved as raw)");
        } else {
            gfx_text(FONT_BOLD, 12, y, 0.62f, C_ERROR, ALIGN_LEFT,
                     c->result < 0 ? "Capture failed" : "No signal found");
        }
        y += lh;
        if (c->carrier_hz > 0)
            gfx_textf(FONT_REGULAR, 12, y, 0.58f, C_TEXT_SOFT, ALIGN_LEFT, "Carrier ~%d.%d kHz (estimated)",
                      c->carrier_hz / 1000, c->carrier_hz % 1000 / 100);
        else
            gfx_text(FONT_REGULAR, 12, y, 0.58f, C_TEXT_SOFT, ALIGN_LEFT, "Carrier unknown (38 kHz used)");
        y += lh;
        gfx_textf(FONT_REGULAR, 12, y, 0.55f, C_DIM, ALIGN_LEFT, "events %d  bursts %d  dropped %d",
                  c->count, c->bursts, c->dropped);
        y += lh - 2;
        gfx_textf(FONT_REGULAR, 12, y, 0.55f, C_DIM, ALIGN_LEFT, "errors FE %d PE %d BE %d OE %d",
                  c->errors[0], c->errors[1], c->errors[2], c->errors[3]);
        y += lh - 2;
        gfx_textf(FONT_REGULAR, 12, y, 0.55f, C_DIM, ALIGN_LEFT, "timer %d / %d us  result 0x%X",
                  c->timer_us, c->systime_us, (unsigned int)c->result);
    }

    /* Right column: the signal's durations. */
    if (s->learn_number > 0) {
        int x0 = 248;
        gfx_rect(x0 - 8, LIST_Y, 1, LIST_ROWS * ROW_H + 14, C_PANEL);
        gfx_textf(FONT_BOLD, x0, 50, 0.58f, C_TEXT, ALIGN_LEFT, "Signal: %d durations (us)", c->timing.count);
        int cols = 6, max = cols * 12;
        for (int i = 0; i < c->timing.count && i < max; i++) {
            float x = x0 + 34 + (i % cols) * 36.0f, yy = 64 + (i / cols) * 12.5f;
            gfx_textf(FONT_REGULAR, x, yy, 0.5f, i % 2 == 0 ? C_TEXT : C_DIM, ALIGN_RIGHT,
                      "%d", c->timing.us[i]);
        }
        if (c->timing.count > max)
            gfx_textf(FONT_REGULAR, x0, 64 + 12 * 12.5f, 0.5f, C_DIM, ALIGN_LEFT,
                      "+%d more (see log.txt)", c->timing.count - max);
    }

    draw_status(s);
    if (c->timing.count > 0 && s->learn_number > 0) {
        static const Hint h[] = {
            { ICON_CROSS, "Capture" }, { ICON_TRIANGLE, "Save" }, { ICON_SQUARE, "Mode" },
            { ICON_SELECT, "Baud" }, { ICON_CIRCLE, "Back" },
        };
        draw_footer(h, 5);
    } else {
        static const Hint h[] = {
            { ICON_CROSS, "Capture" }, { ICON_SQUARE, "Mode" }, { ICON_SELECT, "Baud" },
            { ICON_CIRCLE, "Back" },
        };
        draw_footer(h, 4);
    }
}

static void render(const UiState *s, const Library *lib)
{
    gfx_begin(C_BG);
    if (s->screen == SCREEN_REMOTES)
        draw_remotes(s, lib);
    else if (s->screen == SCREEN_LEARN)
        draw_learn(s);
    else
        draw_buttons(s);
    if (s->busy)
        draw_overlay(s->busy, s->status);
    gfx_end();
}

/* Show an overlay right away, before a blocking operation. */
static void render_busy(UiState *s, const Library *lib, const char *title, const char *line)
{
    s->busy = title;
    set_status(s, C_DIM, line);
    render(s, lib);
#ifdef BEAMPSP_PREVIEW
    preview_shot("09_overlay");
#endif
}

/* ---- actions ---------------------------------------------------------- */

static void learn_capture(UiState *s, const Library *lib)
{
    render_busy(s, lib, "Capturing for 3 seconds...", "Press a button on the remote now.");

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
        set_status(s, C_ERROR, "Hardware timer check failed, use driver mode");
    else if (ret < 0)
        set_status(s, C_ERROR, "Capture failed, see log.txt");
    else {
        snprintf(msg, sizeof(msg), "Saved capture_%02d.bin%s", s->learn_number,
                 saved < 0 ? " FAILED" : "");
        set_status(s, s->capture.count ? C_OK : C_DIM, msg);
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
        set_status(s, C_DIM, "Not saved.");
        return;
    }
    int ret = learned_append(path, &s->capture.decoded, &s->capture.timing,
                             s->capture.carrier_hz, typed, name, sizeof(name));
    log_printf("learn save to %s: %d (%s)", path, ret, ret == 0 ? name : "-");
    if (ret == 0) {
        snprintf(msg, sizeof(msg), "Saved as '%s' in remotes/" LEARNED_FILE_NAME, name);
        set_status(s, C_OK, msg);
        library_scan(lib, lib->dir);
        s->remote_sel = s->remote_top = 0;
    } else {
        set_status(s, C_ERROR, ret == -2 ? "learned.txt is full (64 buttons)"
                             : ret == -3 ? "Nothing to save" : "Could not write learned.txt");
    }
}

static void open_remote(UiState *s, const Library *lib)
{
    library_load(lib, s->remote_sel, &s->remote);
    s->screen = SCREEN_BUTTONS;
    s->button_sel = s->button_top = 0;
    set_status(s, C_DIM, "Point the PSP's IR port at the device.");
    log_printf("open remote '%s' (%s)", s->remote.name, lib->entries[s->remote_sel].file);
}

/* Send the selected button; keeps repeating while CROSS stays held. */
static void send_selected(UiState *s, const Library *lib, volatile int *running)
{
    const RemoteButton *b = &s->remote.buttons[s->button_sel];
    char msg[96];

    snprintf(msg, sizeof(msg), "Sending '%s'...", b->name);
    set_status(s, C_ACCENT, msg);
    render(s, lib);

    IrSendInfo info;
    int ret = ir_send_start(&s->remote, b, &info);
    if (ret == IR_SEND_OK) {
        while (*running && cross_held()) {
            snprintf(msg, sizeof(msg), "Holding '%s'...  %d frames", b->name, info.frames);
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

    if (ret == IR_SEND_OK) {
        snprintf(msg, sizeof(msg), "Sent '%s'  (%d frames, %d kHz, %u ms)",
                 b->name, info.frames, info.carrier_hz / 1000, info.ms);
        set_status(s, C_OK, msg);
    } else {
        snprintf(msg, sizeof(msg), "'%s': %s", b->name, ir_send_error_text(ret));
        set_status(s, C_ERROR, msg);
        log_printf("send '%s' failed: %s (io %d)", b->name, ir_send_error_text(ret), info.io_result);
    }
}

/* ---- main loop -------------------------------------------------------- */

void ui_run(Library *lib, volatile int *running)
{
    static UiState s;
    Input in;
    memset(&s, 0, sizeof(s));
    memset(&in, 0, sizeof(in));
    set_status(&s, C_DIM, lib->count ? "Pick a remote." : "");

    while (*running) {
        unsigned int pressed = read_input(&in);

        if (s.screen == SCREEN_REMOTES) {
            if (pressed & PSP_CTRL_START)
                break;
            if (pressed & PSP_CTRL_UP)    move_selection(&s.remote_sel, &s.remote_top, lib->count, -1);
            if (pressed & PSP_CTRL_DOWN)  move_selection(&s.remote_sel, &s.remote_top, lib->count, 1);
            if (pressed & PSP_CTRL_LEFT)  move_selection(&s.remote_sel, &s.remote_top, lib->count, -LIST_ROWS);
            if (pressed & PSP_CTRL_RIGHT) move_selection(&s.remote_sel, &s.remote_top, lib->count, LIST_ROWS);
            if ((pressed & PSP_CTRL_CROSS) && lib->count > 0)
                open_remote(&s, lib);
            if (pressed & PSP_CTRL_TRIANGLE) {
                s.screen = SCREEN_LEARN;
                set_status(&s, C_DIM, "Experimental: results also go to log.txt");
                log_printf("learn screen");
            }
        } else if (s.screen == SCREEN_LEARN) {
            if (pressed & PSP_CTRL_CIRCLE) {
                s.screen = SCREEN_REMOTES;
                set_status(&s, C_DIM, "Pick a remote.");
            }
            if (pressed & PSP_CTRL_SQUARE)
                s.learn_mode = (s.learn_mode + 1) % IRRX_MODE_COUNT;
            if (pressed & PSP_CTRL_SELECT)
                s.learn_baud = (s.learn_baud + 1) % irrx_baud_count();
            if (pressed & PSP_CTRL_CROSS) {
                learn_capture(&s, lib);
                in.old = 0xFFFFFFFF; /* ignore buttons pressed during the capture */
            }
            if ((pressed & PSP_CTRL_TRIANGLE) && s.learn_number > 0 && s.capture.timing.count > 0) {
                learn_save(&s, lib, running);
                in.old = 0xFFFFFFFF;
            }
        } else {
            int n = s.remote.button_count;
            if (pressed & PSP_CTRL_CIRCLE) {
                s.screen = SCREEN_REMOTES;
                set_status(&s, C_DIM, "Pick a remote.");
            }
            if (pressed & PSP_CTRL_UP)    move_selection(&s.button_sel, &s.button_top, n, -1);
            if (pressed & PSP_CTRL_DOWN)  move_selection(&s.button_sel, &s.button_top, n, 1);
            if (pressed & PSP_CTRL_LEFT)  move_selection(&s.button_sel, &s.button_top, n, -LIST_ROWS);
            if (pressed & PSP_CTRL_RIGHT) move_selection(&s.button_sel, &s.button_top, n, LIST_ROWS);
            if ((pressed & PSP_CTRL_CROSS) && n > 0)
                send_selected(&s, lib, running);
            if (pressed & PSP_CTRL_SELECT) {
                int next = (irda_pulse() + 1) % irda_pulse_count();
                char msg[64];
                if (irda_set_pulse(next) == 0) {
                    snprintf(msg, sizeof(msg), "IR pulse set to %s", irda_pulse_name(next));
                    set_status(&s, C_OK, msg);
                } else {
                    set_status(&s, C_ERROR, "Could not change the IR pulse");
                }
                log_printf("pulse -> %s", irda_pulse_name(next));
            }
        }

        render(&s, lib);
#ifdef BEAMPSP_PREVIEW
        preview_after_frame(running);
#endif
    }
}
