#ifndef BEAMPSP_IR_MODULATOR_H
#define BEAMPSP_IR_MODULATOR_H

#include "timing.h"

/*
 * Turns mark/space timings into IrDA SIR bytes that mimic a carrier.
 *
 * In SIR each 0 bit is a light pulse. A UART frame is 10 bits (start 0,
 * 8 data bits LSB first, stop 1), so byte 0x55 gives pulses on bits
 * 0,2,4,6,8 and the next start bit lands on bit 10: an even pulse train
 * at baud/2. With baud = 2 * carrier, one byte = 5 carrier periods.
 * Spaces use 0xFF (only the start bit pulses, far below the carrier band).
 */
#define MOD_MARK_BYTE  0x55
#define MOD_SPACE_BYTE 0xFF

/* UART baud rate needed for a given carrier frequency. */
static inline int modulator_baud_for_carrier(int carrier_hz)
{
    return carrier_hz * 2;
}

/*
 * Write the bytes for `t` into `out` (at most `max`). Durations are rounded
 * cumulatively so the total length stays accurate. `trailing_space_us`
 * appends silence (as space bytes) after the last mark.
 * Returns the number of bytes written.
 */
int modulator_encode(const IrTiming *t, int carrier_hz, int trailing_space_us,
                     unsigned char *out, int max);

#endif
