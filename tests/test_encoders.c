/* Host unit tests for the IR encoders and the IrDA modulator. */
#include <stdio.h>
#include <string.h>

#include "ir/encode.h"
#include "ir/encoders/nec.h"
#include "ir/encoders/rc5.h"
#include "ir/encoders/rc6.h"
#include "ir/encoders/samsung.h"
#include "ir/encoders/sony.h"
#include "ir/modulator.h"
#include "storage/remote.h"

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


/* Sony: header mark, then per bit a 600 space and a 600/1200 mark, LSB first. */
static int decode_sony(const IrTiming *t, int bits, unsigned int *value)
{
    if (t->count != 1 + bits * 2 || t->us[0] != 2400)
        return 0;
    *value = 0;
    for (int i = 0; i < bits; i++) {
        if (t->us[1 + i * 2] != 600)
            return 0;
        int mark = t->us[2 + i * 2];
        if (mark == 1200)
            *value |= 1u << i;
        else if (mark != 600)
            return 0;
    }
    return 1;
}

static void test_sony(void)
{
    printf("sony\n");
    IrTiming t;
    unsigned int v;

    sony_encode(&t, 12, 1, 21);          /* Sony TV power */
    CHECK(decode_sony(&t, 12, &v));
    CHECK((v & 0x7F) == 21 && (v >> 7) == 1);

    sony_encode(&t, 15, 0xA5, 0x3C);
    CHECK(decode_sony(&t, 15, &v));
    CHECK((v & 0x7F) == 0x3C && (v >> 7) == 0xA5);

    sony_encode(&t, 20, 0x1B5A, 0x32);   /* PS2 DVD play */
    CHECK(decode_sony(&t, 20, &v));
    CHECK((v & 0x7F) == 0x32 && (v >> 7) == 0x1B5A);

    int sum = 0;
    for (int i = 0; i < t.count; i++)
        sum += t.us[i];
    CHECK(sum < SONY_FRAME_PERIOD_US);
}

/*
 * Expand a Manchester signal into half-bit levels (1 = mark), `unit` us
 * each. `lead_space` prepends one space unit (RC5 drops it when sending).
 * Pads with a space unit to an even length. Returns the level count or 0.
 */
static int to_levels(const IrTiming *t, int unit, int lead_space, int *lv, int max)
{
    int n = 0;
    if (lead_space)
        lv[n++] = 0;
    for (int i = 0; i < t->count; i++) {
        if (t->us[i] % unit != 0)
            return 0;
        for (int k = 0; k < t->us[i] / unit && n < max; k++)
            lv[n++] = (i % 2) == 0;
    }
    if (n % 2)
        lv[n++] = 0;
    return n;
}

/* RC5: 14 bits, one = space then mark. Returns the bits as a 14-bit word. */
static int decode_rc5(const IrTiming *t, unsigned int *word)
{
    int lv[64];
    int n = to_levels(t, 889, 1, lv, 64);
    if (n != 28)
        return 0;
    *word = 0;
    for (int i = 0; i < 14; i++) {
        int a = lv[i * 2], b = lv[i * 2 + 1];
        if (a == b)
            return 0;
        *word = (*word << 1) | (b == 1);
    }
    return 1;
}

static void test_rc5(void)
{
    printf("rc5\n");
    IrTiming t;
    unsigned int w;

    rc5_encode(&t, 0x00, 0x0C, 0);       /* Philips TV power */
    CHECK(decode_rc5(&t, &w));
    /* start=1, field=1 (cmd bit 6 = 0), toggle=0, addr 00000, cmd 001100 */
    CHECK(w == ((1u << 13) | (1u << 12) | 0x0C));

    rc5_encode(&t, 0x1F, 0x7F, 1);       /* extended command, toggle set */
    CHECK(decode_rc5(&t, &w));
    CHECK(((w >> 12) & 1) == 0);         /* field = !bit6 */
    CHECK(((w >> 11) & 1) == 1);         /* toggle */
    CHECK(((w >> 6) & 0x1F) == 0x1F && (w & 0x3F) == 0x3F);
    CHECK(t.count % 2 == 1);             /* ends with a mark */
}

/* RC6 mode 0: returns toggle, address and command. */
static int decode_rc6(const IrTiming *t, int *toggle, unsigned int *addr, unsigned int *cmd)
{
    int lv[128];
    if (t->count < 2 || t->us[0] != 6 * 444 || t->us[1] != 2 * 444)
        return 0;
    IrTiming body = *t;
    body.count = t->count - 2;
    memmove(body.us, t->us + 2, body.count * sizeof(int));
    int n = to_levels(&body, 444, 0, lv, 128);
    /* start(2) + mode(6) + toggle(4) + 16 bits(32) half-bits */
    if (n != 44)
        return 0;
    int pos = 0;
    int bits[21];
    for (int i = 0; i < 21; i++) {
        int units = (i == 4) ? 2 : 1;
        int a = lv[pos], b = lv[pos + units];
        for (int k = 1; k < units; k++)
            if (lv[pos + k] != a || lv[pos + units + k] != b)
                return 0;
        if (a == b)
            return 0;
        bits[i] = a == 1;   /* one = mark then space */
        pos += units * 2;
    }
    if (bits[0] != 1 || bits[1] || bits[2] || bits[3])
        return 0;
    *toggle = bits[4];
    *addr = *cmd = 0;
    for (int i = 0; i < 8; i++) {
        *addr = (*addr << 1) | bits[5 + i];
        *cmd = (*cmd << 1) | bits[13 + i];
    }
    return 1;
}

static void test_rc6(void)
{
    printf("rc6\n");
    IrTiming t;
    int tog;
    unsigned int a, c;

    rc6_encode(&t, 0x00, 0x0C, 0);
    CHECK(decode_rc6(&t, &tog, &a, &c));
    CHECK(tog == 0 && a == 0x00 && c == 0x0C);

    rc6_encode(&t, 0xA5, 0xFF, 1);
    CHECK(decode_rc6(&t, &tog, &a, &c));
    CHECK(tog == 1 && a == 0xA5 && c == 0xFF);
    CHECK(t.count % 2 == 1);
}

static Remote g_remote;

static void test_dispatch(void)
{
    printf("dispatch (remote file -> timings)\n");
    const char *text =
        "name = mix\nprotocol = samsung32\naddress = 7\n[buttons]\n"
        "S = 2\n"
        "N = nec 4 8\n"
        "X = necx 0x1234 0x56\n"
        "Y = sony12 1 21\n"
        "Z = sony20 0x1B5A 0x32\n"
        "R5 = rc5 0 12\n"
        "R6 = rc6 0 12\n"
        "W = raw 38000 9000 4500 560 560 560\n";
    int err = remote_parse(&g_remote, text, (int)strlen(text));
    CHECK(err == 0);
    CHECK(g_remote.button_count == 8);

    IrTiming first, repeat;
    unsigned char b[4];
    unsigned int v, w1, w2;

    CHECK(ir_encode_button(&g_remote, &g_remote.buttons[0], 0, &first, &repeat) == SAMSUNG_FRAME_PERIOD_US);
    CHECK(repeat.count == first.count);

    CHECK(ir_encode_button(&g_remote, &g_remote.buttons[1], 0, &first, &repeat) == NEC_FRAME_PERIOD_US);
    CHECK(decode_pulse_distance(&first, 9000, 4500, 563, 563, 1688, b) && b[0] == 4 && b[2] == 8);
    CHECK(repeat.count == 3);            /* NEC repeat code */

    CHECK(ir_encode_button(&g_remote, &g_remote.buttons[2], 0, &first, &repeat) == NEC_FRAME_PERIOD_US);
    CHECK(decode_pulse_distance(&first, 9000, 4500, 563, 563, 1688, b) && b[0] == 0x34 && b[1] == 0x12);

    CHECK(ir_encode_button(&g_remote, &g_remote.buttons[3], 0, &first, &repeat) == SONY_FRAME_PERIOD_US);
    CHECK(decode_sony(&first, 12, &v) && (v & 0x7F) == 21);
    CHECK(remote_button_carrier(&g_remote, &g_remote.buttons[3]) == 40000);
    CHECK(remote_button_repeat(&g_remote, &g_remote.buttons[3]) == 3);

    CHECK(ir_encode_button(&g_remote, &g_remote.buttons[4], 0, &first, &repeat) == SONY_FRAME_PERIOD_US);
    CHECK(decode_sony(&first, 20, &v) && (v >> 7) == 0x1B5A);

    /* RC5 toggle comes from the caller; repeat frame keeps it. */
    ir_encode_button(&g_remote, &g_remote.buttons[5], 0, &first, &repeat);
    CHECK(decode_rc5(&first, &w1) && decode_rc5(&repeat, &w2) && w1 == w2);
    ir_encode_button(&g_remote, &g_remote.buttons[5], 1, &first, &repeat);
    CHECK(decode_rc5(&first, &w2) && (w1 ^ w2) == (1u << 11));
    CHECK(remote_button_carrier(&g_remote, &g_remote.buttons[5]) == 36000);

    int tog;
    unsigned int a, c;
    CHECK(ir_encode_button(&g_remote, &g_remote.buttons[6], 1, &first, &repeat) == RC6_FRAME_PERIOD_US);
    CHECK(decode_rc6(&first, &tog, &a, &c) && tog == 1 && c == 12);

    /* Raw: durations as given, trailing space dropped, period = signal + gap. */
    int period = ir_encode_button(&g_remote, &g_remote.buttons[7], 0, &first, &repeat);
    CHECK(first.count == 5);
    CHECK(first.us[0] == 9000 && first.us[1] == 4500 && first.us[4] == 560);
    CHECK(period == 9000 + 4500 + 560 + 560 + 560 + RAW_MIN_GAP_US);
    CHECK(remote_button_carrier(&g_remote, &g_remote.buttons[7]) == 38000);

    /* Unknown protocol value: unsupported. */
    RemoteButton bogus = g_remote.buttons[0];
    bogus.protocol = PROTO_NONE;
    CHECK(ir_encode_button(&g_remote, &bogus, 0, &first, &repeat) == 0);
}

/* Every protocol must produce a frame that fits its period and the modulator. */
static void test_all_fit(void)
{
    printf("all protocols fit their period\n");
    static unsigned char buf[16384];
    IrTiming first, repeat;
    for (int i = 0; i < g_remote.button_count; i++) {
        const RemoteButton *bt = &g_remote.buttons[i];
        int period = ir_encode_button(&g_remote, bt, 0, &first, &repeat);
        int sum = 0;
        for (int k = 0; k < first.count; k++)
            sum += first.us[k];
        CHECK(period > sum);
        CHECK(first.count % 2 == 1);     /* starts and ends with a mark */
        int carrier = remote_button_carrier(&g_remote, bt);
        int n = modulator_encode(&first, carrier, period - sum, buf, sizeof(buf));
        CHECK(n > 0 && n < (int)sizeof(buf));
    }
}

int main(void)
{
    test_nec();
    test_samsung();
    test_sony();
    test_rc5();
    test_rc6();
    test_modulator();
    test_dispatch();
    test_all_fit();

    printf("\n%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
