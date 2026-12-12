#include "sender.h"
#include "irda.h"
#include "modulator.h"
#include "encoders/nec.h"
#include "encoders/samsung.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <string.h>

#define FRAME_BUF_SIZE 8192

/* Carrier the UART is currently tuned for (0 = not set yet). */
static int g_tuned_carrier = 0;

/* State of the press in progress. */
static struct {
    const RemoteButton *button;
    unsigned char frame[FRAME_BUF_SIZE];   /* first frame + gap */
    int frame_len;
    unsigned char repeat[FRAME_BUF_SIZE];  /* frame sent while held */
    int repeat_len;
    unsigned int t0;
} g_tx;

const char *ir_send_error_text(int code)
{
    switch (code) {
    case IR_SEND_OK:          return "OK";
    case IR_SEND_UNSUPPORTED: return "protocol not supported yet";
    case IR_SEND_NOT_OPEN:    return "IR port not open";
    case IR_SEND_TOO_LONG:    return "signal too long";
    case IR_SEND_IO_ERROR:    return "IR write failed";
    default:                  return "unknown error";
    }
}

/*
 * Encode the first frame and the repeat frame of a button.
 * Returns the frame period in us, or 0 if the protocol is unsupported.
 */
static int encode_frames(const RemoteButton *b, IrTiming *first, IrTiming *repeat)
{
    switch (b->protocol) {
    case PROTO_SAMSUNG32:
        /* Samsung repeats the full frame while a key is held. */
        samsung_encode(first, (unsigned char)b->address, (unsigned char)b->command);
        *repeat = *first;
        return SAMSUNG_FRAME_PERIOD_US;
    case PROTO_NEC:
        nec_encode(first, (unsigned char)b->address, (unsigned char)b->command);
        nec_encode_repeat(repeat);
        return NEC_FRAME_PERIOD_US;
    case PROTO_NECX:
        necx_encode(first, b->address, (unsigned char)b->command);
        nec_encode_repeat(repeat);
        return NEC_FRAME_PERIOD_US;
    default:
        return 0;
    }
}

/* Modulate one frame padded with silence up to `period_us`. */
static int build(const IrTiming *t, int carrier, int period_us, unsigned char *out)
{
    int frame_us = 0;
    for (int i = 0; i < t->count; i++)
        frame_us += t->us[i];
    int gap_us = period_us > frame_us ? period_us - frame_us : 0;
    int len = modulator_encode(t, carrier, gap_us, out, FRAME_BUF_SIZE);
    return len >= FRAME_BUF_SIZE ? -1 : len;
}

static int queue(const unsigned char *data, int len, IrSendInfo *info)
{
    info->io_result = irda_write_all(data, len);
    if (info->io_result < 0)
        return IR_SEND_IO_ERROR;
    info->bytes += len;
    info->frames++;
    return IR_SEND_OK;
}

int ir_send_start(const Remote *r, const RemoteButton *b, IrSendInfo *info)
{
    static IrTiming first, repeat;

    memset(info, 0, sizeof(*info));
    g_tx.button = b;
    if (!irda_is_open())
        return IR_SEND_NOT_OPEN;

    int period_us = encode_frames(b, &first, &repeat);
    if (period_us == 0)
        return IR_SEND_UNSUPPORTED;

    info->carrier_hz = remote_button_carrier(r, b);
    if (g_tuned_carrier != info->carrier_hz) {
        int ret = irda_set_custom_baud(modulator_baud_for_carrier(info->carrier_hz));
        g_tuned_carrier = ret >= 0 ? info->carrier_hz : 0;
    }

    g_tx.frame_len = build(&first, info->carrier_hz, period_us, g_tx.frame);
    g_tx.repeat_len = build(&repeat, info->carrier_hz, period_us, g_tx.repeat);
    if (g_tx.frame_len < 0 || g_tx.repeat_len < 0)
        return IR_SEND_TOO_LONG;

    g_tx.t0 = sceKernelGetSystemTimeLow();
    int ret = queue(g_tx.frame, g_tx.frame_len, info);
    for (int f = 1; f < remote_button_repeat(r, b) && ret == IR_SEND_OK; f++)
        ret = queue(g_tx.repeat, g_tx.repeat_len, info);
    return ret;
}

int ir_send_continue(IrSendInfo *info)
{
    if (g_tx.repeat_len <= 0)
        return IR_SEND_NOT_OPEN;
    return queue(g_tx.repeat, g_tx.repeat_len, info);
}

int ir_send_finish(IrSendInfo *info)
{
    irda_wait_tx_done();
    info->ms = (sceKernelGetSystemTimeLow() - g_tx.t0) / 1000;

    const RemoteButton *b = g_tx.button;
    log_printf("send '%s' %s addr 0x%X cmd 0x%X carrier %d: %d frames, %d bytes, io %d, %u ms",
               b->name, ir_protocol_info(b->protocol)->name, b->address, b->command,
               info->carrier_hz, info->frames, info->bytes, info->io_result, info->ms);

    g_tx.repeat_len = 0;
    return info->io_result < 0 ? IR_SEND_IO_ERROR : IR_SEND_OK;
}

int ir_send_button(const Remote *r, const RemoteButton *b, IrSendInfo *info)
{
    int ret = ir_send_start(r, b, info);
    if (ret == IR_SEND_OK)
        ret = ir_send_finish(info);
    else
        g_tx.repeat_len = 0;
    return ret;
}
