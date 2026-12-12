#include "sender.h"
#include "irda.h"
#include "modulator.h"
#include "encoders/samsung.h"
#include "../util/log.h"

#include <pspkernel.h>
#include <string.h>

#define TX_BUF_SIZE 16384

/* Carrier the UART is currently tuned for (0 = not set yet). */
static int g_tuned_carrier = 0;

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

/* Encode one frame. Returns the frame period in us, or 0 if unsupported. */
static int encode_frame(const RemoteButton *b, IrTiming *t)
{
    switch (b->protocol) {
    case PROTO_SAMSUNG32:
        samsung_encode(t, (unsigned char)b->address, (unsigned char)b->command);
        return SAMSUNG_FRAME_PERIOD_US;
    default:
        return 0;
    }
}

int ir_send_button(const Remote *r, const RemoteButton *b, IrSendInfo *info)
{
    static unsigned char buf[TX_BUF_SIZE];
    static IrTiming t;

    memset(info, 0, sizeof(*info));
    if (!irda_is_open())
        return IR_SEND_NOT_OPEN;

    int period_us = encode_frame(b, &t);
    if (period_us == 0)
        return IR_SEND_UNSUPPORTED;

    info->carrier_hz = remote_button_carrier(r, b);
    info->frames = remote_button_repeat(r, b);

    if (g_tuned_carrier != info->carrier_hz) {
        int ret = irda_set_custom_baud(modulator_baud_for_carrier(info->carrier_hz));
        g_tuned_carrier = ret >= 0 ? info->carrier_hz : 0;
    }

    int frame_us = 0;
    for (int i = 0; i < t.count; i++)
        frame_us += t.us[i];
    int gap_us = period_us > frame_us ? period_us - frame_us : 0;

    int frame_len = modulator_encode(&t, info->carrier_hz, gap_us, buf, TX_BUF_SIZE);
    if (frame_len >= TX_BUF_SIZE)
        return IR_SEND_TOO_LONG;
    int total = frame_len;
    for (int f = 1; f < info->frames && total + frame_len <= TX_BUF_SIZE; f++) {
        memcpy(buf + total, buf, frame_len);
        total += frame_len;
    }

    unsigned int t0 = sceKernelGetSystemTimeLow();
    info->io_result = irda_write_all(buf, total);
    irda_wait_tx_done();
    info->ms = (sceKernelGetSystemTimeLow() - t0) / 1000;
    info->bytes = total;

    log_printf("send '%s' %s addr 0x%X cmd 0x%X carrier %d x%d: %d bytes -> %d in %u ms",
               b->name, ir_protocol_info(b->protocol)->name, b->address, b->command,
               info->carrier_hz, info->frames, total, info->io_result, info->ms);

    return info->io_result < 0 ? IR_SEND_IO_ERROR : IR_SEND_OK;
}
