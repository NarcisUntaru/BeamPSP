#include "sircs.h"
#include "../util/log.h"
#include "../diag/kmod.h"

#include <pspkernel.h>
#include <psptypes.h>
#include <pspsircs.h>
#include <psputility.h>
#include <psputility_modules.h>
#include <kubridge.h>
#include <systemctrl.h>
#include <stdio.h>
#include <string.h>

#define NID_SCE_SIRCS_SEND        0x71EEF62D
#define ERR_LIBRARY_NOT_LINKED    0x8002013A

static SircsPath g_path = SIRCS_PATH_NONE;
static u32 g_kernel_send = 0;
static int g_irda_loaded = 0;

/* Modules whose full export tables get logged (IR related). */
static const char *const k_verbose_mods[] = { "irda", "sircs" };
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

const char *sircs_path_name(SircsPath p)
{
    switch (p) {
    case SIRCS_PATH_USER:   return "user import";
    case SIRCS_PATH_KERNEL: return "kernel (kubridge)";
    default:                return "none";
    }
}

SircsPath sircs_path(void)
{
    return g_path;
}

int sircs_max_device(int bits)
{
    switch (bits) {
    case SIRCS_12_BIT: return 0x1F;
    case SIRCS_15_BIT: return 0xFF;
    default:           return 0x1FFF;
    }
}

/* Load and start every flash0:/kd module whose name contains "sirc". */
static void load_sircs_modules(void)
{
    SceUID dir = sceIoDopen("flash0:/kd");
    if (dir < 0)
        return;

    SceIoDirent ent;
    memset(&ent, 0, sizeof(ent));
    while (sceIoDread(dir, &ent) > 0) {
        if (strstr(ent.d_name, "sirc") || strstr(ent.d_name, "SIRC")) {
            char path[300];
            snprintf(path, sizeof(path), "flash0:/kd/%s", ent.d_name);
            SceUID uid = kuKernelLoadModule(path, 0, NULL);
            int status = 0;
            int start = uid >= 0 ? sceKernelStartModule(uid, 0, NULL, &status, NULL) : -1;
            log_printf("load %s: uid 0x%08X start 0x%08X", path, uid, start);
        }
        memset(&ent, 0, sizeof(ent));
    }
    sceIoDclose(dir);
}

static void resolve_kernel_send(void)
{
    g_kernel_send = kmod_find_export(NID_SCE_SIRCS_SEND, k_verbose_mods, COUNT(k_verbose_mods));
    if (g_kernel_send != 0)
        return;

    log_printf("sceSircsSend not exported by any loaded module, trying flash0:/kd");
    load_sircs_modules();
    g_kernel_send = kmod_find_export(NID_SCE_SIRCS_SEND, k_verbose_mods, COUNT(k_verbose_mods));
}

static int send_frame(int bits, int device, int command, int repeat, SircsPath path)
{
    struct sircs_data sd;
    sd.type = (u8)bits;
    sd.cmd = (u8)(command & 0x7F);
    sd.dev = (u16)device;

    if (path == SIRCS_PATH_KERNEL) {
        KernelCallArg args;
        memset(&args, 0, sizeof(args));
        args.arg1 = (u32)&sd;
        args.arg2 = (u32)repeat;
        int ret = kuKernelCall((void *)g_kernel_send, &args);
        return ret < 0 ? ret : (int)args.ret1;
    }
    return sceSircsSend(&sd, repeat);
}

SircsPath sircs_init(void)
{
    log_printf("== sircs_init ==");
    log_printf("firmware: 0x%08X", sceKernelDevkitVersion());
    log_printf("kuKernelGetModel: %d", kuKernelGetModel());

    int ret = sceUtilityLoadModule(PSP_MODULE_IRDA);
    log_printf("sceUtilityLoadModule(IRDA): 0x%08X", ret);
    g_irda_loaded = (ret >= 0);

    kmod_log_dir("flash0:/kd");

    /* Probe the user import with an invalid frame size: nothing gets sent. */
    ret = send_frame(0, 0, 0, 1, SIRCS_PATH_USER);
    log_printf("user sceSircsSend probe: 0x%08X", ret);
    if ((u32)ret != ERR_LIBRARY_NOT_LINKED) {
        g_path = SIRCS_PATH_USER;
    } else {
        resolve_kernel_send();

        /* Loading a module can link our user import after the fact. */
        ret = send_frame(0, 0, 0, 1, SIRCS_PATH_USER);
        log_printf("user sceSircsSend probe (again): 0x%08X", ret);
        if ((u32)ret != ERR_LIBRARY_NOT_LINKED)
            g_path = SIRCS_PATH_USER;

        if (g_kernel_send != 0) {
            ret = send_frame(0, 0, 0, 1, SIRCS_PATH_KERNEL);
            log_printf("kernel sceSircsSend probe: 0x%08X", ret);
            if (g_path == SIRCS_PATH_NONE)
                g_path = SIRCS_PATH_KERNEL;
        }
    }

    log_printf("sircs path: %s", sircs_path_name(g_path));
    return g_path;
}

void sircs_shutdown(void)
{
    if (g_irda_loaded)
        sceUtilityUnloadModule(PSP_MODULE_IRDA);
    g_irda_loaded = 0;
}

int sircs_send(int bits, int device, int command, int repeat)
{
    if (bits != SIRCS_12_BIT && bits != SIRCS_15_BIT && bits != SIRCS_20_BIT)
        return -1;
    if (repeat < 1)
        repeat = 1;
    if (g_path == SIRCS_PATH_NONE)
        return (int)ERR_LIBRARY_NOT_LINKED;

    int ret = send_frame(bits, device & sircs_max_device(bits), command, repeat, g_path);
    log_printf("send bits=%d dev=%d cmd=%d rep=%d via %s -> 0x%08X",
               bits, device, command, repeat, sircs_path_name(g_path), ret);
    return ret;
}
