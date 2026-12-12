/* Host unit tests for the IR encoders and the IrDA modulator. */
#include <stdio.h>
#include <string.h>

#include "ir/encoders/nec.h"
#include "ir/encoders/samsung.h"
#include "ir/modulator.h"

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

static int total_us(const IrTiming *t)
{
    int sum = 0;
    for (int i = 0; i < t->count; i++)
        sum += t->us[i];
    return sum;
}

/*
 * Decode a pulse-distance frame (NEC / Samsung style): header mark+space,
 * 32 bits LSB first, stop mark. Returns 1 and the 4 bytes on success.
 */
static int decode_pulse_distance(const IrTiming *t, int hdr_mark, int hdr_space,
                                 int bit_mark, int zero_space, int one_space,
                                 unsigned char out[4])
{
    if (t->count != 2 + 32 * 2 + 1)
        return 0;
    if (t->us[0] != hdr_mark || t->us[1] != hdr_space)
        return 0;
    memset(out, 0, 4);
    for (int i = 0; i < 32; i++) {
        int mark = t->us[2 + i * 2];
        int space = t->us[3 + i * 2];
        if (mark != bit_mark)
            return 0;
        if (space == one_space)
            out[i / 8] |= (unsigned char)(1 << (i % 8));
        else if (space != zero_space)
            return 0;
    }
    return t->us[t->count - 1] == bit_mark;
}

static void test_nec(void)
{
    printf("nec\n");
    IrTiming t;
    unsigned char b[4];

    nec_encode(&t, 0x04, 0x08);
    CHECK(t.count == 67);
    CHECK(decode_pulse_distance(&t, 9000, 4500, 563, 563, 1688, b));
    CHECK(b[0] == 0x04 && b[1] == 0xFB && b[2] == 0x08 && b[3] == 0xF7);
    CHECK(total_us(&t) < NEC_FRAME_PERIOD_US);

    /* Every byte value round-trips. */
    int all_ok = 1;
    for (int v = 0; v < 256; v++) {
        nec_encode(&t, (unsigned char)v, (unsigned char)(255 - v));
        if (!decode_pulse_distance(&t, 9000, 4500, 563, 563, 1688, b) ||
            b[0] != v || b[1] != (unsigned char)~v || b[2] != 255 - v || b[3] != (unsigned char)v)
            all_ok = 0;
    }
    CHECK(all_ok);

    necx_encode(&t, 0x1234, 0x56);
    CHECK(decode_pulse_distance(&t, 9000, 4500, 563, 563, 1688, b));
    CHECK(b[0] == 0x34 && b[1] == 0x12 && b[2] == 0x56 && b[3] == 0xA9);

    nec_encode_repeat(&t);
    CHECK(t.count == 3);
    CHECK(t.us[0] == 9000 && t.us[1] == 2250 && t.us[2] == 563);
}

static void test_samsung(void)
{
    printf("samsung32\n");
    IrTiming t;
    unsigned char b[4];

    samsung_encode(&t, 0x07, 0x02);
    CHECK(decode_pulse_distance(&t, 4500, 4500, 560, 560, 1690, b));
    CHECK(b[0] == 0x07 && b[1] == 0x07 && b[2] == 0x02 && b[3] == 0xFD);
    CHECK(total_us(&t) < SAMSUNG_FRAME_PERIOD_US);
}

/* Split modulated bytes back into runs: byte counts per mark/space. */
static int demodulate(const unsigned char *buf, int n, int *runs, int max)
{
    int count = 0, run = 1;
    for (int i = 1; i <= n; i++) {
        if (i < n && buf[i] == buf[i - 1]) {
            run++;
            continue;
        }
        if (count < max)
            runs[count++] = run;
        run = 1;
    }
    return count;
}

static void test_modulator(void)
{
    printf("modulator\n");
    static unsigned char buf[8192];
    static int runs[512];
    IrTiming t;
    const double byte_us = 5e6 / 38000; /* 131.58 us */

    CHECK(modulator_baud_for_carrier(38000) == 76000);

    samsung_encode(&t, 0x07, 0x02);
    int frame = total_us(&t);
    int n = modulator_encode(&t, 38000, SAMSUNG_FRAME_PERIOD_US - frame, buf, sizeof(buf));
    CHECK(n == 821); /* 108 ms / 131.58 us */

    int only_mark_space = 1;
    for (int i = 0; i < n; i++)
        if (buf[i] != MOD_MARK_BYTE && buf[i] != MOD_SPACE_BYTE)
            only_mark_space = 0;
    CHECK(only_mark_space);
    CHECK(buf[0] == MOD_MARK_BYTE && buf[n - 1] == MOD_SPACE_BYTE);

    /* Same number of segments, each within one byte of the original, and
     * the running total never drifts by more than half a byte. */
    int segs = demodulate(buf, n, runs, 512);
    CHECK(segs == t.count + 1); /* + trailing gap */
    double max_err = 0, max_drift = 0, sum_a = 0, sum_b = 0;
    for (int i = 0; i < t.count && i < segs; i++) {
        double got = runs[i] * byte_us;
        double err = got > t.us[i] ? got - t.us[i] : t.us[i] - got;
        if (err > max_err)
            max_err = err;
        sum_a += t.us[i];
        sum_b += got;
        double drift = sum_a > sum_b ? sum_a - sum_b : sum_b - sum_a;
        if (drift > max_drift)
            max_drift = drift;
    }
    printf("  max segment error %.1f us, max drift %.1f us\n", max_err, max_drift);
    CHECK(max_err <= byte_us);
    CHECK(max_drift <= byte_us / 2 + 0.001);

    /* Overflow protection. */
    n = modulator_encode(&t, 38000, 0, buf, 10);
    CHECK(n == 10);
}

int main(void)
{
    test_nec();
    test_samsung();
    test_modulator();

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
