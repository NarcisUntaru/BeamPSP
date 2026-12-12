#include "modulator.h"

#include <psptypes.h>

int modulator_encode(const IrTiming *t, int carrier_hz, int trailing_space_us,
                     unsigned char *out, int max)
{
    /* One byte = 10 bits at baud = 2 * carrier -> 5 carrier periods. */
    const u64 byte_ns = 5ULL * 1000000000ULL / (u64)carrier_hz;
    u64 elapsed_ns = 0;
    int pos = 0;

    for (int i = 0; i <= t->count; i++) {
        int is_mark;
        int us;
        if (i < t->count) {
            is_mark = (i % 2) == 0;
            us = t->us[i];
        } else {
            is_mark = 0;
            us = trailing_space_us;
        }

        elapsed_ns += (u64)us * 1000;
        /* Byte boundary closest to the cumulative end time. */
        int end = (int)((elapsed_ns + byte_ns / 2) / byte_ns);
        unsigned char b = is_mark ? MOD_MARK_BYTE : MOD_SPACE_BYTE;
        while (pos < end && pos < max)
            out[pos++] = b;
    }
    return pos;
}
