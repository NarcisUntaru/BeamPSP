/*
 * BeamPSP — universal IR remote for the PSP-1000.
 * Step 1: user-mode hello world.
 */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>

PSP_MODULE_INFO("BeamPSP", PSP_MODULE_USER, 0, 1);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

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

int main(void)
{
    setup_callbacks();
    pspDebugScreenInit();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);

    SceCtrlData pad;
    unsigned int frames = 0;

    while (running) {
        sceCtrlReadBufferPositive(&pad, 1);

        pspDebugScreenSetXY(0, 0);
        pspDebugScreenPrintf("BeamPSP v0.1 - hello world\n\n");
        pspDebugScreenPrintf("Toolchain pspdev OK, ruleaza in mod user.\n");
        pspDebugScreenPrintf("Frame: %u\n\n", frames++);
        pspDebugScreenPrintf("Butoane: 0x%08X\n\n", pad.Buttons);
        pspDebugScreenPrintf("Apasa START pentru iesire.\n");

        if (pad.Buttons & PSP_CTRL_START)
            break;

        sceDisplayWaitVblankStart();
    }

    sceKernelExitGame();
    return 0;
}
