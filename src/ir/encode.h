#ifndef BEAMPSP_IR_ENCODE_H
#define BEAMPSP_IR_ENCODE_H

#include "timing.h"
#include "../storage/remote.h"

/* Silence added after a raw signal when it is repeated. */
#define RAW_MIN_GAP_US 40000

/*
 * Encode a remote button into its first frame and the frame repeated while
 * the key is held (protocol dispatch, no PSP dependencies).
 * toggle: RC5/RC6 toggle bit for this key press.
 * Returns the frame period in us (start to start), or 0 if unsupported.
 */
int ir_encode_button(const Remote *r, const RemoteButton *b, int toggle,
                     IrTiming *first, IrTiming *repeat);

#endif
