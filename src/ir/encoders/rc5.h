#ifndef BEAMPSP_IR_ENCODERS_RC5_H
#define BEAMPSP_IR_ENCODERS_RC5_H

#include "../timing.h"

/* RC5 frames are repeated every 113.778 ms (64 bit times). */
#define RC5_FRAME_PERIOD_US 113778

/*
 * Philips RC5 (36 kHz), Manchester coded, 889 us half-bits. 14 bits MSB
 * first: start (1), field (inverted command bit 6), toggle, 5 address
 * bits, 6 command bits. A one is space then mark, a zero mark then space.
 * The leading space of the first start bit is not sent.
 * toggle: flip it on every new key press, keep it while a key is held.
 */
void rc5_encode(IrTiming *t, unsigned char address, unsigned char command, int toggle);

#endif
