#ifndef BEAMPSP_IR_IRRX_H
#define BEAMPSP_IR_IRRX_H

#include "capture.h"

/*
 * Experimental IR receive (learn mode, step 7.1). Records the arrival time
 * of every byte the IrDA UART receives; see capture.h for why that is
 * enough to rebuild a remote's signal.
 */
typedef enum {
    IRRX_DRIVER,        /* read through irda0: (timestamps are coarse) */
    IRRX_DIRECT,        /* poll the UART FIFO in kernel mode */
    IRRX_DIRECT_NOIRQ,  /* same, with interrupts disabled */
    IRRX_MODE_COUNT
} IrRxMode;

#define IRRX_MAX_EVENTS 32768

typedef struct {
    IrRxMode mode;
    int baud;
    int duration_us;
    int count;              /* events stored */
    int dropped;            /* events that did not fit */
    int polls;              /* FIFO polls (direct) or ioctl loops (driver) */
    int timer_us;           /* capture length by the hardware timer */
    int systime_us;         /* same, by sceKernelGetSystemTimeLow */
    int errors[4];          /* FE, PE, BE, OE */
    int bursts;
    int result;             /* 0 or < 0 */
    IrTiming timing;        /* signal picked for learning (may be empty) */
    IrDecoded decoded;      /* its protocol, PROTO_NONE if unknown */
    int carrier_hz;         /* estimated from byte timing, 0 = unknown */
    const IrRxEvent *events;
} IrRxCapture;

const char *irrx_mode_name(IrRxMode mode);

/* Baud presets offered by the learn screen. */
int irrx_baud_count(void);
int irrx_baud(int index);

/*
 * Check that the hardware timer used by the direct modes runs at 1 MHz.
 * Returns 1 if usable (and logs the measurement).
 */
int irrx_timer_ok(void);

/* Capture for `duration_us`. Blocks; the screen is not updated meanwhile. */
int irrx_capture(IrRxMode mode, int baud, int duration_us, IrRxCapture *out);

/* Write the capture to `path` (format in irrx.c). Returns 0 or < 0. */
int irrx_save(const IrRxCapture *c, const char *path);

#endif
