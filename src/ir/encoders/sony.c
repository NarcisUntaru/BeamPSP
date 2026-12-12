#include "sony.h"

#define HDR_MARK  2400
#define ONE_MARK  1200
#define ZERO_MARK 600
#define SPACE     600

static void add_bits(IrTiming *t, unsigned int value, int count)
{
    for (int i = 0; i < count; i++) {
        ir_timing_add(t, 0, SPACE);
        ir_timing_add(t, 1, (value >> i) & 1 ? ONE_MARK : ZERO_MARK);
    }
}

void sony_encode(IrTiming *t, int bits, unsigned int address, unsigned char command)
{
    ir_timing_clear(t);
    ir_timing_add(t, 1, HDR_MARK);
    add_bits(t, command, 7);
    add_bits(t, address, bits - 7);
}
