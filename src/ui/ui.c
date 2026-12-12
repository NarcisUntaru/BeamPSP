#include "ui.h"
#include "../ir/irda.h"
#include "../ir/irrx.h"
#include "../storage/learned.h"
#include "osk.h"
#include "../ir/sender.h"
#include "../util/log.h"
#include "../version.h"

#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <stdio.h>
#include <string.h>

#define printf pspDebugScreenPrintf

/* Debug screen colors (0xAABBGGRR). */
#define COLOR_TEXT     0xFFFFFFFF
#define COLOR_TITLE    0xFFFFCC00
#define COLOR_DIM      0xFF909090
#define COLOR_SELECTED 0xFF00FFFF
#define COLOR_OK       0xFF00FF00
#define COLOR_ERROR    0xFF4040FF

#define LIST_ROWS      20  /* visible list lines */
#define REPEAT_DELAY   18  /* frames before a held D-pad repeats */
#define REPEAT_RATE    4   /* frames between repeats */

typedef enum { SCREEN_REMOTES, SCREEN_BUTTONS, SCREEN_LEARN } Screen;

#define LEARN_DIR         "ms0:/PSP/GAME/BeamPSP"
#define LEARN_DURATION_US 3000000

typedef struct {
    Screen screen;
    int remote_sel, remote_top;
    int button_sel, button_top;
    Remote remote;            /* currently opened remote */
    char status[96];
    unsigned int status_color;
    int learn_mode;           /* IrRxMode */
    int learn_baud;           /* index into irrx bauds */
    int learn_number;         /* captures taken this session */
    IrRxCapture capture;      /* last capture */
} UiState;

typedef struct {
    unsigned int old;
    int held_frames;
} Input;

/* Pressed this frame, plus auto-repeat for UP/DOWN while held. */
static unsigned int read_input(Input *in)
{
    SceCtrlData pad;
    sceCtrlReadBufferPositive(&pad, 1);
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

static void draw_header(const char *subtitle)
{
    pspDebugScreenClear();
    pspDebugScreenSetTextColor(COLOR_TITLE);
    printf("BeamPSP " BEAMPSP_VERSION "  -  %s\n", subtitle);
    printf("----------------------------------------------------------\n");
    pspDebugScreenSetTextColor(COLOR_TEXT);
}

static void draw_footer(const UiState *s, const char *controls)
{
    pspDebugScreenSetXY(0, 30);
    pspDebugScreenSetTextColor(s->status_color);
    printf("%s\n", s->status);
    pspDebugScreenSetXY(0, 32);
    pspDebugScreenSetTextColor(COLOR_DIM);
    printf("%s", controls);
    pspDebugScreenSetTextColor(COLOR_TEXT);
}

static void draw_remotes(const UiState *s, const Library *lib)
{
    draw_header("Remotes");

    if (lib->count == 0) {
        pspDebugScreenSetTextColor(COLOR_ERROR);
        printf("\nNo remotes found.\n\n");
        pspDebugScreenSetTextColor(COLOR_TEXT);
        printf("Put remote files (*.txt) in:\n  %s\n", lib->dir);
        draw_footer(s, "TRIANGLE learn (test)   START exit");
        return;
    }

    for (int i = s->remote_top; i < lib->count && i < s->remote_top + LIST_ROWS; i++) {
        const LibraryEntry *e = &lib->entries[i];
        int sel = i == s->remote_sel;
        pspDebugScreenSetTextColor(sel ? COLOR_SELECTED : COLOR_TEXT);
        printf("%c %-31s %3d buttons", sel ? '>' : ' ', e->name, e->buttons);
        if (e->errors) {
            pspDebugScreenSetTextColor(COLOR_ERROR);
            printf("  [!]");
        }
        printf("\n");
    }

    const LibraryEntry *e = &lib->entries[s->remote_sel];
    pspDebugScreenSetXY(0, 3 + LIST_ROWS + 1);
    pspDebugScreenSetTextColor(COLOR_DIM);
    printf("File: %s\n", e->file);
    if (e->errors) {
        pspDebugScreenSetTextColor(COLOR_ERROR);
        printf("Line %d: %.48s\n", e->first_error.line, e->first_error.message);
        if (e->errors > 1)
            printf("(+%d more, see log.txt)\n", e->errors - 1);
    }
    draw_footer(s, "CROSS open   UP/DOWN select   TRIANGLE learn (test)   START exit");
}

static void draw_buttons(const UiState *s)
{
    const Remote *r = &s->remote;
    draw_header(r->name);

    for (int i = s->button_top; i < r->button_count && i < s->button_top + LIST_ROWS; i++) {
        const RemoteButton *b = &r->buttons[i];
        const IrProtocolInfo *info = ir_protocol_info(b->protocol);
        int sel = i == s->button_sel;
        int ok = info->implemented;

        pspDebugScreenSetTextColor(sel ? COLOR_SELECTED : (ok ? COLOR_TEXT : COLOR_DIM));
        printf("%c %-24s", sel ? '>' : ' ', b->name);
        pspDebugScreenSetTextColor(COLOR_DIM);
        if (b->protocol == PROTO_RAW)
            printf(" raw %d durations", b->raw_count);
        else
            printf(" %-9s 0x%02X 0x%02X", info->name, b->address, b->command);
        if (!ok)
            printf("  (not yet)");
        printf("\n");
    }

    pspDebugScreenSetXY(0, 3 + LIST_ROWS + 1);
    pspDebugScreenSetTextColor(COLOR_DIM);
    printf("%d buttons", r->button_count);
    if (r->button_count > LIST_ROWS)
        printf("  (%d-%d shown)", s->button_top + 1,
               s->button_top + LIST_ROWS < r->button_count ? s->button_top + LIST_ROWS : r->button_count);
    printf("\n");
    if (r->error_count) {
        pspDebugScreenSetTextColor(COLOR_ERROR);
        printf("%d line(s) skipped, see log.txt\n", r->error_count);
    }
    pspDebugScreenSetXY(0, 28);
    pspDebugScreenSetTextColor(COLOR_TEXT);
    printf("IR pulse: %s  (SELECT to change)", irda_pulse_name(irda_pulse()));
    draw_footer(s, "CROSS send (hold to repeat)  CIRCLE back  LEFT/RIGHT page");
}

static void draw_learn(const UiState *s)
{
    const IrRxCapture *c = &s->capture;
    draw_header("Learn (experimental)");

    printf("Mode: %-16s (SQUARE to change)\n", irrx_mode_name((IrRxMode)s->learn_mode));
    printf("Baud: %-16d (SELECT to change)\n\n", irrx_baud(s->learn_baud));
    pspDebugScreenSetTextColor(COLOR_DIM);
    printf("Press CROSS, then point a remote at the PSP's IR port\n");
    printf("(top edge) and press one of its buttons within 3 s.\n\n");

    if (s->learn_number == 0) {
        draw_footer(s, "CROSS capture   SQUARE mode   SELECT baud   CIRCLE back");
        return;
    }

    pspDebugScreenSetTextColor(COLOR_TITLE);
    printf("Capture #%d: %s, %d baud\n", s->learn_number, irrx_mode_name(c->mode), c->baud);
    pspDebugScreenSetTextColor(c->result < 0 ? COLOR_ERROR : COLOR_TEXT);
    printf("result 0x%08X  events %d  dropped %d  bursts %d\n",
           (unsigned int)c->result, c->count, c->dropped, c->bursts);
    printf("errors FE %d PE %d BE %d OE %d   polls %d\n",
           c->errors[0], c->errors[1], c->errors[2], c->errors[3], c->polls);
    printf("timer %d us / systime %d us\n", c->timer_us, c->systime_us);
    if (c->decoded.protocol != PROTO_NONE) {
        pspDebugScreenSetTextColor(COLOR_OK);
        printf("Decoded: %s  address 0x%02X  command 0x%02X\n",
               ir_protocol_info(c->decoded.protocol)->name, c->decoded.address, c->decoded.command);
    } else if (c->timing.count > 0) {
        pspDebugScreenSetTextColor(COLOR_SELECTED);
        printf("Unknown protocol: can be saved as raw (38 kHz)\n");
    } else {
        pspDebugScreenSetTextColor(COLOR_ERROR);
        printf("No signal found\n");
    }
    pspDebugScreenSetTextColor(COLOR_TEXT);
    if (c->carrier_hz > 0)
        printf("carrier ~%d.%d kHz (estimated)\n", c->carrier_hz / 1000, c->carrier_hz % 1000 / 100);
    else
        printf("carrier unknown (raw saves use 38 kHz)\n");
    printf("signal: %d durations (mark space ...)\n", c->timing.count);
    for (int i = 0; i < c->timing.count && i < 77; i++)
        printf("%6d%s", c->timing.us[i], i % 11 == 10 ? "\n" : "");
    draw_footer(s, c->timing.count > 0
                ? "CROSS capture  TRIANGLE save  SQUARE mode  SELECT baud  CIRCLE back"
                : "CROSS capture   SQUARE mode   SELECT baud   CIRCLE back");
}

static void learn_capture(UiState *s)
{
    pspDebugScreenSetXY(0, 30);
    pspDebugScreenSetTextColor(COLOR_SELECTED);
    printf("Capturing... press a remote button NOW%30s", "");

    int baud = irrx_baud(s->learn_baud);
    int ret = irrx_capture((IrRxMode)s->learn_mode, baud, LEARN_DURATION_US, &s->capture);
    s->learn_number++;

    char path[64], msg[96];
    snprintf(path, sizeof(path), LEARN_DIR "/capture_%02d.bin", s->learn_number);
    int saved = irrx_save(&s->capture, path);

    if (ret == -2)
        set_status(s, COLOR_ERROR, "Hardware timer check failed, use driver mode");
    else if (ret < 0)
        set_status(s, COLOR_ERROR, "Capture failed, see log.txt");
    else {
        snprintf(msg, sizeof(msg), "Saved capture_%02d.bin%s", s->learn_number,
                 saved < 0 ? " FAILED" : "");
        set_status(s, s->capture.count ? COLOR_OK : COLOR_DIM, msg);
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
        set_status(s, COLOR_DIM, "Not saved.");
        return;
    }
    int ret = learned_append(path, &s->capture.decoded, &s->capture.timing,
                             s->capture.carrier_hz, typed, name, sizeof(name));
    log_printf("learn save to %s: %d (%s)", path, ret, ret == 0 ? name : "-");
    if (ret == 0) {
        snprintf(msg, sizeof(msg), "Saved as '%s' in remotes/" LEARNED_FILE_NAME, name);
        set_status(s, COLOR_OK, msg);
        library_scan(lib, lib->dir);
        s->remote_sel = s->remote_top = 0;
    } else {
        set_status(s, COLOR_ERROR, ret == -2 ? "learned.txt is full (64 buttons)"
                                 : ret == -3 ? "Nothing to save" : "Could not write learned.txt");
    }
}

static void open_remote(UiState *s, const Library *lib)
{
    library_load(lib, s->remote_sel, &s->remote);
    s->screen = SCREEN_BUTTONS;
    s->button_sel = s->button_top = 0;
    set_status(s, COLOR_DIM, "Point the PSP's IR port at the device.");
    log_printf("open remote '%s' (%s)", s->remote.name, lib->entries[s->remote_sel].file);
}

static int cross_held(void)
{
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    return (pad.Buttons & PSP_CTRL_CROSS) != 0;
}

/* Send the selected button; keeps repeating while CROSS stays held. */
static void send_selected(UiState *s, volatile int *running)
{
    const RemoteButton *b = &s->remote.buttons[s->button_sel];
    char msg[96];

    pspDebugScreenSetXY(0, 30);
    pspDebugScreenSetTextColor(COLOR_SELECTED);
    printf("Sending '%s'...%30s", b->name, "");

    IrSendInfo info;
    int ret = ir_send_start(&s->remote, b, &info);
    if (ret == IR_SEND_OK) {
        while (*running && cross_held()) {
            pspDebugScreenSetXY(0, 30);
            printf("Holding '%s'... %d frames%20s", b->name, info.frames, "");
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
        set_status(s, COLOR_OK, msg);
    } else {
        snprintf(msg, sizeof(msg), "'%s': %s", b->name, ir_send_error_text(ret));
        set_status(s, COLOR_ERROR, msg);
        log_printf("send '%s' failed: %s (io %d)", b->name, ir_send_error_text(ret), info.io_result);
    }
}

void ui_run(Library *lib, volatile int *running)
{
    static UiState s;
    Input in;
    memset(&s, 0, sizeof(s));
    memset(&in, 0, sizeof(in));
    set_status(&s, COLOR_DIM, lib->count ? "Pick a remote." : "");

    int dirty = 1;
    while (*running) {
        unsigned int pressed = read_input(&in);

        if (s.screen == SCREEN_REMOTES) {
            if (pressed & PSP_CTRL_START)
                break;
            if (pressed & PSP_CTRL_UP)    { move_selection(&s.remote_sel, &s.remote_top, lib->count, -1); dirty = 1; }
            if (pressed & PSP_CTRL_DOWN)  { move_selection(&s.remote_sel, &s.remote_top, lib->count, 1); dirty = 1; }
            if ((pressed & PSP_CTRL_CROSS) && lib->count > 0) { open_remote(&s, lib); dirty = 1; }
            if (pressed & PSP_CTRL_TRIANGLE) {
                s.screen = SCREEN_LEARN;
                set_status(&s, COLOR_DIM, "Learn mode test: results go to log.txt");
                log_printf("learn screen");
                dirty = 1;
            }
        } else if (s.screen == SCREEN_LEARN) {
            if (pressed & PSP_CTRL_CIRCLE) {
                s.screen = SCREEN_REMOTES;
                set_status(&s, COLOR_DIM, "Pick a remote.");
                dirty = 1;
            }
            if (pressed & PSP_CTRL_SQUARE) { s.learn_mode = (s.learn_mode + 1) % IRRX_MODE_COUNT; dirty = 1; }
            if (pressed & PSP_CTRL_SELECT) { s.learn_baud = (s.learn_baud + 1) % irrx_baud_count(); dirty = 1; }
            if (pressed & PSP_CTRL_CROSS)  { learn_capture(&s); in.old = 0xFFFFFFFF; dirty = 1; }
            if ((pressed & PSP_CTRL_TRIANGLE) && s.learn_number > 0 && s.capture.timing.count > 0) {
                learn_save(&s, lib, running);
                dirty = 1;
            }
        } else {
            int n = s.remote.button_count;
            if (pressed & PSP_CTRL_CIRCLE) {
                s.screen = SCREEN_REMOTES;
                set_status(&s, COLOR_DIM, "Pick a remote.");
                dirty = 1;
            }
            if (pressed & PSP_CTRL_UP)    { move_selection(&s.button_sel, &s.button_top, n, -1); dirty = 1; }
            if (pressed & PSP_CTRL_DOWN)  { move_selection(&s.button_sel, &s.button_top, n, 1); dirty = 1; }
            if (pressed & PSP_CTRL_LEFT)  { move_selection(&s.button_sel, &s.button_top, n, -LIST_ROWS); dirty = 1; }
            if (pressed & PSP_CTRL_RIGHT) { move_selection(&s.button_sel, &s.button_top, n, LIST_ROWS); dirty = 1; }
            if ((pressed & PSP_CTRL_CROSS) && n > 0) { send_selected(&s, running); dirty = 1; }
            if (pressed & PSP_CTRL_SELECT) {
                int next = (irda_pulse() + 1) % irda_pulse_count();
                char msg[64];
                if (irda_set_pulse(next) == 0) {
                    snprintf(msg, sizeof(msg), "IR pulse set to %s", irda_pulse_name(next));
                    set_status(&s, COLOR_OK, msg);
                } else {
                    set_status(&s, COLOR_ERROR, "Could not change the IR pulse");
                }
                log_printf("pulse -> %s", irda_pulse_name(next));
                dirty = 1;
            }
        }

        if (dirty) {
            if (s.screen == SCREEN_REMOTES)
                draw_remotes(&s, lib);
            else if (s.screen == SCREEN_LEARN)
                draw_learn(&s);
            else
                draw_buttons(&s);
            dirty = 0;
        }
        sceDisplayWaitVblankStart();
    }
}
