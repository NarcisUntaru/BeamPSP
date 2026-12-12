/* Host unit tests for the learn-mode capture reconstruction. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ir/capture.h"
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
                        g_ev[n].t_us = (unsigned int)busy_until + j;
                        g_ev[n].data = 0x00;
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
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
