#ifndef BEAMPSP_IR_IRDA_H
#define BEAMPSP_IR_IRDA_H

/*
 * Raw access to the PSP-1000 IrDA port through the "irda0:" IO device.
 * The port is a PL011-style UART in IrDA SIR mode: every 0 bit (including
 * the start bit) is sent as a short light pulse, 1 bits send nothing.
 *
 * irda0: ioctls (reverse engineered from sceIrDA_Driver on 6.61):
 */
#define IRDA_IOCTL_SET_BAUD     0x05010001 /* in: int, 9600..115200 only   */
#define IRDA_IOCTL_GET_RX_COUNT 0x05020002 /* out: int, bytes received     */
#define IRDA_IOCTL_GET_TX_FREE  0x05020005 /* out: int, free TX buffer     */
#define IRDA_IOCTL_FLUSH_RX     0x05000004
#define IRDA_IOCTL_ABORT_TX     0x05000007

/* Load the IrDA driver and open irda0:. Returns the fd or < 0. */
int irda_open(void);
void irda_close(void);
int irda_is_open(void);

/* Standard baud rate through the driver (9600..115200). */
int irda_set_baud(int baud);

/*
 * Any baud rate, by writing the UART divisor registers directly
 * (kernel call through ARK's kubridge). Returns 0 or < 0.
 */
int irda_set_custom_baud(int baud);

/*
 * IR pulse width presets (see irda.c). Index 0 is the firmware default.
 * irda_set_pulse applies immediately if the port is tuned.
 */
int irda_pulse_count(void);
const char *irda_pulse_name(int index);
int irda_pulse(void);
int irda_set_pulse(int index);

/* Free space in the driver's TX buffer, or < 0. */
int irda_tx_free(void);

/* Write all bytes, waiting for buffer space as needed. Returns len or < 0. */
int irda_write_all(const void *data, int len);

/* Block until the driver's TX buffer has drained (with a timeout). */
void irda_wait_tx_done(void);

#endif
