#ifndef BEAMPSP_IR_ENCODERS_NEC_H
#define BEAMPSP_IR_ENCODERS_NEC_H

#include "../timing.h"

/* NEC frames and repeat codes are sent every 108 ms. */
#define NEC_FRAME_PERIOD_US 108000

/*
 * NEC (38 kHz): 9000 mark / 4500 space header, 32 bits LSB first:
 * address, ~address, command, ~command; 563 us stop mark.
 */
void nec_encode(IrTiming *t, unsigned char address, unsigned char command);

/*
 * NEC extended: 16-bit address sent as low byte, high byte (no inverted
 * address), then command, ~command.
 */
void necx_encode(IrTiming *t, unsigned int address, unsigned char command);

/* Repeat code sent while a key is held: 9000 mark, 2250 space, 563 mark. */
void nec_encode_repeat(IrTiming *t);

#endif
