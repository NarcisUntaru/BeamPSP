#include "decode.h"

#include <string.h>

/* `us` is within `pct` percent of `want`, or within 150 us for short ones. */
static int near(int us, int want, int pct)
{
    int tol = want * pct / 100;
    if (tol < 150)
        tol = 150;
    return us >= want - tol && us <= want + tol;
}

/*
 * NEC / Samsung: header, 32 bits as mark + short/long space (LSB first),
 * stop mark. Fills 4 bytes.
 */
static int pulse_distance(const IrTiming *t, int hdr_mark, int hdr_space, unsigned char b[4])
{
    if (t->count < 2 + 64 + 1)
        return 0;
    if (!near(t->us[0], hdr_mark, 20) || !near(t->us[1], hdr_space, 20))
        return 0;
    memset(b, 0, 4);
    for (int i = 0; i < 32; i++) {
        int mark = t->us[2 + i * 2];
        int space = t->us[3 + i * 2];
        if (mark < 250 || mark > 1000)
            return 0;
        if (space >= 1100 && space <= 2500)
            b[i / 8] |= (unsigned char)(1u << (i % 8));
        else if (space < 200 || space >= 1100)
            return 0;
    }
    int stop = t->us[2 + 64];
    return stop >= 250 && stop <= 1000;
}

static int decode_samsung(const IrTiming *t, IrDecoded *out)
{
    unsigned char b[4];
    if (!pulse_distance(t, 4500, 4500, b))
        return 0;
    if (b[0] != b[1] || (unsigned char)~b[2] != b[3])
        return 0;
    out->protocol = PROTO_SAMSUNG32;
    out->address = b[0];
    out->command = b[2];
    return 1;
}

static int decode_nec(const IrTiming *t, IrDecoded *out)
{
    unsigned char b[4];
    if (!pulse_distance(t, 9000, 4500, b))
        return 0;
    if ((unsigned char)~b[2] != b[3])
        return 0;
    if ((unsigned char)~b[0] == b[1]) {
        out->protocol = PROTO_NEC;
        out->address = b[0];
    } else {
        out->protocol = PROTO_NECX;
        out->address = b[0] | (unsigned int)b[1] << 8;
    }
    out->command = b[2];
    return 1;
}

/* Sony: 2400 header mark, then (600 space, 600/1200 mark) per bit, LSB first. */
static int decode_sony(const IrTiming *t, IrDecoded *out)
{
    if (t->count < 3 || t->count % 2 == 0 || !near(t->us[0], 2400, 20))
        return 0;
    int bits = (t->count - 1) / 2;
    if (bits != 12 && bits != 15 && bits != 20)
        return 0;
    unsigned int value = 0;
    for (int i = 0; i < bits; i++) {
        int space = t->us[1 + i * 2];
        int mark = t->us[2 + i * 2];
        if (space < 300 || space > 900)
            return 0;
        if (mark >= 900 && mark <= 1600)
            value |= 1u << i;
        else if (mark < 300 || mark >= 900)
            return 0;
    }
    out->protocol = bits == 12 ? PROTO_SONY12 : bits == 15 ? PROTO_SONY15 : PROTO_SONY20;
    out->command = value & 0x7F;
    out->address = value >> 7;
    return 1;
}

/*
 * Expand durations into levels (1 = mark) of `unit` us each, starting at
 * duration `from`. Returns the number of levels or -1 if a duration is not
 * close to a whole number (1..max_units) of units.
 */
static int to_levels(const IrTiming *t, int from, int unit, int max_units,
                     unsigned char *levels, int max_levels)
{
    int n = 0;
    for (int i = from; i < t->count; i++) {
        int units = (t->us[i] + unit / 2) / unit;
        if (units < 1 || units > max_units)
            return -1;
        int err = t->us[i] - units * unit;
        if (err < 0)
            err = -err;
        if (err > unit * 2 / 5)
            return -1;
        for (int k = 0; k < units; k++) {
            if (n >= max_levels)
                return -1;
            levels[n++] = (unsigned char)(i % 2 == 0);
        }
    }
    return n;
}

/* RC5: 14 Manchester bits of 2 x 889 us; a 1 is space then mark. */
static int decode_rc5(const IrTiming *t, IrDecoded *out)
{
    unsigned char lv[32];
    lv[0] = 0; /* the start bit's leading space is invisible */
    int n = to_levels(t, 0, 889, 2, lv + 1, 31);
    if (n < 0)
        return 0;
    n++;
    if (n == 27)
        lv[n++] = 0; /* trailing space of a final 0 bit */
    if (n != 28)
        return 0;
    unsigned int bits = 0;
    for (int i = 0; i < 14; i++) {
        int a = lv[i * 2], b = lv[i * 2 + 1];
        if (a == b)
            return 0;
        bits = bits << 1 | (unsigned int)b;
    }
    if (!(bits & 0x2000))
        return 0;
    int field = (bits >> 12) & 1;
    out->protocol = PROTO_RC5;
    out->toggle = (bits >> 11) & 1;
    out->address = (bits >> 6) & 0x1F;
    out->command = (bits & 0x3F) | (field ? 0 : 0x40);
    return 1;
}

/*
 * RC6 mode 0: 6T leader mark, 2T space, start bit 1, 3 mode bits, a
 * double-length toggle bit, 8 address and 8 command bits (T = 444 us).
 * A 1 is mark then space.
 */
static int decode_rc6(const IrTiming *t, IrDecoded *out)
{
    if (t->count < 3 || !near(t->us[0], 6 * 444, 20) || !near(t->us[1], 2 * 444, 25))
        return 0;
    unsigned char lv[48];
    int n = to_levels(t, 2, 444, 3, lv, 48);
    if (n < 0)
        return 0;
    /* Durations from index 2 start with a mark: to_levels used i % 2. */
    if (n == 43)
        lv[n++] = 0;
    if (n != 44)
        return 0;

    int pos = 0;
    unsigned int bits = 0;
    for (int i = 0; i < 21; i++) {
        int len = i == 4 ? 2 : 1;
        int a = lv[pos], b = lv[pos + len];
        for (int k = 1; k < len; k++)
            if (lv[pos + k] != a || lv[pos + len + k] != b)
                return 0;
        if (a == b)
            return 0;
        bits = bits << 1 | (unsigned int)a;
        pos += len * 2;
    }
    /* start(1) mode(3) toggle(1) address(8) command(8) */
    if (!((bits >> 20) & 1) || ((bits >> 17) & 7) != 0)
        return 0;
    out->protocol = PROTO_RC6;
    out->toggle = (bits >> 16) & 1;
    out->address = (bits >> 8) & 0xFF;
    out->command = bits & 0xFF;
    return 1;
}

int ir_decode(const IrTiming *t, IrDecoded *out)
{
    memset(out, 0, sizeof(*out));
    out->protocol = PROTO_NONE;
    /* RC6 before Sony: its 2664 us leader is close to Sony's 2400 us header. */
    if (decode_samsung(t, out) || decode_nec(t, out) || decode_rc6(t, out) ||
        decode_sony(t, out) || decode_rc5(t, out))
        return 1;
    memset(out, 0, sizeof(*out));
    out->protocol = PROTO_NONE;
    return 0;
}
