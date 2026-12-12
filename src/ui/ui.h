#ifndef BEAMPSP_UI_UI_H
#define BEAMPSP_UI_UI_H

#include "../storage/library.h"

/*
 * Main UI loop: remote list -> button list -> send.
 * Returns when the user exits or *running becomes 0.
 */
void ui_run(Library *lib, volatile int *running);

/*
 * Called from the power callback with the PSP_POWER_CB_* flags. The IrDA
 * driver blocks sleep while irda0: is open, so the UI closes the port when
 * the power switch is pushed and reopens it after resume (on its own thread).
 */
void ui_notify_power(int info);

#endif
