#include "osk.h"
#include "../util/log.h"

#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psputility.h>
#include <string.h>

#define BUF_WIDTH  512
#define SCR_WIDTH  480
#define SCR_HEIGHT 272
#define FRAME_SIZE (BUF_WIDTH * SCR_HEIGHT * 4)
#define TEXT_MAX   64

static unsigned int __attribute__((aligned(16))) g_list[16384];

/* The keyboard is drawn by the GE: set up a minimal double-buffered GU. */
static void gu_setup(void)
{
    static int initialised = 0;
    if (!initialised) {
        sceGuInit();
        initialised = 1;
    }
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void *)FRAME_SIZE, BUF_WIDTH);
    sceGuDepthBuffer((void *)(FRAME_SIZE * 2), BUF_WIDTH);
    sceGuOffset(2048 - SCR_WIDTH / 2, 2048 - SCR_HEIGHT / 2);
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

static void to_utf16(const char *in, unsigned short *out, int size)
{
    int i = 0;
    for (; in && in[i] && i < size - 1; i++)
        out[i] = (unsigned char)in[i];
    out[i] = 0;
}

int osk_input(const char *title, const char *initial, char *out, int size,
              volatile int *running)
{
    static unsigned short desc[TEXT_MAX], intext[TEXT_MAX], outtext[TEXT_MAX];
    to_utf16(title, desc, TEXT_MAX);
    to_utf16(initial, intext, TEXT_MAX);
    memset(outtext, 0, sizeof(outtext));

    SceUtilityOskData data;
    memset(&data, 0, sizeof(data));
    data.language = PSP_UTILITY_OSK_LANGUAGE_DEFAULT;
    data.lines = 1;
    data.unk_24 = 1;
    data.inputtype = PSP_UTILITY_OSK_INPUTTYPE_ALL;
    data.desc = desc;
    data.intext = intext;
    data.outtextlength = TEXT_MAX;
    data.outtextlimit = size - 1 < TEXT_MAX - 1 ? size - 1 : TEXT_MAX - 1;
    data.outtext = outtext;

    SceUtilityOskParams params;
    memset(&params, 0, sizeof(params));
    params.base.size = sizeof(params);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &params.base.language);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &params.base.buttonSwap);
    params.base.graphicsThread = 17;
    params.base.accessThread = 19;
    params.base.fontThread = 18;
    params.base.soundThread = 16;
    params.datacount = 1;
    params.data = &data;

    gu_setup();
    int ret = sceUtilityOskInitStart(&params);
    if (ret < 0) {
        log_printf("osk init failed: 0x%08X", ret);
        pspDebugScreenInit();
        return 0;
    }

    int done = 0;
    while (!done) {
        sceGuStart(GU_DIRECT, g_list);
        sceGuClearColor(0xFF000000);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        sceGuFinish();
        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

        switch (sceUtilityOskGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE:
            sceUtilityOskUpdate(1);
            break;
        case PSP_UTILITY_DIALOG_QUIT:
            sceUtilityOskShutdownStart();
            break;
        case PSP_UTILITY_DIALOG_NONE:
            done = 1;
            break;
        default:
            break;
        }
        if (!*running && sceUtilityOskGetStatus() == PSP_UTILITY_DIALOG_VISIBLE)
            sceUtilityOskShutdownStart();
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }

    /* Back to the debug screen (it draws straight into VRAM). */
    pspDebugScreenInit();

    int len = 0;
    for (int i = 0; outtext[i] && len < size - 1; i++)
        if (outtext[i] >= 0x20 && outtext[i] < 0x7F)
            out[len++] = (char)outtext[i];
    out[len] = '\0';
    log_printf("osk result %d: '%s'", data.result, out);
    return *running && data.result != PSP_UTILITY_OSK_RESULT_CANCELLED;
}
