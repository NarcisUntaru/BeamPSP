#ifndef BEAMPSP_IR_ENCODE_H
#define BEAMPSP_IR_ENCODE_H

#include "timing.h"
#include "../storage/remote.h"

/* Silence added after a raw signal that ends with a mark. */
#define RAW_MIN_GAP_US 40000

/*
 * A button as signals: the first frame of a press and the frame repeated
 * while the key is held, each ending with a mark, plus the time from the
 * start of each frame to the start of the next one.
 */
typedef struct {
    IrTiming first;
    IrTiming repeat;
    int first_period_us;
    int repeat_period_us;
} IrFrames;

/*
 * Encode a remote button (protocol dispatch, no PSP dependencies).
 * toggle: RC5/RC6 toggle bit for this key press.
 * Returns 1, or 0 if the protocol is unsupported.
 */
int ir_encode_button(const Remote *r, const RemoteButton *b, int toggle, IrFrames *f);

#endif
