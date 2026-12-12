#include "sender.h"
#include "irda.h"
#include "modulator.h"
#include "encode.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <string.h>

#define FRAME_BUF_SIZE 8192

/* RC5/RC6 toggle bit: flips on every new key press. */
static int g_toggle = 0;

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

static int g_extra_repeats = 0;
static int g_carrier_override = 0;

void ir_send_set_options(int extra_repeats, int carrier_hz)
{
    g_extra_repeats = extra_repeats < 0 ? 0 : extra_repeats;
    g_carrier_override = carrier_hz > 0 ? carrier_hz : 0;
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
    static IrFrames frames;

    memset(info, 0, sizeof(*info));
    g_tx.button = b;
    if (!irda_is_open())
        return IR_SEND_NOT_OPEN;

    g_toggle ^= 1;
    if (!ir_encode_button(r, b, g_toggle, &frames))
        return IR_SEND_UNSUPPORTED;

    info->carrier_hz = g_carrier_override ? g_carrier_override : remote_button_carrier(r, b);
    /* Retune when the carrier changed or something else (learn mode) moved the baud. */
    int baud = modulator_baud_for_carrier(info->carrier_hz);
    if (irda_current_baud() != baud)
        irda_set_custom_baud(baud);

    g_tx.frame_len = build(&frames.first, info->carrier_hz, frames.first_period_us, g_tx.frame);
    g_tx.repeat_len = build(&frames.repeat, info->carrier_hz, frames.repeat_period_us, g_tx.repeat);
    if (g_tx.frame_len < 0 || g_tx.repeat_len < 0)
        return IR_SEND_TOO_LONG;

    g_tx.t0 = sceKernelGetSystemTimeLow();
    int ret = queue(g_tx.frame, g_tx.frame_len, info);
    int total = remote_button_repeat(r, b) + g_extra_repeats;
    for (int f = 1; f < total && ret == IR_SEND_OK; f++)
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
