/*
 * BeamPSP — universal IR remote for the PSP-1000.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>

#include "gfx/gfx.h"
#include "ir/irda.h"
#include "storage/library.h"
#include "ui/theme.h"
#include "ui/ui.h"
#include "util/log.h"
#include "version.h"

PSP_MODULE_INFO("BeamPSP", PSP_MODULE_USER, BEAMPSP_VERSION_MAJOR, BEAMPSP_VERSION_MINOR);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define DEFAULT_APP_DIR "ms0:/PSP/GAME/BeamPSP"

static volatile int running = 1;
static volatile int cleaned_up = 0;  /* main finished closing the IR port */

/*
 * HOME -> Exit: let the main thread leave its loop and close the IR port,
 * then exit (with a timeout in case it is stuck).
 */
static int exit_callback(int arg1, int arg2, void *common)
{
    (void)arg1; (void)arg2; (void)common;
    running = 0;
    for (int i = 0; i < 100 && !cleaned_up; i++)
        sceKernelDelayThread(20000);
    sceKernelExitGame();
    return 0;
}

/* Sleep / resume: the UART loses its setup while the PSP sleeps. */
static int power_callback(int unknown, int info, void *common)
{
    (void)unknown; (void)common;
    if (info & PSP_POWER_CB_RESUME_COMPLETE)
        ui_notify_resume();
    return 0;
}

static int callback_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int cbid = sceKernelCreateCallback("Exit Callback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    int pwid = sceKernelCreateCallback("Power Callback", power_callback, NULL);
    scePowerRegisterCallback(-1, pwid);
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

/* Folder the EBOOT was started from (argv[0] minus the file name). */
static void app_dir(int argc, char **argv, char *out, int size)
{
    snprintf(out, size, "%s", DEFAULT_APP_DIR);
    if (argc < 1 || argv[0] == NULL || strncmp(argv[0], "ms0:", 4) != 0)
        return;
    const char *slash = strrchr(argv[0], '/');
    if (slash == NULL || slash - argv[0] >= size)
        return;
    memcpy(out, argv[0], slash - argv[0]);
    out[slash - argv[0]] = '\0';
}

/* Shown when the firmware fonts cannot be loaded; waits for START. */
static void font_error(void)
{
    pspDebugScreenInit();
    pspDebugScreenPrintf("BeamPSP " BEAMPSP_VERSION "\n\n");
    pspDebugScreenPrintf("Could not load the system font (flash0:/font/ltn0.pgf).\n");
    pspDebugScreenPrintf("Check your firmware / CFW installation.\n\nPress START to exit.\n");
    SceCtrlData pad;
    do {
        sceCtrlReadBufferPositive(&pad, 1);
    } while (running && !(pad.Buttons & PSP_CTRL_START));
}

static void splash(const char *text)
{
    gfx_begin(C_BG_BOTTOM);
    gfx_gradient(0, 0, GFX_WIDTH, GFX_HEIGHT, C_BG_TOP, C_BG_BOTTOM);
    gfx_glow(GFX_WIDTH / 2.0f, 100, 80, gfx_alpha(C_ACCENT, 0x40));
    gfx_logo(GFX_WIDTH / 2.0f, 100, 64, C_ACCENT);
    gfx_text(FONT_BOLD, GFX_WIDTH / 2.0f, 162, 1.0f, C_TEXT, ALIGN_CENTER, "BeamPSP");
    gfx_text(FONT_REGULAR, GFX_WIDTH / 2.0f, 184, 0.55f, C_MUTED, ALIGN_CENTER, text);
    gfx_end();
}

int main(int argc, char **argv)
{
    static Library lib;
    char dir[LIBRARY_PATH_MAX];
    char remotes_dir[LIBRARY_PATH_MAX + 16];

    setup_callbacks();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    log_reset();
    log_printf("BeamPSP " BEAMPSP_VERSION " started, firmware 0x%08X",
               (unsigned int)sceKernelDevkitVersion());

    if (gfx_init() < 0) {
        log_printf("system font missing");
        font_error();
        sceKernelExitGame();
        return 0;
    }

    splash("Loading remotes...");
    app_dir(argc, argv, dir, sizeof(dir));
    snprintf(remotes_dir, sizeof(remotes_dir), "%s/remotes", dir);
    library_scan(&lib, remotes_dir);

    irda_open();
    ui_run(&lib, &running);

    irda_close();
    log_printf("exit");
    cleaned_up = 1;
    gfx_shutdown();
    sceKernelExitGame();
    return 0;
}
