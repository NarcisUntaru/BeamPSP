#include "irda.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <psputility.h>
#include <psputility_modules.h>

static SceUID g_fd = -1;
static int g_module_loaded = 0;

int irda_open(void)
{
    if (g_fd >= 0)
        return g_fd;

    int ret = sceUtilityLoadModule(PSP_MODULE_IRDA);
    log_printf("sceUtilityLoadModule(IRDA): 0x%08X", ret);
    if (ret >= 0)
        g_module_loaded = 1;

    g_fd = sceIoOpen("irda0:", PSP_O_RDWR, 0);
    log_printf("sceIoOpen(irda0:): 0x%08X", g_fd);
    return g_fd;
}

void irda_close(void)
{
    if (g_fd >= 0)
        sceIoClose(g_fd);
    g_fd = -1;
    if (g_module_loaded)
        sceUtilityUnloadModule(PSP_MODULE_IRDA);
    g_module_loaded = 0;
}

int irda_is_open(void)
{
    return g_fd >= 0;
}

int irda_write(const void *data, int len)
{
    if (g_fd < 0)
        return g_fd;
    return sceIoWrite(g_fd, data, len);
}

int irda_read(void *data, int len)
{
    if (g_fd < 0)
        return g_fd;
    return sceIoRead(g_fd, data, len);
}
