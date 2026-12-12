#include "encode.h"
#include "encoders/nec.h"
#include "encoders/rc5.h"
#include "encoders/rc6.h"
#include "encoders/samsung.h"
#include "encoders/sony.h"

/*
 * Raw durations -> timing. If the signal ends with a space, that space is
 * the gap before the next frame; otherwise RAW_MIN_GAP_US is used.
 * Returns the period (start to start) in us.
 */
static int encode_raw(const Remote *r, int offset, int count, IrTiming *t)
{
    int total = 0;
    ir_timing_clear(t);
    for (int i = 0; i < count && i < IR_MAX_DURATIONS; i++) {
        int us = r->raw_pool[offset + i];
        ir_timing_add(t, (i % 2) == 0, us);
        total += us;
    }
    if (t->count % 2 == 0 && t->count > 0) {
        t->count--;  /* the trailing space becomes the gap */
        return total;
    }
    return total + RAW_MIN_GAP_US;
}

/* Same frame and period for the first press and while held. */
static int same(IrFrames *f, int period)
{
    f->repeat = f->first;
    f->first_period_us = period;
    f->repeat_period_us = period;
    return 1;
}

int ir_encode_button(const Remote *r, const RemoteButton *b, int toggle, IrFrames *f)
{
    unsigned char addr = (unsigned char)b->address;
    unsigned char cmd = (unsigned char)b->command;

    switch (b->protocol) {
    case PROTO_SAMSUNG32:
        samsung_encode(&f->first, addr, cmd);
        return same(f, SAMSUNG_FRAME_PERIOD_US);

    case PROTO_NEC:
    case PROTO_NECX:
        if (b->protocol == PROTO_NEC)
            nec_encode(&f->first, addr, cmd);
        else
            necx_encode(&f->first, b->address, cmd);
        nec_encode_repeat(&f->repeat);
        f->first_period_us = NEC_FRAME_PERIOD_US;
        f->repeat_period_us = NEC_FRAME_PERIOD_US;
        return 1;

    case PROTO_SONY12:
    case PROTO_SONY15:
    case PROTO_SONY20: {
        int bits = b->protocol == PROTO_SONY12 ? 12 : b->protocol == PROTO_SONY15 ? 15 : 20;
        sony_encode(&f->first, bits, b->address, cmd);
        return same(f, SONY_FRAME_PERIOD_US);
    }

    case PROTO_RC5:
        rc5_encode(&f->first, addr, cmd, toggle);
        return same(f, RC5_FRAME_PERIOD_US);

    case PROTO_RC6:
        rc6_encode(&f->first, addr, cmd, toggle);
        return same(f, RC6_FRAME_PERIOD_US);

    case PROTO_RAW:
        f->first_period_us = encode_raw(r, b->raw_offset, b->raw_count, &f->first);
        if (b->raw_repeat_count > 0)
            f->repeat_period_us = encode_raw(r, b->raw_repeat_offset, b->raw_repeat_count, &f->repeat);
        else {
            f->repeat = f->first;
            f->repeat_period_us = f->first_period_us;
        }
        return f->first.count > 0;

    default:
        return 0;
    }
}
