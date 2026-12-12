#ifndef BEAMPSP_IR_DECODE_H
#define BEAMPSP_IR_DECODE_H

#include "protocol.h"
#include "timing.h"

/*
 * Protocol detection for learned signals: the reverse of the encoders.
 * Timings from a real receiver are off by tens of microseconds (marks get
 * longer, spaces shorter), so every match uses generous tolerances.
 */
typedef struct {
    IrProtocol protocol;    /* PROTO_NONE if not recognised */
    unsigned int address;
    unsigned int command;
    int toggle;             /* rc5 / rc6 only */
} IrDecoded;

/* Returns 1 and fills `out` if the signal matches a known protocol. */
int ir_decode(const IrTiming *t, IrDecoded *out);

#endif
