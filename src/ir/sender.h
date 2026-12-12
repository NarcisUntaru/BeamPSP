#ifndef BEAMPSP_IR_SENDER_H
#define BEAMPSP_IR_SENDER_H

#include "../storage/remote.h"

/* High level: encode a remote button and send it through irda0:. */

#define IR_SEND_OK           0
#define IR_SEND_UNSUPPORTED -1  /* protocol has no encoder yet */
#define IR_SEND_NOT_OPEN    -2  /* irda0: is not open */
#define IR_SEND_TOO_LONG    -3  /* signal does not fit the TX buffer */
#define IR_SEND_IO_ERROR    -4  /* write to irda0: failed */

typedef struct {
    int carrier_hz;
    int frames;        /* frames sent so far, initial + held repeats */
    int bytes;
    unsigned int ms;   /* wall time of the whole send (set by finish) */
    int io_result;     /* last irda_write_all result */
} IrSendInfo;

/*
 * A press is start -> continue (0+ times, while the button is held) ->
 * finish. start queues the button's initial frames, continue queues one
 * repeat frame (blocks only while the TX buffer is full, so calling it in
 * a loop gives a gapless stream), finish waits until everything is sent.
 */
int ir_send_start(const Remote *r, const RemoteButton *b, IrSendInfo *info);
int ir_send_continue(IrSendInfo *info);
int ir_send_finish(IrSendInfo *info);

/* Single press: start + finish. */
int ir_send_button(const Remote *r, const RemoteButton *b, IrSendInfo *info);

/*
 * Global send options (from the settings): extra repeat frames added to
 * every press, and a carrier that overrides the remote's (0 = the remote's).
 */
void ir_send_set_options(int extra_repeats, int carrier_hz);

/* Short English description of an IR_SEND_* code. */
const char *ir_send_error_text(int code);

#endif
