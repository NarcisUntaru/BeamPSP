#include "nec.h"

#define HDR_MARK     9000
#define HDR_SPACE    4500
#define RPT_SPACE    2250
#define BIT_MARK     563
#define ONE_SPACE    1688
#define ZERO_SPACE   563

static void add_byte(IrTiming *t, unsigned char b)
{
    for (int i = 0; i < 8; i++) {
        ir_timing_add(t, 1, BIT_MARK);
        ir_timing_add(t, 0, (b >> i) & 1 ? ONE_SPACE : ZERO_SPACE);
    }
}

static void encode_bytes(IrTiming *t, unsigned char b0, unsigned char b1,
                         unsigned char b2, unsigned char b3)
{
    ir_timing_clear(t);
    ir_timing_add(t, 1, HDR_MARK);
    ir_timing_add(t, 0, HDR_SPACE);
    add_byte(t, b0);
    add_byte(t, b1);
    add_byte(t, b2);
    add_byte(t, b3);
    ir_timing_add(t, 1, BIT_MARK);
}

void nec_encode(IrTiming *t, unsigned char address, unsigned char command)
{
    encode_bytes(t, address, (unsigned char)~address, command, (unsigned char)~command);
}

void necx_encode(IrTiming *t, unsigned int address, unsigned char command)
{
    encode_bytes(t, (unsigned char)(address & 0xFF), (unsigned char)(address >> 8),
                 command, (unsigned char)~command);
}

void nec_encode_repeat(IrTiming *t)
{
    ir_timing_clear(t);
    ir_timing_add(t, 1, HDR_MARK);
    ir_timing_add(t, 0, RPT_SPACE);
    ir_timing_add(t, 1, BIT_MARK);
}
