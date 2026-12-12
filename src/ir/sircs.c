#include "sircs.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <psptypes.h>
#include <pspsircs.h>
#include <psputility.h>
#include <psputility_modules.h>
#include <kubridge.h>
#include <systemctrl.h>
#include <string.h>

#define NID_SCE_SIRCS_SEND        0x71EEF62D
#define ERR_LIBRARY_NOT_LINKED    0x8002013A

static SircsPath g_path = SIRCS_PATH_NONE;
static u32 g_kernel_send = 0;
static int g_irda_loaded = 0;

/* Module/library names the SIRCS export might live under on 6.6x firmware. */
static const char *const k_mod_names[] = {
    "sceSIRCS_IrDA_Driver", "sceIrDA_Driver", "sceIrda_Driver",
    "sceSIRCS_Driver", "sceSircs_Driver", "sceSircs", "sceIrDA",
};
static const char *const k_lib_names[] = {
    "sceSircs", "sceSircs_driver", "sceSircs_Driver",
};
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

static void log_module_list(void)
{
    SceUID ids[128];
    int count = 0;
    int ret = sceKernelGetModuleIdList(ids, sizeof(ids), &count);
    log_printf("sceKernelGetModuleIdList: 0x%08X, count %d", ret, count);
    if (ret < 0)
        return;

    for (int i = 0; i < count && i < COUNT(ids); i++) {
        SceKernelModuleInfo info;
        memset(&info, 0, sizeof(info));
        info.size = sizeof(info);
        int q = sceKernelQueryModuleInfo(ids[i], &info);
        if (q >= 0)
            log_printf("  mod 0x%08X: %s", ids[i], info.name);
        else
            log_printf("  mod 0x%08X: query error 0x%08X", ids[i], q);
    }
}

static void resolve_kernel_send(void)
{
    /* Large buffer: firmware SceModule is bigger than the SDK's struct. */
    static u32 modbuf[256];

    for (int m = 0; m < COUNT(k_mod_names); m++) {
        int found = kuKernelFindModuleByName((char *)k_mod_names[m], (SceModule *)modbuf);
        log_printf("kuKernelFindModuleByName(%s): 0x%08X", k_mod_names[m], found);

        for (int l = 0; l < COUNT(k_lib_names); l++) {
            u32 addr = sctrlHENFindFunction(k_mod_names[m], k_lib_names[l], NID_SCE_SIRCS_SEND);
            if (addr != 0) {
                log_printf("  FOUND %s/%s -> 0x%08X", k_mod_names[m], k_lib_names[l], (unsigned int)addr);
                if (g_kernel_send == 0)
                    g_kernel_send = addr;
            }
        }
    }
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

    log_module_list();

    /* Probe the user import with an invalid frame size: nothing gets sent. */
    ret = send_frame(0, 0, 0, 1, SIRCS_PATH_USER);
    log_printf("user sceSircsSend probe: 0x%08X", ret);
    if ((u32)ret != ERR_LIBRARY_NOT_LINKED) {
        g_path = SIRCS_PATH_USER;
    } else {
        resolve_kernel_send();
        if (g_kernel_send != 0) {
            ret = send_frame(0, 0, 0, 1, SIRCS_PATH_KERNEL);
            log_printf("kernel sceSircsSend probe: 0x%08X", ret);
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
