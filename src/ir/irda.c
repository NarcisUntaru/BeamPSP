#include "irda.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <psputility.h>
#include <psputility_modules.h>
#include <kubridge.h>
#include <string.h>

#include "uart_regs.h"

static SceUID g_fd = -1;
static int g_module_loaded = 0;
static int g_tx_capacity = 0;
/*
 * Default: 8 us (~30% duty at 38 kHz, like a normal remote). Measured on a
 * Samsung TV: 1.6 us -> 1-1.5 m, 6 us -> 3 m, 8 us -> 4 m, 10-13 us -> 4 m.
 */
#define DEFAULT_PULSE 4
static int g_pulse = DEFAULT_PULSE; /* index into k_pulses */
static int configure(u32 ibrd, u32 fbrd);
static int g_baud = 0;  /* baud the UART is set to (standard or custom), 0 = unknown */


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
    if (g_fd >= 0) {
        /* Stop anything still queued so the LED does not stay busy. */
        sceIoIoctl(g_fd, IRDA_IOCTL_ABORT_TX, NULL, 0, NULL, 0);
        sceIoIoctl(g_fd, IRDA_IOCTL_FLUSH_RX, NULL, 0, NULL, 0);
        sceIoClose(g_fd);
        log_printf("irda0: closed");
    }
    g_fd = -1;
    g_baud = 0;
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
    int ret = sceIoIoctl(g_fd, IRDA_IOCTL_SET_BAUD, &baud, sizeof(baud), NULL, 0);
    g_baud = ret >= 0 ? baud : 0;
    if (ret >= 0)
        configure(0, 0); /* the driver resets the pulse width */
    return ret;
}

int irda_current_baud(void)
{
    return g_baud;
}

int irda_rx_count(void)
{
    if (g_fd < 0)
        return g_fd;
    int n = 0;
    int ret = sceIoIoctl(g_fd, IRDA_IOCTL_GET_RX_COUNT, NULL, 0, &n, sizeof(n));
    return ret < 0 ? ret : n;
}

int irda_flush_rx(void)
{
    if (g_fd < 0)
        return g_fd;
    return sceIoIoctl(g_fd, IRDA_IOCTL_FLUSH_RX, NULL, 0, NULL, 0);
}

int irda_read(void *buf, int len)
{
    if (g_fd < 0)
        return g_fd;
    return sceIoRead(g_fd, buf, len);
}

/*
 * IR pulse width presets. In SIR low-power mode (CR.SIRLP) a pulse lasts
 * 3 periods of UARTCLK / ILPR, i.e. ILPR / 8 us at 24 MHz. In normal SIR
 * mode it is 3/16 of a bit (2.5 us at 76000 baud). The firmware driver
 * uses low-power with ILPR 13 (1.6 us), only ~6% duty at 38 kHz.
 */
typedef struct {
    const char *name;
    u32 sirlp;  /* 1 = low-power mode */
    u32 ilpr;
} PulsePreset;

static const PulsePreset k_pulses[] = {
    { "1.6 us (firmware)", 1, 13  },
    { "3/16 bit (normal)", 0, 13  },
    { "4 us",              1, 32  },
    { "6 us",              1, 48  },
    { "8 us (default)",    1, 64  },
    { "10 us",             1, 80  },
    { "13 us",             1, 104 },
};
#define PULSE_COUNT ((int)(sizeof(k_pulses) / sizeof(k_pulses[0])))


/*
 * Runs in kernel mode via kuKernelCall: reprogram the UART.
 * ibrd/fbrd: baud divisors (ibrd 0 = keep).
 * pulse: ILPR in bits 0-7, SIRLP flag in bit 16.
 * Only 4 arguments (all in registers) and no globals (gp may differ);
 * old CR/LCR_H go to out[0..1].
 */
static int k_configure(u32 ibrd, u32 fbrd, u32 pulse, volatile u32 *out)
{
    volatile u32 *uart = (volatile u32 *)UART_BASE;
    u32 ilpr = pulse & 0xFF;
    u32 sirlp = (pulse >> 16) & 1;

    while (uart[UART_FR / 4] & 0x08)
        ;
    u32 cr = uart[UART_CR / 4];
    uart[UART_CR / 4] = cr & ~1u;
    if (ibrd != 0) {
        uart[UART_IBRD / 4] = ibrd;
        uart[UART_FBRD / 4] = fbrd;
    }
    uart[UART_ILPR / 4] = ilpr;
    u32 lcr = uart[UART_LCR_H / 4];
    uart[UART_LCR_H / 4] = lcr;
    uart[UART_CR / 4] = (cr & ~UART_CR_SIRLP) | (sirlp ? UART_CR_SIRLP : 0);

    out[0] = cr;
    out[1] = lcr;
    return 0;
}

static int configure(u32 ibrd, u32 fbrd)
{
    static volatile u32 regs[2];
    const PulsePreset *p = &k_pulses[g_pulse];
    KernelCallArg args;
    memset(&args, 0, sizeof(args));
    args.arg1 = ibrd;
    args.arg2 = fbrd;
    args.arg3 = (p->ilpr & 0xFF) | (p->sirlp << 16);
    args.arg4 = (u32)regs;
    int ret = kuKernelCall((void *)k_configure, &args);
    log_printf("uart config: ibrd %u fbrd %u pulse '%s' (ilpr %u sirlp %u) call 0x%08X, old cr 0x%X lcr 0x%X",
               (unsigned int)ibrd, (unsigned int)fbrd, p->name, (unsigned int)p->ilpr,
               (unsigned int)p->sirlp, ret, (unsigned int)regs[0], (unsigned int)regs[1]);
    return ret;
}

int irda_set_custom_baud(int baud)
{
    if (g_fd < 0)
        return g_fd;
    if (baud < 1200 || baud > 1500000)
        return -1;

    /* Let the driver set up its own state first (closest standard rate). */
    int std = 115200;
    sceIoIoctl(g_fd, IRDA_IOCTL_SET_BAUD, &std, sizeof(std), NULL, 0);

    /* Same math as the driver: divisor = clock / (16 * baud), in 1/64 steps. */
    u32 div64 = (u32)(((u64)UART_CLOCK * 4 + baud / 2) / baud);
    u32 ibrd = div64 >> 6;
    u32 fbrd = div64 & 0x3F;

    log_printf("custom baud %d (real ~%u)", baud, (unsigned int)((u64)UART_CLOCK * 4 / div64));
    int ret = configure(ibrd, fbrd);
    g_baud = ret >= 0 ? baud : 0;
    return ret < 0 ? ret : 0;
}

int irda_pulse_count(void)
{
    return PULSE_COUNT;
}

const char *irda_pulse_name(int index)
{
    if (index < 0 || index >= PULSE_COUNT)
        return "?";
    return k_pulses[index].name;
}

int irda_pulse(void)
{
    return g_pulse;
}

int irda_set_pulse(int index)
{
    if (index < 0 || index >= PULSE_COUNT)
        return -1;
    g_pulse = index;
    /* Apply right away if the UART is already tuned; otherwise on next baud set. */
    if (g_fd >= 0 && g_baud != 0)
        return configure(0, 0) < 0 ? -1 : 0;
    return 0;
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
