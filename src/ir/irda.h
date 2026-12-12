#ifndef BEAMPSP_IR_IRDA_H
#define BEAMPSP_IR_IRDA_H

/*
 * Raw access to the PSP-1000 IrDA port through the "irda0:" IO device.
 * In IrDA SIR every 0 bit (including the start bit) is sent as a short
 * light pulse; 1 bits send nothing.
 */

/* Load the IrDA driver and open irda0:. Returns the fd or < 0. */
int irda_open(void);
void irda_close(void);
int irda_is_open(void);

/* Write raw bytes. Returns bytes written or < 0. */
int irda_write(const void *data, int len);

/* Read whatever bytes are pending. Returns bytes read or < 0. */
int irda_read(void *data, int len);

#endif
