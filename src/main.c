/*
 * BeamPSP — universal IR remote for the PSP-1000.
 * Step 5: Samsung32 over IrDA with a software 38 kHz carrier.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <string.h>

#include "ir/irda.h"
#include "ir/modulator.h"
#include "ir/encoders/samsung.h"
#include "util/log.h"

PSP_MODULE_INFO("BeamPSP", PSP_MODULE_USER, 0, 7);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define printf pspDebugScreenPrintf
#define VERSION "v0.7"
#define TX_BUF_SIZE 16384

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

/* Common Samsung TV commands (address 0x07). */
typedef struct {
    const char *name;
    unsigned char command;
} SamsungKey;

static const SamsungKey keys[] = {
    { "Power",  0x02 },
    { "Vol +",  0x07 },
    { "Vol -",  0x0B },
    { "Mute",   0x0F },
    { "Ch +",   0x12 },
    { "Ch -",   0x10 },
    { "Source", 0x01 },
    { "Menu",   0x1A },
};
#define KEY_COUNT ((int)(sizeof(keys) / sizeof(keys[0])))

enum { FIELD_CARRIER, FIELD_ADDRESS, FIELD_COMMAND, FIELD_REPEAT, FIELD_COUNT };

typedef struct {
    int field;
    int key;
    int carrier_khz;
    int address;
    int command;
    int repeat;
    int baud_khz_set;  /* carrier the UART is currently tuned for, 0 = none */
    int sends;
    int last_result;
    int last_bytes;
    unsigned int last_ms;
} AppState;

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void select_key(AppState *s, int index)
{
    s->key = (index + KEY_COUNT) % KEY_COUNT;
    s->command = keys[s->key].command;
}

static void change_field(AppState *s, int dir, int big)
{
    switch (s->field) {
    case FIELD_CARRIER: s->carrier_khz = clamp(s->carrier_khz + dir, 30, 60); break;
    case FIELD_ADDRESS: s->address = (s->address + dir * (big ? 0x10 : 1)) & 0xFF; break;
    case FIELD_COMMAND: s->command = (s->command + dir * (big ? 0x10 : 1)) & 0xFF; break;
    case FIELD_REPEAT:  s->repeat = clamp(s->repeat + dir, 1, 10); break;
    }
}

static void send_samsung(AppState *s)
{
    static unsigned char buf[TX_BUF_SIZE];
    IrTiming t;
    int carrier = s->carrier_khz * 1000;

    if (s->baud_khz_set != s->carrier_khz) {
        int ret = irda_set_custom_baud(modulator_baud_for_carrier(carrier));
        s->baud_khz_set = ret >= 0 ? s->carrier_khz : 0;
    }

    samsung_encode(&t, (unsigned char)s->address, (unsigned char)s->command);
    int frame_us = 0;
    for (int i = 0; i < t.count; i++)
        frame_us += t.us[i];

    /* One frame plus silence up to the 108 ms period, repeated. */
    int frame_len = modulator_encode(&t, carrier, SAMSUNG_FRAME_PERIOD_US - frame_us,
                                     buf, TX_BUF_SIZE);
    int total = frame_len;
    for (int r = 1; r < s->repeat && total + frame_len <= TX_BUF_SIZE; r++) {
        memcpy(buf + total, buf, frame_len);
        total += frame_len;
    }

    unsigned int t0 = sceKernelGetSystemTimeLow();
    s->last_result = irda_write_all(buf, total);
    irda_wait_tx_done();
    s->last_ms = (sceKernelGetSystemTimeLow() - t0) / 1000;
    s->last_bytes = total;
    s->sends++;

    log_printf("samsung addr 0x%02X cmd 0x%02X carrier %d kHz x%d: %d bytes -> %d in %u ms",
               s->address, s->command, s->carrier_khz, s->repeat, total,
               s->last_result, s->last_ms);
}

static void draw(const AppState *s, int fd)
{
    pspDebugScreenClear();
    printf("BeamPSP " VERSION " - Samsung IR test\n");
    printf("----------------------------------\n\n");
    printf("irda0: %s\n\n", fd >= 0 ? "open" : "FAILED");

    printf("Key [%d/%d]: %s\n\n", s->key + 1, KEY_COUNT, keys[s->key].name);
    printf(" %c Carrier  %d kHz\n", s->field == FIELD_CARRIER ? '>' : ' ', s->carrier_khz);
    printf(" %c Address  0x%02X\n", s->field == FIELD_ADDRESS ? '>' : ' ', s->address);
    printf(" %c Command  0x%02X\n", s->field == FIELD_COMMAND ? '>' : ' ', s->command);
    printf(" %c Repeat   %d frames\n\n", s->field == FIELD_REPEAT ? '>' : ' ', s->repeat);

    printf("Last send: ");
    if (s->sends == 0)
        printf("-\n");
    else
        printf("#%d, %d bytes, result %d, %u ms%s\n", s->sends, s->last_bytes,
               s->last_result, s->last_ms, s->last_result < 0 ? " (ERROR)" : "");

    printf("\nPoint the PSP's IR port at the TV (1-2 m) and press CROSS.\n\n");
    printf("Controls:\n");
    printf("  CROSS        send\n");
    printf("  L / R        previous / next key\n");
    printf("  UP / DOWN    select field\n");
    printf("  LEFT / RIGHT change value (hold SQUARE for bigger steps)\n");
    printf("  START        exit\n");
}

int main(void)
{
    setup_callbacks();
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    log_reset();
    log_printf("BeamPSP " VERSION " started, firmware 0x%08X",
               (unsigned int)sceKernelDevkitVersion());

    int fd = irda_open();

    AppState s;
    memset(&s, 0, sizeof(s));
    s.carrier_khz = 38;
    s.address = 0x07;
    s.repeat = 3;
    select_key(&s, 0);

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
        if (pressed & PSP_CTRL_LTRIGGER) { select_key(&s, s.key - 1); dirty = 1; }
        if (pressed & PSP_CTRL_RTRIGGER) { select_key(&s, s.key + 1); dirty = 1; }
        if (pressed & PSP_CTRL_UP)    { s.field = (s.field + FIELD_COUNT - 1) % FIELD_COUNT; dirty = 1; }
        if (pressed & PSP_CTRL_DOWN)  { s.field = (s.field + 1) % FIELD_COUNT; dirty = 1; }
        if (pressed & PSP_CTRL_LEFT)  { change_field(&s, -1, big); dirty = 1; }
        if (pressed & PSP_CTRL_RIGHT) { change_field(&s, 1, big); dirty = 1; }

        if ((pressed & PSP_CTRL_CROSS) && fd >= 0) {
            pspDebugScreenSetXY(0, 0);
            printf("Sending...                      ");
            send_samsung(&s);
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
