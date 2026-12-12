#include "encode.h"
#include "encoders/nec.h"
#include "encoders/rc5.h"
#include "encoders/rc6.h"
#include "encoders/samsung.h"
#include "encoders/sony.h"

static int total_us(const IrTiming *t)
{
    int sum = 0;
    for (int i = 0; i < t->count; i++)
        sum += t->us[i];
    return sum;
}

static int encode_raw(const Remote *r, const RemoteButton *b, IrTiming *t)
{
    ir_timing_clear(t);
    for (int i = 0; i < b->raw_count && i < IR_MAX_DURATIONS; i++)
        ir_timing_add(t, (i % 2) == 0, r->raw_pool[b->raw_offset + i]);
    /* A trailing space is just silence. */
    if (t->count % 2 == 0 && t->count > 0)
        t->count--;
    return total_us(t) + RAW_MIN_GAP_US;
}

int ir_encode_button(const Remote *r, const RemoteButton *b, int toggle,
                     IrTiming *first, IrTiming *repeat)
{
    int period;
    unsigned char addr = (unsigned char)b->address;
    unsigned char cmd = (unsigned char)b->command;

    switch (b->protocol) {
    case PROTO_SAMSUNG32:
        samsung_encode(first, addr, cmd);
        *repeat = *first;
        return SAMSUNG_FRAME_PERIOD_US;

    case PROTO_NEC:
    case PROTO_NECX:
        if (b->protocol == PROTO_NEC)
            nec_encode(first, addr, cmd);
        else
            necx_encode(first, b->address, cmd);
        nec_encode_repeat(repeat);
        return NEC_FRAME_PERIOD_US;

    case PROTO_SONY12:
    case PROTO_SONY15:
    case PROTO_SONY20: {
        int bits = b->protocol == PROTO_SONY12 ? 12 : b->protocol == PROTO_SONY15 ? 15 : 20;
        sony_encode(first, bits, b->address, cmd);
        *repeat = *first;
        return SONY_FRAME_PERIOD_US;
    }

    case PROTO_RC5:
        rc5_encode(first, addr, cmd, toggle);
        *repeat = *first;
        return RC5_FRAME_PERIOD_US;

    case PROTO_RC6:
        rc6_encode(first, addr, cmd, toggle);
        *repeat = *first;
        return RC6_FRAME_PERIOD_US;

    case PROTO_RAW:
        period = encode_raw(r, b, first);
        *repeat = *first;
        return period;

    default:
        return 0;
    }
}
