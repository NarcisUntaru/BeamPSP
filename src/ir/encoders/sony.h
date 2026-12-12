#ifndef BEAMPSP_IR_ENCODERS_SONY_H
#define BEAMPSP_IR_ENCODERS_SONY_H

#include "../timing.h"

/* SIRCS frames are repeated every 45 ms (start to start). */
#define SONY_FRAME_PERIOD_US 45000

/*
 * Sony SIRCS (40 kHz), pulse-width coded: 2400 mark / 600 space header,
 * then 7 command bits and 5, 8 or 13 address bits, LSB first. Each bit is
 * a 1200 (one) or 600 (zero) mark followed by a 600 space; the last space
 * is left out (the frame ends with a mark).
 * bits: 12, 15 or 20.
 */
void sony_encode(IrTiming *t, int bits, unsigned int address, unsigned char command);

#endif
