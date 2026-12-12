#ifndef BEAMPSP_IR_ENCODERS_RC6_H
#define BEAMPSP_IR_ENCODERS_RC6_H

#include "../timing.h"

/* Repeat period used for RC6 frames. */
#define RC6_FRAME_PERIOD_US 107000

/*
 * Philips RC6 mode 0 (36 kHz), Manchester coded with t = 444 us:
 * leader 6t mark + 2t space, start bit (1), 3 mode bits (000), toggle
 * bit (double length, 2t + 2t), 8 address bits, 8 command bits, MSB first.
 * A one is mark then space, a zero space then mark (opposite of RC5).
 * toggle: flip it on every new key press, keep it while a key is held.
 */
void rc6_encode(IrTiming *t, unsigned char address, unsigned char command, int toggle);

#endif
