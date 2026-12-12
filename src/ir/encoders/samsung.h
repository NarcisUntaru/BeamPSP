#ifndef BEAMPSP_IR_ENCODERS_SAMSUNG_H
#define BEAMPSP_IR_ENCODERS_SAMSUNG_H

#include "../timing.h"

/* Samsung32 frame period: frames are repeated every 108 ms. */
#define SAMSUNG_FRAME_PERIOD_US 108000

/*
 * Samsung32 (38 kHz): 4500 mark / 4500 space header, then 32 bits LSB
 * first: address, address, command, ~command; 560 us stop mark.
 * Most Samsung TVs use address 0x07.
 */
void samsung_encode(IrTiming *t, unsigned char address, unsigned char command);

#endif
