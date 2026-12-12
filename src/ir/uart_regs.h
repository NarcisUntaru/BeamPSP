#ifndef BEAMPSP_IR_UART_REGS_H
#define BEAMPSP_IR_UART_REGS_H

/*
 * PL011-style UART behind the PSP-1000 IrDA port (kernel address space,
 * only usable from code run through kuKernelCall).
 */
#define UART_BASE     0xBE540000
#define UART_DR       0x00  /* data: bits 0-7 byte, 8-11 FE/PE/BE/OE */
#define UART_FR       0x18  /* flags: bit 3 = busy, bit 4 = RX FIFO empty */
#define UART_ILPR     0x20  /* IrDA low-power divisor */
#define UART_IBRD     0x24  /* integer baud divisor */
#define UART_FBRD     0x28  /* fractional baud divisor (1/64) */
#define UART_LCR_H    0x2C  /* line control, rewrite to latch divisors */
#define UART_CR       0x30  /* control: bit 0 = enable */
#define UART_IMSC     0x38  /* interrupt mask */
#define UART_ICR      0x44  /* interrupt clear */
#define UART_CR_SIRLP 0x04  /* CR: IrDA SIR low-power mode */
#define UART_FR_BUSY  0x08
#define UART_FR_RXFE  0x10
#define UART_CLOCK    24000000

/* Free-running 1 MHz system timer (what sceKernelGetSystemTimeLow reads). */
#define SYSTIMER_ADDR 0xBC600000

#endif
