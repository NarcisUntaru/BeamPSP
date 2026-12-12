#include "rc6.h"

#define T 444

static void add_bit(IrTiming *t, int one, int units)
{
    ir_timing_add(t, one, T * units);
    ir_timing_add(t, !one, T * units);
}

void rc6_encode(IrTiming *t, unsigned char address, unsigned char command, int toggle)
{
    ir_timing_clear(t);
    ir_timing_add(t, 1, 6 * T);   /* leader */
    ir_timing_add(t, 0, 2 * T);
    add_bit(t, 1, 1);             /* start */
    add_bit(t, 0, 1);             /* mode 000 */
    add_bit(t, 0, 1);
    add_bit(t, 0, 1);
    add_bit(t, toggle & 1, 2);    /* trailer / toggle, double length */
    for (int i = 7; i >= 0; i--)
        add_bit(t, (address >> i) & 1, 1);
    for (int i = 7; i >= 0; i--)
        add_bit(t, (command >> i) & 1, 1);

    /* A trailing space is just silence: drop it so the frame ends with a mark. */
    if (t->count % 2 == 0)
        t->count--;
}
