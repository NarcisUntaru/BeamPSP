/*
 * BeamPSP — universal IR remote for the PSP-1000.
 * Step 2: SIRCS (Sony) send test screen.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <psputility.h>
#include <psputility_modules.h>

#include "ir/sircs.h"

PSP_MODULE_INFO("BeamPSP", PSP_MODULE_USER, 0, 3);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define printf pspDebugScreenPrintf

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

/* Known SIRCS codes to start from. Sony TVs use device 1, 12-bit frames. */
typedef struct {
    const char *name;
    int bits;
    int device;
    int command;
} SircsPreset;

static const SircsPreset presets[] = {
    { "Sony TV - Power",    12, 1, 21 },
    { "Sony TV - Vol +",    12, 1, 18 },
    { "Sony TV - Vol -",    12, 1, 19 },
    { "Sony TV - Mute",     12, 1, 20 },
    { "Sony TV - Ch +",     12, 1, 16 },
    { "Sony TV - Ch -",     12, 1, 17 },
    { "Sony TV - Input",    12, 1, 37 },
    { "Sony TV - 1",        12, 1, 0  },
    { "Sony TV - 2",        12, 1, 1  },
    { "Sony TV - 3",        12, 1, 2  },
    { "PS2 DVD - Play",     20, 0x1B5A, 0x32 },
    { "PS2 DVD - Pause",    20, 0x1B5A, 0x39 },
};
#define PRESET_COUNT ((int)(sizeof(presets) / sizeof(presets[0])))

enum { FIELD_BITS, FIELD_DEVICE, FIELD_COMMAND, FIELD_REPEAT, FIELD_COUNT };

typedef struct {
    int preset;
    int field;
    int bits;
    int device;
    int command;
    int repeat;
    int sends;
    int last_result;
    int irda_load;
} AppState;

static void load_preset(AppState *s, int index)
{
    s->preset = (index + PRESET_COUNT) % PRESET_COUNT;
    s->bits = presets[s->preset].bits;
    s->device = presets[s->preset].device;
    s->command = presets[s->preset].command;
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void change_field(AppState *s, int delta)
{
    switch (s->field) {
    case FIELD_BITS: {
        static const int sizes[] = { SIRCS_12_BIT, SIRCS_15_BIT, SIRCS_20_BIT };
        int i = 0;
        while (i < 3 && sizes[i] != s->bits)
            i++;
        i = (i + (delta > 0 ? 1 : 2)) % 3;
        s->bits = sizes[i];
        s->device = clamp(s->device, 0, sircs_max_device(s->bits));
        break;
    }
    case FIELD_DEVICE:
        s->device = clamp(s->device + delta, 0, sircs_max_device(s->bits));
        break;
    case FIELD_COMMAND:
        s->command = clamp(s->command + delta, 0, 0x7F);
        break;
    case FIELD_REPEAT:
        s->repeat = clamp(s->repeat + delta, 1, 50);
        break;
    }
}

static void draw(const AppState *s)
{
    static const char *labels[FIELD_COUNT] = { "Bits", "Device", "Command", "Repeat" };
    int values[FIELD_COUNT] = { s->bits, s->device, s->command, s->repeat };

    pspDebugScreenClear();
    printf("BeamPSP v0.3 - SIRCS test\n");
    printf("-------------------------\n\n");
    printf("IrDA module: 0x%08X%s\n\n", (unsigned int)s->irda_load,
           s->irda_load >= 0 ? " (loaded)" : " (FAILED)");
    printf("Preset [%2d/%d]: %s\n\n", s->preset + 1, PRESET_COUNT, presets[s->preset].name);

    for (int i = 0; i < FIELD_COUNT; i++) {
        printf(" %c %-8s %5d   (0x%X)\n", i == s->field ? '>' : ' ',
               labels[i], values[i], values[i]);
    }

    printf("\nLast send: ");
    if (s->sends == 0)
        printf("-\n");
    else
        printf("#%d, result 0x%08X%s\n", s->sends, (unsigned int)s->last_result,
               s->last_result < 0 ? " (ERROR)" : " (OK)");

    printf("\nControls:\n");
    printf("  CROSS        send code\n");
    printf("  L / R        previous / next preset\n");
    printf("  UP / DOWN    select field\n");
    printf("  LEFT / RIGHT change value (hold SQUARE for x10)\n");
    printf("  START        exit\n");
}

int main(void)
{
    setup_callbacks();
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    AppState s = { 0 };
    s.repeat = 5;
    load_preset(&s, 0);

    /* sceSircs* lives in the IrDA driver, which games don't get by default. */
    s.irda_load = sceUtilityLoadModule(PSP_MODULE_IRDA);
    if ((unsigned int)s.irda_load == SCE_ERROR_MODULE_ALREADY_LOADED)
        s.irda_load = 0;

    SceCtrlData pad;
    unsigned int old_buttons = 0;
    int dirty = 1;

    while (running) {
        sceCtrlReadBufferPositive(&pad, 1);
        unsigned int pressed = pad.Buttons & ~old_buttons;
        old_buttons = pad.Buttons;
        int step = (pad.Buttons & PSP_CTRL_SQUARE) ? 10 : 1;

        if (pressed & PSP_CTRL_START)
            break;
        if (pressed & PSP_CTRL_LTRIGGER) { load_preset(&s, s.preset - 1); dirty = 1; }
        if (pressed & PSP_CTRL_RTRIGGER) { load_preset(&s, s.preset + 1); dirty = 1; }
        if (pressed & PSP_CTRL_UP)    { s.field = (s.field + FIELD_COUNT - 1) % FIELD_COUNT; dirty = 1; }
        if (pressed & PSP_CTRL_DOWN)  { s.field = (s.field + 1) % FIELD_COUNT; dirty = 1; }
        if (pressed & PSP_CTRL_LEFT)  { change_field(&s, -step); dirty = 1; }
        if (pressed & PSP_CTRL_RIGHT) { change_field(&s, step); dirty = 1; }

        if (pressed & PSP_CTRL_CROSS) {
            s.last_result = sircs_send(s.bits, s.device, s.command, s.repeat);
            s.sends++;
            dirty = 1;
        }

        if (dirty) {
            draw(&s);
            dirty = 0;
        }
        sceDisplayWaitVblankStart();
    }

    if (s.irda_load >= 0)
        sceUtilityUnloadModule(PSP_MODULE_IRDA);
    sceKernelExitGame();
    return 0;
}
