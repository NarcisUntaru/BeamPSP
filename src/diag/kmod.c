#include "kmod.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <psploadcore.h>
#include <pspiofilemgr_kernel.h>
#include <kubridge.h>
#include <systemctrl.h>
#include <ctype.h>
#include <string.h>

/* Module used as the starting point of the kernel module list. */
#define FIRST_MODULE_NAME "sceSystemMemoryManager"
#define MAX_MODULES       256
#define MAX_EXPORTS       512

void kmod_log_dir(const char *path)
{
    SceUID dir = sceIoDopen(path);
    log_printf("dir %s: 0x%08X", path, dir);
    if (dir < 0)
        return;

    SceIoDirent ent;
    memset(&ent, 0, sizeof(ent));
    while (sceIoDread(dir, &ent) > 0) {
        log_printf("  %s (%d bytes)", ent.d_name, (int)ent.d_stat.st_size);
        memset(&ent, 0, sizeof(ent));
    }
    sceIoDclose(dir);
}

static int contains_nocase(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == n)
            return 1;
    }
    return 0;
}

static void read_kernel_string(u32 addr, char *out, int size)
{
    out[0] = '\0';
    if (addr == 0)
        return;
    kuKernelMemcpy(out, (const void *)addr, size - 1);
    out[size - 1] = '\0';
}

/* Scan one module's export tables. Returns the address of `nid`, or 0. */
static u32 scan_exports(const SceModule *mod, u32 nid, int verbose)
{
    static u32 words[MAX_EXPORTS * 2];
    u32 found = 0;
    u32 ent = (u32)mod->ent_top;
    u32 end = ent + mod->ent_size;

    while (ent < end) {
        SceLibraryEntryTable lib;
        kuKernelMemcpy(&lib, (const void *)ent, sizeof(lib));
        if (lib.len == 0)
            break;

        char libname[64];
        read_kernel_string((u32)lib.libname, libname, sizeof(libname));
        int total = lib.stubcount + lib.vstubcount;

        if (verbose)
            log_printf("    lib '%s' attr 0x%04X funcs %d vars %d",
                       libname[0] ? libname : "(syslib)", lib.attribute,
                       lib.stubcount, lib.vstubcount);

        if (total > 0 && total <= MAX_EXPORTS && lib.entrytable != NULL) {
            /* Entry table: all NIDs first, then the matching addresses. */
            kuKernelMemcpy(words, lib.entrytable, total * 2 * sizeof(u32));
            for (int i = 0; i < total; i++) {
                if (verbose && i < lib.stubcount)
                    log_printf("      nid 0x%08X -> 0x%08X",
                               (unsigned int)words[i], (unsigned int)words[total + i]);
                if (words[i] == nid && found == 0) {
                    found = words[total + i];
                    log_printf("    MATCH nid 0x%08X in %s/%s -> 0x%08X",
                               (unsigned int)nid, mod->modname, libname, (unsigned int)found);
                }
            }
        }
        ent += lib.len * 4;
    }
    return found;
}

u32 kmod_find_export(u32 nid, const char *const *verbose_match, int verbose_count)
{
    /* Real firmware struct is larger than the SDK one: keep a roomy buffer. */
    static u32 modbuf[128];
    SceModule *mod = (SceModule *)modbuf;
    u32 found = 0;

    if (kuKernelFindModuleByName((char *)FIRST_MODULE_NAME, mod) < 0) {
        log_printf("kmod: cannot find %s", FIRST_MODULE_NAME);
        return 0;
    }

    log_printf("kmod: scanning kernel modules for nid 0x%08X", (unsigned int)nid);
    for (int n = 0; n < MAX_MODULES; n++) {
        int verbose = 0;
        for (int v = 0; v < verbose_count; v++)
            if (contains_nocase(mod->modname, verbose_match[v]))
                verbose = 1;

        log_printf("  [%d] %s ents %u", n, mod->modname, (unsigned int)mod->ent_size);
        u32 addr = scan_exports(mod, nid, verbose);
        if (addr != 0 && found == 0)
            found = addr;

        if (mod->next == NULL)
            break;
        kuKernelMemcpy(modbuf, mod->next, 256);
    }
    return found;
}

int kmod_dump_module(const char *modname, const char *out_path)
{
    static u32 modbuf[128];
    static u8 chunk[4096];
    SceModule *mod = (SceModule *)modbuf;

    int ret = kuKernelFindModuleByName((char *)modname, mod);
    if (ret < 0) {
        log_printf("dump %s: not found 0x%08X", modname, ret);
        return ret;
    }

    u32 size = mod->text_size + mod->data_size;
    log_printf("dump %s: text 0x%08X size 0x%X data 0x%X bss 0x%X -> %s",
               modname, (unsigned int)mod->text_addr, (unsigned int)mod->text_size,
               (unsigned int)mod->data_size, (unsigned int)mod->bss_size, out_path);

    SceUID fd = sceIoOpen(out_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) {
        log_printf("dump: open failed 0x%08X", fd);
        return fd;
    }

    u32 done = 0;
    while (done < size) {
        u32 n = size - done > sizeof(chunk) ? sizeof(chunk) : size - done;
        kuKernelMemcpy(chunk, (const void *)(mod->text_addr + done), n);
        sceIoWrite(fd, chunk, n);
        done += n;
    }
    sceIoClose(fd);
    log_printf("dump: wrote %u bytes", (unsigned int)done);
    return (int)done;
}

void kmod_log_driver(const char *drvname)
{
    PspIoDrv *drv_k = sctrlHENFindDriver(drvname);
    log_printf("driver %s: 0x%08X", drvname, (unsigned int)drv_k);
    if (drv_k == NULL)
        return;

    PspIoDrv drv;
    kuKernelMemcpy(&drv, drv_k, sizeof(drv));
    char name[32], desc[64];
    read_kernel_string((u32)drv.name, name, sizeof(name));
    read_kernel_string((u32)drv.name2, desc, sizeof(desc));
    log_printf("  name '%s' type 0x%X size 0x%X desc '%s' funcs 0x%08X",
               name, (unsigned int)drv.dev_type, (unsigned int)drv.size, desc,
               (unsigned int)drv.funcs);

    static const char *const fn[] = {
        "IoInit", "IoExit", "IoOpen", "IoClose", "IoRead", "IoWrite", "IoLseek",
        "IoIoctl", "IoRemove", "IoMkdir", "IoRmdir", "IoDopen", "IoDclose",
        "IoDread", "IoGetstat", "IoChstat", "IoRename", "IoChdir", "IoMount",
        "IoUmount", "IoDevctl", "IoUnk21",
    };
    u32 funcs[22];
    kuKernelMemcpy(funcs, drv.funcs, sizeof(funcs));
    for (int i = 0; i < 22; i++)
        log_printf("  %-9s 0x%08X", fn[i], (unsigned int)funcs[i]);
}
