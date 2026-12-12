/*
 * BeamPSP — universal IR remote for the PSP-1000.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <stdio.h>
#include <string.h>

#include "ir/irda.h"
#include "storage/library.h"
#include "ui/ui.h"
#include "util/log.h"
#include "version.h"

PSP_MODULE_INFO("BeamPSP", PSP_MODULE_USER, BEAMPSP_VERSION_MAJOR, BEAMPSP_VERSION_MINOR);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

#define DEFAULT_APP_DIR "ms0:/PSP/GAME/BeamPSP"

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

int main(int argc, char **argv)
{
    static Library lib;
    char dir[LIBRARY_PATH_MAX];
    char remotes_dir[LIBRARY_PATH_MAX + 16];

    setup_callbacks();
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    log_reset();
    log_printf("BeamPSP " BEAMPSP_VERSION " started, firmware 0x%08X",
               (unsigned int)sceKernelDevkitVersion());

    pspDebugScreenPrintf("BeamPSP " BEAMPSP_VERSION "\n\nLoading remotes...\n");
    app_dir(argc, argv, dir, sizeof(dir));
    snprintf(remotes_dir, sizeof(remotes_dir), "%s/remotes", dir);
    library_scan(&lib, remotes_dir);

    irda_open();
    ui_run(&lib, &running);

    irda_close();
    sceKernelExitGame();
    return 0;
}
