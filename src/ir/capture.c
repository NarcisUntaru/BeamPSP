#include "capture.h"

#include <string.h>

int ir_capture_byte_us(int baud)
{
    if (baud <= 0)
        return 0;
    return (10 * 1000000 + baud / 2) / baud;
}

static int default_gap(int baud, int max_gap_us)
{
    /* A byte plus a carrier period or two. */
    return max_gap_us > 0 ? max_gap_us : ir_capture_byte_us(baud) * 3 / 2 + 40;
}

int ir_capture_signal(const IrRxEvent *ev, int count, int baud, int max_gap_us,
                      int end_gap_us, int *pos, IrTiming *out)
{
    int byte_us = ir_capture_byte_us(baud);
    max_gap_us = default_gap(baud, max_gap_us);
    if (end_gap_us <= 0)
        end_gap_us = 20000;

    ir_timing_clear(out);
    int i = *pos;
    if (i < 0 || i >= count)
        return 0;

    int bursts = 0;
    unsigned int first = ev[i].t_us;
    unsigned int last = first;
    for (i++; ; i++) {
        unsigned int gap = i < count ? ev[i].t_us - last : 0xFFFFFFFFu;
        if (i < count && gap <= (unsigned int)max_gap_us) {
            last = ev[i].t_us;
            continue;
        }
        bursts++;
        ir_timing_add(out, 1, (int)(last - first) + byte_us / 2);
        if (i >= count || gap > (unsigned int)end_gap_us)
            break;
        ir_timing_add(out, 0, (int)gap - byte_us / 2);
        first = last = ev[i].t_us;
    }
    *pos = i;
    return bursts;
}

int ir_capture_reconstruct(const IrRxEvent *ev, int count, int baud,
                           int max_gap_us, int end_gap_us, IrTiming *out)
{
    static IrTiming scratch;
    int pos = 0, total = 0, n = 0;
    while (pos < count) {
        IrTiming *t = n++ == 0 ? out : &scratch;
        total += ir_capture_signal(ev, count, baud, max_gap_us, end_gap_us, &pos, t);
    }
    if (n == 0)
        ir_timing_clear(out);
    return total;
}

int ir_capture_learn(const IrRxEvent *ev, int count, int baud, IrTiming *out, IrDecoded *decoded)
{
    static IrTiming t;
    int pos = 0, have_fallback = 0;

    ir_timing_clear(out);
    memset(decoded, 0, sizeof(*decoded));
    decoded->protocol = PROTO_NONE;

    while (pos < count) {
        ir_capture_signal(ev, count, baud, 0, 0, &pos, &t);
        if (ir_decode(&t, decoded)) {
            *out = t;
            return 1;
        }
        /* Fallback: the first signal that looks like more than a glitch. */
        if (!have_fallback && t.count >= 5) {
            *out = t;
            have_fallback = 1;
        }
    }
    return 0;
}

void ir_capture_error_counts(const IrRxEvent *ev, int count, int out[4])
{
    for (int k = 0; k < 4; k++)
        out[k] = 0;
    for (int i = 0; i < count; i++)
        for (int k = 0; k < 4; k++)
            if (ev[i].data & (0x100u << k))
                out[k]++;
}
