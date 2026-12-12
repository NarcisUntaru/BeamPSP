#include "irrx.h"
#include "irda.h"
#include "uart_regs.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <kubridge.h>
#include <stdio.h>
#include <string.h>

#define FIRMWARE_PULSE 0  /* irda pulse preset used while receiving */

static IrRxEvent g_events[IRRX_MAX_EVENTS];

static const int k_bauds[] = { 115200, 230400, 460800, 76000, 38400, 9600 };
#define BAUD_COUNT ((int)(sizeof(k_bauds) / sizeof(k_bauds[0])))

const char *irrx_mode_name(IrRxMode mode)
{
    switch (mode) {
    case IRRX_DRIVER:       return "driver";
    case IRRX_DIRECT:       return "direct";
    case IRRX_DIRECT_NOIRQ: return "direct, irq off";
    default:                return "?";
    }
}

int irrx_baud_count(void)
{
    return BAUD_COUNT;
}

int irrx_baud(int index)
{
    return index >= 0 && index < BAUD_COUNT ? k_bauds[index] : k_bauds[0];
}

/* Kernel mode: read the hardware timer. */
static int k_read_timer(void)
{
    return (int)*(volatile u32 *)SYSTIMER_ADDR;
}

static u32 read_timer(void)
{
    KernelCallArg args;
    memset(&args, 0, sizeof(args));
    kuKernelCall((void *)k_read_timer, &args);
    return args.ret1;
}

int irrx_timer_ok(void)
{
    static int checked = 0, ok = 0;
    if (checked)
        return ok;
    checked = 1;

    u32 t0 = read_timer();
    u32 s0 = sceKernelGetSystemTimeLow();
    sceKernelDelayThread(20000);
    u32 t1 = read_timer();
    u32 s1 = sceKernelGetSystemTimeLow();
    int dt = (int)(t1 - t0), ds = (int)(s1 - s0);
    ok = ds > 0 && dt > ds * 9 / 10 && dt < ds * 11 / 10;
    log_printf("rx timer check: hw %d us, systime %d us (t0 0x%08X s0 0x%08X) -> %s",
               dt, ds, (unsigned int)t0, (unsigned int)s0, ok ? "ok" : "NOT 1 MHz");
    return ok;
}

/*
 * Kernel mode: poll the UART RX FIFO for `duration_us`, storing (time, DR)
 * pairs into buf (IrRxEvent layout). The UART interrupts are masked so the
 * driver does not take the bytes. Only 4 register arguments, no globals,
 * no calls (see k_configure in irda.c).
 * ctl[0] in: bit 0 = disable CPU interrupts.
 * ctl out: [0] count, [1] dropped, [2] polls, [3] timer start, [4] timer end,
 *          [5] old IMSC, [6] CR.
 */
static int k_capture(u32 *buf, u32 max, u32 duration_us, volatile u32 *ctl)
{
    volatile u32 *uart = (volatile u32 *)UART_BASE;
    volatile u32 *timer = (volatile u32 *)SYSTIMER_ADDR;
    u32 no_irq = ctl[0] & 1;
    u32 ic = 0;

    if (no_irq)
        __asm__ volatile("mfic %0, $0\n\tmtic $0, $0" : "=r"(ic));

    u32 imsc = uart[UART_IMSC / 4];
    uart[UART_IMSC / 4] = 0;

    /* Drop whatever is already waiting. */
    while (!(uart[UART_FR / 4] & UART_FR_RXFE))
        (void)uart[UART_DR / 4];

    u32 n = 0, dropped = 0, polls = 0;
    u32 max_polls = duration_us * 40; /* safety net if the timer stalls */
    u32 start = *timer;
    u32 now = start;
    while (now - start < duration_us && polls < max_polls) {
        polls++;
        if (!(uart[UART_FR / 4] & UART_FR_RXFE)) {
            u32 dr = uart[UART_DR / 4];
            now = *timer;
            if (n < max) {
                buf[n * 2] = now - start;
                buf[n * 2 + 1] = dr & 0xFFF;
                n++;
            } else {
                dropped++;
            }
        } else {
            now = *timer;
        }
    }

    uart[UART_ICR / 4] = 0x7FF;
    uart[UART_IMSC / 4] = imsc;

    if (no_irq)
        __asm__ volatile("mtic %0, $0" :: "r"(ic));

    ctl[0] = n;
    ctl[1] = dropped;
    ctl[2] = polls;
    ctl[3] = start;
    ctl[4] = now;
    ctl[5] = imsc;
    ctl[6] = uart[UART_CR / 4];
    return (int)n;
}

static int capture_direct(int no_irq, int duration_us, IrRxCapture *out)
{
    static volatile u32 ctl[8];
    memset((void *)ctl, 0, sizeof(ctl));
    ctl[0] = no_irq ? 1 : 0;

    KernelCallArg args;
    memset(&args, 0, sizeof(args));
    args.arg1 = (u32)g_events;
    args.arg2 = IRRX_MAX_EVENTS;
    args.arg3 = (u32)duration_us;
    args.arg4 = (u32)ctl;

    u32 s0 = sceKernelGetSystemTimeLow();
    int ret = kuKernelCall((void *)k_capture, &args);
    u32 s1 = sceKernelGetSystemTimeLow();
    sceKernelDcacheWritebackInvalidateAll();

    out->count = (int)ctl[0];
    out->dropped = (int)ctl[1];
    out->polls = (int)ctl[2];
    out->timer_us = (int)(ctl[4] - ctl[3]);
    out->systime_us = (int)(s1 - s0);
    log_printf("rx direct: call 0x%08X, %d events, %d dropped, %d polls, imsc 0x%X cr 0x%X",
               ret, out->count, out->dropped, out->polls,
               (unsigned int)ctl[5], (unsigned int)ctl[6]);
    return ret < 0 ? ret : 0;
}

static int capture_driver(int duration_us, IrRxCapture *out)
{
    unsigned char tmp[256];
    u32 t0 = sceKernelGetSystemTimeLow();
    u32 now = t0;
    int n = 0, dropped = 0, polls = 0, ret = 0;

    while (now - t0 < (u32)duration_us) {
        polls++;
        int avail = irda_rx_count();
        now = sceKernelGetSystemTimeLow();
        if (avail < 0) {
            ret = avail;
            break;
        }
        if (avail == 0)
            continue;
        int got = irda_read(tmp, avail < (int)sizeof(tmp) ? avail : (int)sizeof(tmp));
        if (got < 0) {
            ret = got;
            break;
        }
        for (int i = 0; i < got; i++) {
            if (n < IRRX_MAX_EVENTS) {
                g_events[n].t_us = now - t0;
                g_events[n].data = tmp[i];
                n++;
            } else {
                dropped++;
            }
        }
    }
    out->count = n;
    out->dropped = dropped;
    out->polls = polls;
    out->timer_us = out->systime_us = (int)(now - t0);
    log_printf("rx driver: %d events, %d dropped, %d polls, result 0x%08X", n, dropped, polls, ret);
    return ret;
}

int irrx_capture(IrRxMode mode, int baud, int duration_us, IrRxCapture *out)
{
    memset(out, 0, sizeof(*out));
    out->mode = mode;
    out->baud = baud;
    out->duration_us = duration_us;
    out->events = g_events;

    if (!irda_is_open())
        return out->result = -1;
    if (mode != IRRX_DRIVER && !irrx_timer_ok())
        return out->result = -2;

    /* Receive with the firmware pulse settings, then put the user's back. */
    int pulse = irda_pulse();
    irda_set_pulse(FIRMWARE_PULSE);
    int standard = baud == 9600 || baud == 14400 || baud == 19200 ||
                   baud == 38400 || baud == 57600 || baud == 115200;
    int ret = standard ? irda_set_baud(baud) : irda_set_custom_baud(baud);
    if (ret >= 0) {
        irda_flush_rx();
        if (mode == IRRX_DRIVER)
            ret = capture_driver(duration_us, out);
        else
            ret = capture_direct(mode == IRRX_DIRECT_NOIRQ, duration_us, out);
        irda_flush_rx();
    }
    irda_set_pulse(pulse);

    out->result = ret < 0 ? ret : 0;
    ir_capture_error_counts(g_events, out->count, out->errors);
    out->bursts = ir_capture_reconstruct(g_events, out->count, baud, 0, 0, &out->timing);
    ir_capture_learn(g_events, out->count, baud, &out->timing, &out->decoded);
    if (mode != IRRX_DRIVER)
        out->carrier_hz = ir_capture_estimate_carrier(g_events, out->count, baud);

    log_printf("rx capture mode '%s' baud %d: result 0x%08X, %d events, %d bursts, "
               "errors FE %d PE %d BE %d OE %d, timer %d us vs systime %d us",
               irrx_mode_name(mode), baud, out->result, out->count, out->bursts,
               out->errors[0], out->errors[1], out->errors[2], out->errors[3],
               out->timer_us, out->systime_us);
    log_printf("rx carrier estimate: %d Hz", out->carrier_hz);
    char line[200];
    int len = 0;
    for (int i = 0; i < out->timing.count && len < (int)sizeof(line) - 12; i++)
        len += snprintf(line + len, sizeof(line) - len, "%s%d", i ? " " : "", out->timing.us[i]);
    line[len] = '\0';
    log_printf("rx signal (%d durations): %s", out->timing.count, line);
    if (out->decoded.protocol != PROTO_NONE)
        log_printf("rx decoded: %s address 0x%X command 0x%X toggle %d",
                   ir_protocol_info(out->decoded.protocol)->name, out->decoded.address,
                   out->decoded.command, out->decoded.toggle);
    return out->result;
}

/*
 * File format (little endian u32 words):
 *   "BCAP", version 1, mode, baud, duration_us, count, dropped, polls,
 *   timer_us, systime_us, then `count` pairs of (t_us, data).
 */
int irrx_save(const IrRxCapture *c, const char *path)
{
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0)
        return fd;
    u32 hdr[10] = {
        0x50414342u, 1, (u32)c->mode, (u32)c->baud, (u32)c->duration_us,
        (u32)c->count, (u32)c->dropped, (u32)c->polls, (u32)c->timer_us, (u32)c->systime_us,
    };
    int ret = sceIoWrite(fd, hdr, sizeof(hdr));
    if (ret >= 0 && c->count > 0)
        ret = sceIoWrite(fd, c->events, c->count * (int)sizeof(IrRxEvent));
    sceIoClose(fd);
    log_printf("rx saved %s: 0x%08X", path, ret);
    return ret < 0 ? ret : 0;
}
