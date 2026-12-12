#include "rc5.h"

#define HALF_BIT 889

static void add_bit(IrTiming *t, int one)
{
    /* ir_timing_add merges equal neighbours and drops a leading space. */
    ir_timing_add(t, !one, HALF_BIT);
    ir_timing_add(t, one, HALF_BIT);
}

void rc5_encode(IrTiming *t, unsigned char address, unsigned char command, int toggle)
{
    ir_timing_clear(t);
    add_bit(t, 1);                       /* start */
    add_bit(t, !((command >> 6) & 1));   /* field: inverted command bit 6 */
    add_bit(t, toggle & 1);
    for (int i = 4; i >= 0; i--)
        add_bit(t, (address >> i) & 1);
    for (int i = 5; i >= 0; i--)
        add_bit(t, (command >> i) & 1);

    /* A trailing space is just silence: drop it so the frame ends with a mark. */
    if (t->count % 2 == 0)
        t->count--;
}
