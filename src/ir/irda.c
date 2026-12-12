#include "irda.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <psputility.h>
#include <psputility_modules.h>
#include <kubridge.h>
#include <string.h>

/* PL011-style UART used for IrDA (see irda.h). */
#define UART_BASE    0xBE540000
#define UART_FR      0x18  /* flags: bit 3 = busy */
#define UART_IBRD    0x24  /* integer baud divisor */
#define UART_FBRD    0x28  /* fractional baud divisor (1/64) */
#define UART_LCR_H   0x2C  /* line control, rewrite to latch divisors */
#define UART_CR      0x30  /* control: bit 0 = enable */
#define UART_CLOCK   24000000

static SceUID g_fd = -1;
static int g_module_loaded = 0;
static int g_tx_capacity = 0;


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
    if (g_fd >= 0) {
        g_tx_capacity = irda_tx_free();
        log_printf("tx capacity: %d", g_tx_capacity);
    }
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

int irda_set_baud(int baud)
{
    if (g_fd < 0)
        return g_fd;
    return sceIoIoctl(g_fd, IRDA_IOCTL_SET_BAUD, &baud, sizeof(baud), NULL, 0);
}

/*
 * Runs in kernel mode via kuKernelCall: reprogram the UART divisors.
 * Touches no globals (gp may differ); old CR/LCR_H go to out[0..1].
 */
static int k_set_divisor(u32 ibrd, u32 fbrd, volatile u32 *out)
{
    volatile u32 *uart = (volatile u32 *)UART_BASE;

    while (uart[UART_FR / 4] & 0x08)
        ;
    u32 cr = uart[UART_CR / 4];
    uart[UART_CR / 4] = cr & ~1u;
    uart[UART_IBRD / 4] = ibrd;
    uart[UART_FBRD / 4] = fbrd;
    u32 lcr = uart[UART_LCR_H / 4];
    uart[UART_LCR_H / 4] = lcr;
    uart[UART_CR / 4] = cr;

    out[0] = cr;
    out[1] = lcr;
    return 0;
}

int irda_set_custom_baud(int baud)
{
    if (g_fd < 0)
        return g_fd;
    if (baud < 1200 || baud > 1500000)
        return -1;

    /* Let the driver set up its own state first (closest standard rate). */
    irda_set_baud(115200);

    /* Same math as the driver: divisor = clock / (16 * baud), in 1/64 steps. */
    u32 div64 = (u32)(((u64)UART_CLOCK * 4 + baud / 2) / baud);
    u32 ibrd = div64 >> 6;
    u32 fbrd = div64 & 0x3F;

    static volatile u32 regs[2];
    KernelCallArg args;
    memset(&args, 0, sizeof(args));
    args.arg1 = ibrd;
    args.arg2 = fbrd;
    args.arg3 = (u32)regs;
    int ret = kuKernelCall((void *)k_set_divisor, &args);

    log_printf("custom baud %d: ibrd %u fbrd %u (real ~%u) call 0x%08X cr 0x%X lcr 0x%X",
               baud, (unsigned int)ibrd, (unsigned int)fbrd,
               (unsigned int)((u64)UART_CLOCK * 4 / div64), ret,
               (unsigned int)regs[0], (unsigned int)regs[1]);
    return ret < 0 ? ret : 0;
}

int irda_tx_free(void)
{
    if (g_fd < 0)
        return g_fd;
    int free_bytes = 0;
    int ret = sceIoIoctl(g_fd, IRDA_IOCTL_GET_TX_FREE, NULL, 0, &free_bytes, sizeof(free_bytes));
    return ret < 0 ? ret : free_bytes;
}

int irda_write_all(const void *data, int len)
{
    const unsigned char *p = data;
    int done = 0;
    int idle_loops = 0;

    while (done < len) {
        int n = sceIoWrite(g_fd, p + done, len - done);
        if (n < 0)
            return n;
        done += n;
        if (n == 0) {
            if (++idle_loops > 2000)
                return -1;
            sceKernelDelayThread(500);
        } else {
            idle_loops = 0;
        }
    }
    return len;
}

void irda_wait_tx_done(void)
{
    if (g_fd < 0 || g_tx_capacity <= 0)
        return;
    for (int i = 0; i < 1000; i++) {
        if (irda_tx_free() >= g_tx_capacity)
            break;
        sceKernelDelayThread(1000);
    }
    /* The UART FIFO may still hold a few bytes. */
    sceKernelDelayThread(5000);
}
