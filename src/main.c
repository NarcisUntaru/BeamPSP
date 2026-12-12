/*
 * BeamPSP — universal IR remote for the PSP-1000.
 * Step 4: raw IrDA (irda0:) test screen + driver diagnostics.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <string.h>

#include "ir/irda.h"
#include "diag/kmod.h"
#include "util/log.h"

PSP_MODULE_INFO("BeamPSP", PSP_MODULE_USER, 0, 6);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define printf pspDebugScreenPrintf
#define VERSION "v0.6"
#define DUMP_PATH "ms0:/PSP/GAME/BeamPSP/irda_dump.bin"
#define MAX_LEN 8192

static volatile int running = 1;

/* Called when the user picks "Exit" from the HOME menu. */
static int exit_callback(int arg1, int arg2, void *common)
{
    (void)arg1; (void)arg2; (void)common;
    running = 0;
    sceKernelExitGame();
    return 0;
}

static int callback_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void)
{
    int thid = sceKernelCreateThread("update_thread", callback_thread,
                                     0x11, 0xFA0, 0, NULL);
    if (thid >= 0)
        sceKernelStartThread(thid, 0, NULL);
}

enum { FIELD_PATTERN, FIELD_LENGTH, FIELD_COUNT };

typedef struct {
    int field;
    int pattern;     /* byte value repeated in the buffer */
    int length;      /* bytes per send */
    int sends;
    int last_result;
    unsigned int last_us;
} AppState;

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void change_field(AppState *s, int dir, int big)
{
    if (s->field == FIELD_PATTERN)
        s->pattern = (s->pattern + dir * (big ? 0x10 : 1)) & 0xFF;
    else
        s->length = clamp(s->length + dir * (big ? 1024 : 128), 128, MAX_LEN);
}

static void draw(const AppState *s, int fd)
{
    pspDebugScreenClear();
    printf("BeamPSP " VERSION " - IrDA raw test\n");
    printf("--------------------------------\n\n");
    printf("irda0: fd 0x%08X %s\n", (unsigned int)fd, fd >= 0 ? "(open)" : "(FAILED)");
    printf("Log: %s\n\n", LOG_PATH);

    printf(" %c Pattern  0x%02X\n", s->field == FIELD_PATTERN ? '>' : ' ', s->pattern);
    printf(" %c Length   %d bytes\n\n", s->field == FIELD_LENGTH ? '>' : ' ', s->length);

    printf("Last send: ");
    if (s->sends == 0) {
        printf("-\n");
    } else {
        printf("#%d, result %d (0x%08X)\n", s->sends, s->last_result,
               (unsigned int)s->last_result);
        printf("           took %u us", s->last_us);
        if (s->last_result > 0 && s->last_us > 0)
            printf(" (~%u baud)", (unsigned int)((u64)s->last_result * 10 * 1000000 / s->last_us));
        printf("\n");
    }

    printf("\nPoint the IR port at a phone camera and press CROSS.\n");
    printf("Pattern 0x00 gives the most light pulses.\n\n");
    printf("Controls:\n");
    printf("  CROSS        send\n");
    printf("  UP / DOWN    select field\n");
    printf("  LEFT / RIGHT change value (hold SQUARE for bigger steps)\n");
    printf("  START        exit\n");
}

int main(void)
{
    static unsigned char buf[MAX_LEN];

    setup_callbacks();
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    log_reset();
    log_printf("BeamPSP " VERSION " started, firmware 0x%08X",
               (unsigned int)sceKernelDevkitVersion());

    pspDebugScreenPrintf("Starting, dumping IrDA driver...\n");
    int fd = irda_open();
    kmod_log_driver("irda");
    kmod_dump_module("sceIrDA_Driver", DUMP_PATH);

    AppState s;
    memset(&s, 0, sizeof(s));
    s.pattern = 0x00;
    s.length = 2048;

    SceCtrlData pad;
    unsigned int old_buttons = 0;
    int dirty = 1;

    while (running) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~old_buttons;
        old_buttons = pad.Buttons;
        int big = (pad.Buttons & PSP_CTRL_SQUARE) != 0;

        if (pressed & PSP_CTRL_START)
            break;
        if (pressed & PSP_CTRL_UP)    { s.field = (s.field + FIELD_COUNT - 1) % FIELD_COUNT; dirty = 1; }
        if (pressed & PSP_CTRL_DOWN)  { s.field = (s.field + 1) % FIELD_COUNT; dirty = 1; }
        if (pressed & PSP_CTRL_LEFT)  { change_field(&s, -1, big); dirty = 1; }
        if (pressed & PSP_CTRL_RIGHT) { change_field(&s, 1, big); dirty = 1; }

        if (pressed & PSP_CTRL_CROSS) {
            memset(buf, s.pattern, s.length);
            unsigned int t0 = sceKernelGetSystemTimeLow();
            s.last_result = irda_write(buf, s.length);
            s.last_us = sceKernelGetSystemTimeLow() - t0;
            s.sends++;
            log_printf("write pattern 0x%02X len %d -> %d (0x%08X) in %u us",
                       s.pattern, s.length, s.last_result,
                       (unsigned int)s.last_result, s.last_us);
            dirty = 1;
        }

        if (dirty) {
            draw(&s, fd);
            dirty = 0;
        }
        sceDisplayWaitVblankStart();
    }

    irda_close();
    sceKernelExitGame();
    return 0;
}
