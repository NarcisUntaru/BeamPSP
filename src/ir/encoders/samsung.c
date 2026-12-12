#include "samsung.h"

#define HDR_MARK   4500
#define HDR_SPACE  4500
#define BIT_MARK   560
#define ONE_SPACE  1690
#define ZERO_SPACE 560

static void add_byte(IrTiming *t, unsigned char b)
{
    for (int i = 0; i < 8; i++) {
        ir_timing_add(t, 1, BIT_MARK);
        ir_timing_add(t, 0, (b >> i) & 1 ? ONE_SPACE : ZERO_SPACE);
    }
}

void samsung_encode(IrTiming *t, unsigned char address, unsigned char command)
{
    ir_timing_clear(t);
    ir_timing_add(t, 1, HDR_MARK);
    ir_timing_add(t, 0, HDR_SPACE);
    add_byte(t, address);
    add_byte(t, address);
    add_byte(t, command);
    add_byte(t, (unsigned char)~command);
    ir_timing_add(t, 1, BIT_MARK);
}
