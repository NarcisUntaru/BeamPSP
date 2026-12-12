#include "capture.h"

int ir_capture_byte_us(int baud)
{
    if (baud <= 0)
        return 0;
    return (10 * 1000000 + baud / 2) / baud;
}

int ir_capture_reconstruct(const IrRxEvent *ev, int count, int baud,
                           int max_gap_us, int end_gap_us, IrTiming *out)
{
    int byte_us = ir_capture_byte_us(baud);
    if (max_gap_us <= 0)
        max_gap_us = byte_us * 3 / 2 + 40; /* a byte plus a carrier period or two */
    if (end_gap_us <= 0)
        end_gap_us = 20000;

    ir_timing_clear(out);
    if (count <= 0)
        return 0;

    int bursts = 0;
    int recording = 1;
    unsigned int first = ev[0].t_us;
    unsigned int last = first;

    for (int i = 1; i <= count; i++) {
        unsigned int gap = i < count ? ev[i].t_us - last : 0xFFFFFFFFu;
        if (i < count && gap <= (unsigned int)max_gap_us) {
            last = ev[i].t_us;
            continue;
        }
        /* Burst [first, last] finished. */
        bursts++;
        if (recording) {
            ir_timing_add(out, 1, (int)(last - first) + byte_us / 2);
            if (i < count && gap <= (unsigned int)end_gap_us)
                ir_timing_add(out, 0, (int)gap - byte_us / 2);
            else
                recording = 0;
        }
        if (i < count)
            first = last = ev[i].t_us;
    }
    return bursts;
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
