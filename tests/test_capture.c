/* Host unit tests for the learn-mode capture reconstruction. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ir/capture.h"
#include "ir/decode.h"
#include "ir/encoders/nec.h"
#include "ir/encoders/rc6.h"
#include "ir/encoders/rc5.h"
#include "ir/encoders/samsung.h"
#include "ir/encoders/sony.h"

static int g_failed = 0;
static int g_checks = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { g_failed++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define MAX_EVENTS 200000
static IrRxEvent g_ev[MAX_EVENTS];

/*
 * Simulate the IrDA receiver: every carrier period of a mark is one light
 * pulse. An idle UART treats a pulse as a start bit and delivers the byte
 * one character time later; pulses during a character are data bits.
 * `jitter_us` adds a pseudo-random delay to each delivery (interrupts etc).
 */
static int simulate(const IrTiming *t, int carrier, int baud, unsigned int start_us,
                    int jitter_us, unsigned int seed)
{
    double period = 1e6 / carrier;
    double byte_us = 10e6 / baud;
    double now = start_us;
    double busy_until = -1;
    int n = 0;

    for (int i = 0; i < t->count; i++) {
        double end = now + t->us[i];
        if (i % 2 == 0) {
            for (double p = now; p < end; p += period) {
                if (p >= busy_until) {
                    busy_until = p + byte_us;
                    seed = seed * 1103515245u + 12345u;
                    unsigned int j = jitter_us ? (seed >> 16) % (unsigned int)jitter_us : 0;
                    if (n < MAX_EVENTS) {
                        g_ev[n].t_us = (unsigned int)(busy_until + j);
                        g_ev[n].data = ir_capture_predict_byte(period, baud);
                        n++;
                    }
                }
            }
        }
        now = end;
    }
    return n;
}

static int within(int got, int want, int tol)
{
    return abs(got - want) <= tol;
}

/* Compare a reconstruction against the original, duration by duration. */
static int matches(const IrTiming *got, const IrTiming *want, int tol)
{
    /* A trailing space is never captured (nothing marks its end). */
    int count = want->count % 2 == 0 ? want->count - 1 : want->count;
    if (got->count != count) {
        printf("  count %d, expected %d\n", got->count, count);
        return 0;
    }
    for (int i = 0; i < count; i++) {
        if (!within(got->us[i], want->us[i], tol)) {
            printf("  [%d] %d, expected %d (tol %d)\n", i, got->us[i], want->us[i], tol);
            return 0;
        }
    }
    return 1;
}

static void test_byte_us(void)
{
    printf("byte_us\n");
    CHECK(ir_capture_byte_us(115200) == 87);
    CHECK(ir_capture_byte_us(9600) == 1042);
    CHECK(ir_capture_byte_us(0) == 0);
}

static void test_empty(void)
{
    printf("empty\n");
    IrTiming out;
    CHECK(ir_capture_reconstruct(g_ev, 0, 115200, 0, 0, &out) == 0);
    CHECK(out.count == 0);
}

static void test_samsung(int baud, int jitter, int tol)
{
    printf("samsung @ %d baud, jitter %d\n", baud, jitter);
    IrTiming sig, out;
    samsung_encode(&sig, 0x07, 0x02);
    int n = simulate(&sig, 38000, baud, 5000, jitter, 1);
    CHECK(n > 0);
    int bursts = ir_capture_reconstruct(g_ev, n, baud, 0, 0, &out);
    CHECK(bursts == (sig.count + 1) / 2);
    CHECK(matches(&out, &sig, tol));
}

static void test_sony(void)
{
    printf("sony12 @ 115200\n");
    IrTiming sig, out;
    sony_encode(&sig, 12, 1, 0x15);
    int n = simulate(&sig, 40000, 115200, 0, 0, 1);
    ir_capture_reconstruct(g_ev, n, 115200, 0, 0, &out);
    CHECK(matches(&out, &sig, 70));
}

static void test_rc5(void)
{
    printf("rc5 @ 115200\n");
    IrTiming sig, out;
    rc5_encode(&sig, 0x00, 0x0C, 1);
    int n = simulate(&sig, 36000, 115200, 0, 0, 1);
    ir_capture_reconstruct(g_ev, n, 115200, 0, 0, &out);
    CHECK(matches(&out, &sig, 70));
}

/* Two frames 40 ms apart: only the first is returned, both are counted. */
static void test_end_gap(void)
{
    printf("end gap\n");
    IrTiming sig, out;
    samsung_encode(&sig, 0x07, 0x02);
    int n1 = simulate(&sig, 38000, 115200, 0, 0, 1);
    unsigned int shift = g_ev[n1 - 1].t_us + 40000;
    static IrRxEvent copy[MAX_EVENTS];
    memcpy(copy, g_ev, sizeof(IrRxEvent) * (size_t)n1);
    for (int i = 0; i < n1; i++) {
        copy[n1 + i] = g_ev[i];
        copy[n1 + i].t_us += shift;
    }
    int bursts = ir_capture_reconstruct(copy, n1 * 2, 115200, 0, 0, &out);
    CHECK(bursts == (sig.count + 1) / 2 * 2);
    CHECK(matches(&out, &sig, 70));
}

static void test_errors(void)
{
    printf("error counts\n");
    IrRxEvent ev[3] = { { 0, 0x100 }, { 10, 0x900 }, { 20, 0x55 } };
    int c[4];
    ir_capture_error_counts(ev, 3, c);
    CHECK(c[0] == 2 && c[1] == 0 && c[2] == 0 && c[3] == 1);
}

/* Receiver distortion: marks get `d` us longer, spaces `d` shorter. */
static void distort(IrTiming *t, int d)
{
    for (int i = 0; i < t->count; i++)
        t->us[i] += i % 2 == 0 ? d : -d;
}

/* Encode one signal of any protocol (address/command already in range). */
static void encode(IrTiming *t, IrProtocol p, unsigned int a, unsigned int c, int toggle)
{
    switch (p) {
    case PROTO_SAMSUNG32: samsung_encode(t, (unsigned char)a, (unsigned char)c); break;
    case PROTO_NEC:       nec_encode(t, (unsigned char)a, (unsigned char)c); break;
    case PROTO_NECX:      necx_encode(t, a, (unsigned char)c); break;
    case PROTO_SONY12:    sony_encode(t, 12, a, (unsigned char)c); break;
    case PROTO_SONY15:    sony_encode(t, 15, a, (unsigned char)c); break;
    case PROTO_SONY20:    sony_encode(t, 20, a, (unsigned char)c); break;
    case PROTO_RC5:       rc5_encode(t, (unsigned char)a, (unsigned char)c, toggle); break;
    case PROTO_RC6:       rc6_encode(t, (unsigned char)a, (unsigned char)c, toggle); break;
    default:              t->count = 0; break;
    }
}

static int carrier_of(IrProtocol p)
{
    return p == PROTO_RC5 || p == PROTO_RC6 ? 36000 :
           p == PROTO_SONY12 || p == PROTO_SONY15 || p == PROTO_SONY20 ? 40000 : 38000;
}

static int decodes_to(const IrTiming *t, IrProtocol p, unsigned int a, unsigned int c, int toggle)
{
    IrDecoded d;
    if (!ir_decode(t, &d))
        return 0;
    int ok = d.protocol == p && d.address == a && d.command == c;
    if (p == PROTO_RC5 || p == PROTO_RC6)
        ok = ok && d.toggle == toggle;
    if (!ok)
        printf("  got %s 0x%X 0x%X t%d\n", ir_protocol_info(d.protocol)->name, d.address, d.command, d.toggle);
    return ok;
}

static void test_decode_roundtrip(void)
{
    printf("decode round trip (all protocols, distortion -120..+150 us)\n");
    static const IrProtocol protos[] = {
        PROTO_SAMSUNG32, PROTO_NEC, PROTO_NECX, PROTO_SONY12, PROTO_SONY15,
        PROTO_SONY20, PROTO_RC5, PROTO_RC6,
    };
    static const int dists[] = { 0, -120, 150 };
    int failures = 0, total = 0;
    for (size_t k = 0; k < sizeof(protos) / sizeof(protos[0]); k++) {
        IrProtocol p = protos[k];
        const IrProtocolInfo *info = ir_protocol_info(p);
        unsigned int amax = info->max_address, cmax = info->max_command;
        for (unsigned int a = 0; a <= amax; a += amax / 7 + 1) {
            for (unsigned int c = 0; c <= cmax; c += cmax / 9 + 1) {
                /* NECX: an address whose high byte is ~low would read back as NEC. */
                if (p == PROTO_NECX && (unsigned char)~(a & 0xFF) == (a >> 8))
                    continue;
                for (int toggle = 0; toggle < 2; toggle++) {
                    for (size_t di = 0; di < sizeof(dists) / sizeof(dists[0]); di++) {
                        IrTiming t;
                        encode(&t, p, a, c, toggle);
                        distort(&t, dists[di]);
                        total++;
                        if (!decodes_to(&t, p, a, c, toggle)) {
                            if (failures++ < 5)
                                printf("  FAIL %s a 0x%X c 0x%X t%d d%d\n", info->name, a, c, toggle, dists[di]);
                        }
                    }
                }
            }
        }
    }
    printf("  %d signals\n", total);
    CHECK(failures == 0);
}

/* Encoder -> simulated UART receiver -> reconstruction -> decoder. */
static void test_decode_through_capture(void)
{
    printf("decode through simulated capture\n");
    static const struct { IrProtocol p; unsigned int a, c; } cases[] = {
        { PROTO_SAMSUNG32, 0x07, 0x02 }, { PROTO_NEC, 0x04, 0x08 }, { PROTO_NECX, 0x1234, 0x56 },
        { PROTO_SONY12, 1, 0x15 }, { PROTO_SONY15, 0x97, 0x2A }, { PROTO_SONY20, 0x1A3A, 0x7F },
        { PROTO_RC5, 0x00, 0x0C }, { PROTO_RC5, 0x1F, 0x7F }, { PROTO_RC6, 0x00, 0x0C },
        { PROTO_RC6, 0xFF, 0xA5 },
    };
    static const int bauds[] = { 115200, 230400, 460800 };
    for (size_t b = 0; b < sizeof(bauds) / sizeof(bauds[0]); b++) {
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            IrTiming sig, out;
            encode(&sig, cases[i].p, cases[i].a, cases[i].c, 1);
            int n = simulate(&sig, carrier_of(cases[i].p), bauds[b], 1000, 20, (unsigned int)i);
            ir_capture_reconstruct(g_ev, n, bauds[b], 0, 0, &out);
            int ok = decodes_to(&out, cases[i].p, cases[i].a, cases[i].c, 1);
            if (!ok)
                printf("  FAIL %s @ %d\n", ir_protocol_info(cases[i].p)->name, bauds[b]);
            CHECK(ok);
        }
    }
}

static void test_decode_rejects(void)
{
    printf("decode rejects\n");
    IrTiming t;
    IrDecoded d;
    nec_encode_repeat(&t);
    CHECK(!ir_decode(&t, &d) && d.protocol == PROTO_NONE);

    ir_timing_clear(&t);
    CHECK(!ir_decode(&t, &d));

    /* Samsung with a broken command checksum. */
    samsung_encode(&t, 0x07, 0x02);
    t.us[2 + 24 * 2 + 1] = t.us[2 + 24 * 2 + 1] > 1000 ? 560 : 1690;
    CHECK(!ir_decode(&t, &d));

    /* Truncated frames. */
    samsung_encode(&t, 0x07, 0x02);
    t.count = 40;
    CHECK(!ir_decode(&t, &d));
    sony_encode(&t, 12, 1, 0x15);
    t.count -= 2;
    CHECK(!ir_decode(&t, &d));

    /* Arbitrary raw pattern. */
    ir_timing_clear(&t);
    for (int i = 0; i < 31; i++)
        ir_timing_add(&t, i % 2 == 0, 300 + 137 * (i % 5));
    CHECK(!ir_decode(&t, &d));
}

/* Glitch, then a Samsung frame, then a repeat: learn picks the frame. */
static void test_learn_pick(void)
{
    printf("learn picks the decodable frame\n");
    static IrRxEvent ev[MAX_EVENTS];
    IrTiming sig, out;
    IrDecoded d;
    int n = 0;
    ev[n].t_us = 100; ev[n++].data = 0;
    ev[n].t_us = 180; ev[n++].data = 0;
    samsung_encode(&sig, 0x07, 0x02);
    for (int rep = 0; rep < 2; rep++) {
        int m = simulate(&sig, 38000, 115200, 50000 + (unsigned int)rep * 108000, 0, 3);
        memcpy(ev + n, g_ev, sizeof(IrRxEvent) * (size_t)m);
        n += m;
    }
    CHECK(ir_capture_learn(ev, n, 115200, &out, &d) == 1);
    CHECK(d.protocol == PROTO_SAMSUNG32 && d.address == 0x07 && d.command == 0x02);
    CHECK(out.count == sig.count);

    /* Unknown pattern: kept as raw, glitch skipped. */
    ir_timing_clear(&sig);
    for (int i = 0; i < 15; i++)
        ir_timing_add(&sig, i % 2 == 0, 700 + 300 * (i % 3));
    n = 0;
    ev[n].t_us = 100; ev[n++].data = 0;
    int m = simulate(&sig, 38000, 115200, 30000, 0, 3);
    memcpy(ev + n, g_ev, sizeof(IrRxEvent) * (size_t)m);
    n += m;
    CHECK(ir_capture_learn(ev, n, 115200, &out, &d) == 0);
    CHECK(d.protocol == PROTO_NONE);
    CHECK(matches(&out, &sig, 70));

    CHECK(ir_capture_learn(ev, 0, 115200, &out, &d) == 0 && out.count == 0);
}

static void test_predict_byte(void)
{
    printf("predict byte\n");
    /* 38 kHz at 115200: pulses at 26.3, 52.6 us -> bits 3 and 6 (data 2, 5). */
    CHECK(ir_capture_predict_byte(1e6 / 38000, 115200) == (0xFFu & ~0x04u & ~0x20u));
    /* One pulse per byte at a high baud: all data bits stay 1. */
    CHECK(ir_capture_predict_byte(1e6 / 38000, 460800) == 0xFF);
}

static void test_carrier(void)
{
    printf("carrier estimate\n");
    static const int carriers[] = { 30000, 33000, 36000, 37900, 38000, 40000, 455000 / 10, 56000 };
    static const int bauds[] = { 115200, 230400 };
    IrTiming sig;
    samsung_encode(&sig, 0x07, 0x02);
    for (size_t b = 0; b < sizeof(bauds) / sizeof(bauds[0]); b++) {
        for (size_t i = 0; i < sizeof(carriers) / sizeof(carriers[0]); i++) {
            int n = simulate(&sig, carriers[i], bauds[b], 1000, 0, 1);
            int est = ir_capture_estimate_carrier(g_ev, n, bauds[b]);
            int ok = abs(est - carriers[i]) <= carriers[i] / 100;
            if (!ok)
                printf("  carrier %d @ %d: estimated %d\n", carriers[i], bauds[b], est);
            CHECK(ok);
        }
    }
    /* Jitter of a few us is averaged out. */
    int n = simulate(&sig, 36000, 115200, 1000, 3, 7);
    int est = ir_capture_estimate_carrier(g_ev, n, 115200);
    CHECK(abs(est - 36000) <= 500);

    /* Too few events, or driver-style timestamps (all equal per chunk). */
    CHECK(ir_capture_estimate_carrier(g_ev, 5, 115200) == 0);
    static IrRxEvent chunked[64];
    for (int k = 0; k < 64; k++) {
        chunked[k].t_us = (unsigned int)(k / 16) * 2000;
        chunked[k].data = 0;
    }
    CHECK(ir_capture_estimate_carrier(chunked, 64, 115200) == 0);
}

int main(void)
{
    test_byte_us();
    test_empty();
    test_samsung(115200, 0, 70);
    test_samsung(115200, 30, 90);
    test_samsung(230400, 0, 50);
    test_samsung(38400, 0, 200);
    test_sony();
    test_rc5();
    test_end_gap();
    test_errors();
    test_decode_roundtrip();
    test_decode_through_capture();
    test_decode_rejects();
    test_learn_pick();
    test_predict_byte();
    test_carrier();
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
