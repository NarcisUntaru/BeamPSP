#ifndef BEAMPSP_IR_CAPTURE_H
#define BEAMPSP_IR_CAPTURE_H

#include "decode.h"
#include "timing.h"

/*
 * IR learn, step 1: turning received UART bytes back into marks/spaces.
 *
 * In IrDA SIR mode every light pulse looks like a 0 bit to the receiver.
 * While a remote sends a mark (a burst of carrier pulses) the UART keeps
 * seeing start bits, so bytes arrive back to back; during a space nothing
 * arrives. The byte values are noise, only their arrival times matter.
 */

typedef struct {
    unsigned int t_us;  /* arrival time, relative to the capture start */
    unsigned int data;  /* UART DR: byte in bits 0-7, error flags in 8-11 */
} IrRxEvent;

#define IR_RX_ERR_FRAMING 0x100
#define IR_RX_ERR_PARITY  0x200
#define IR_RX_ERR_BREAK   0x400
#define IR_RX_ERR_OVERRUN 0x800

/* Duration of one UART character (start + 8 data + stop) in microseconds. */
int ir_capture_byte_us(int baud);

/*
 * Group events into bursts: two bytes belong to the same mark when they
 * arrive at most `max_gap_us` apart (0 = default for the baud rate).
 * Writes the mark/space durations of the first signal into `out` and
 * returns the number of bursts found in the whole capture.
 *
 * A byte is timestamped when it is complete, so the mark started about one
 * byte before the first timestamp and ended somewhere inside the last byte:
 * mark = last - first + byte/2, space = next first - last - byte/2.
 *
 * The signal stops at the first space longer than `end_gap_us` (0 = 20 ms).
 */
int ir_capture_reconstruct(const IrRxEvent *ev, int count, int baud,
                           int max_gap_us, int end_gap_us, IrTiming *out);

/*
 * Rebuild one signal starting at event *pos; it ends at a space longer
 * than `end_gap_us` or at the end of the capture. Advances *pos to the
 * next signal's first event and returns the number of bursts (marks).
 */
int ir_capture_signal(const IrRxEvent *ev, int count, int baud, int max_gap_us,
                      int end_gap_us, int *pos, IrTiming *out);

/*
 * Pick the signal to learn: the first one a protocol decoder recognises
 * (returns 1, `decoded` filled), else the first with at least 3 marks as a
 * raw signal (returns 0, decoded->protocol = PROTO_NONE, out->count may be 0).
 */
int ir_capture_learn(const IrRxEvent *ev, int count, int baud, IrTiming *out, IrDecoded *decoded);

/*
 * Estimate the remote's carrier from the byte timing (direct capture only).
 * Inside a mark a new byte starts on the first carrier pulse after the
 * previous byte ended, so consecutive bytes are m carrier periods apart,
 * m = ceil(byte_us / period). The interval is measured precisely; the byte
 * values (which data bits saw a pulse) pick m when several fit.
 * Returns the carrier in Hz (rounded to 100 Hz) or 0 if unknown.
 */
#define IR_CARRIER_MIN 30000
#define IR_CARRIER_MAX 60000
int ir_capture_estimate_carrier(const IrRxEvent *ev, int count, int baud);

/* Byte the UART would read for one start pulse plus pulses every period_us. */
unsigned int ir_capture_predict_byte(double period_us, int baud);

/* Count events carrying each UART error flag (out[0..3] = FE, PE, BE, OE). */
void ir_capture_error_counts(const IrRxEvent *ev, int count, int out[4]);

#endif
