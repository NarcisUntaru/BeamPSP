#include "capture.h"

#include <math.h>
#include <stdlib.h>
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

unsigned int ir_capture_predict_byte(double period_us, int baud)
{
    double bit_us = 1e6 / baud;
    unsigned int byte = 0xFF;
    /* Pulse k lands in bit floor(k * period / bit); bits 1-8 are data, LSB first. */
    for (int k = 1; k * period_us < 9 * bit_us; k++) {
        int bit = (int)(k * period_us / bit_us);
        if (bit >= 1 && bit <= 8)
            byte &= ~(1u << (bit - 1));
    }
    return byte;
}

static int cmp_uint(const void *a, const void *b)
{
    unsigned int x = *(const unsigned int *)a, y = *(const unsigned int *)b;
    return x < y ? -1 : x > y;
}

#define CARRIER_SAMPLES 4096

int ir_capture_estimate_carrier(const IrRxEvent *ev, int count, int baud)
{
    static unsigned int iv[CARRIER_SAMPLES];
    double byte_us = 10e6 / baud;
    int n = 0;

    /* Back-to-back bytes: interval between one byte and a couple of bytes. */
    for (int i = 1; i < count && n < CARRIER_SAMPLES; i++) {
        unsigned int d = ev[i].t_us - ev[i - 1].t_us;
        if (d >= byte_us * 0.95 && d < byte_us + 1e6 / IR_CARRIER_MIN + 2)
            iv[n++] = d;
    }
    if (n < 8)
        return 0;
    qsort(iv, (size_t)n, sizeof(iv[0]), cmp_uint);
    unsigned int median = iv[n / 2];

    /* Average the intervals close to the median for sub-microsecond precision. */
    double sum = 0;
    int used = 0;
    for (int i = 0; i < n; i++) {
        if (iv[i] + 2 >= median && iv[i] <= median + 2) {
            sum += iv[i];
            used++;
        }
    }
    if (used < n / 2)
        return 0; /* no stable interval: not a direct capture or no carrier */
    double interval = sum / used;

    /* Most common byte value among back-to-back bytes. */
    static unsigned int hist[256];
    memset(hist, 0, sizeof(hist));
    for (int i = 1; i < count; i++) {
        unsigned int d = ev[i].t_us - ev[i - 1].t_us;
        if (d + 2 >= median && d <= median + 2)
            hist[ev[i].data & 0xFF]++;
    }
    unsigned int common = 0;
    for (unsigned int b = 1; b < 256; b++)
        if (hist[b] > hist[common])
            common = b;

    /* Candidates: interval = m periods, with (m - 1) * period < byte <= m * period. */
    double best = 0;
    int best_match = -1;
    for (int m = 1; m <= 8; m++) {
        double period = interval / m;
        double carrier = 1e6 / period;
        if (carrier < IR_CARRIER_MIN * 0.97 || carrier > IR_CARRIER_MAX * 1.03)
            continue;
        if ((m - 1) * period >= byte_us + 1 || m * period < byte_us - 1)
            continue;
        int match = ir_capture_predict_byte(period, baud) == common;
        /* Prefer a byte-pattern match, then the most common carrier (38 kHz). */
        if (match > best_match ||
            (match == best_match && fabs(carrier - 38000) < fabs(best - 38000))) {
            best = carrier;
            best_match = match;
        }
    }
    return best > 0 ? (int)(best / 100 + 0.5) * 100 : 0;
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
