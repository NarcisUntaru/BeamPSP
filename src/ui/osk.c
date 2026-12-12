#include "osk.h"
#include "theme.h"
#include "../gfx/gfx.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <psputility.h>
#include <string.h>

#define TEXT_MAX   64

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

    int ret = sceUtilityOskInitStart(&params);
    if (ret < 0) {
        log_printf("osk init failed: 0x%08X", ret);
        return 0;
    }

    int done = 0;
    while (!done) {
        gfx_begin(C_BG_BOTTOM);
        gfx_gradient(0, 0, GFX_WIDTH, GFX_HEIGHT, C_BG_TOP, C_BG_BOTTOM);
        gfx_finish();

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
        gfx_present();
    }

    int len = 0;
    for (int i = 0; outtext[i] && len < size - 1; i++)
        if (outtext[i] >= 0x20 && outtext[i] < 0x7F)
            out[len++] = (char)outtext[i];
    out[len] = '\0';
    log_printf("osk result %d: '%s'", data.result, out);
    return *running && data.result != PSP_UTILITY_OSK_RESULT_CANCELLED;
}
