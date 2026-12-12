#ifndef BEAMPSP_UI_UI_H
#define BEAMPSP_UI_UI_H

#include "../storage/library.h"

/*
 * Main UI loop: remote list -> button list -> send.
 * Returns when the user exits or *running becomes 0.
 */
void ui_run(Library *lib, volatile int *running);

/*
 * Called from the power callback after the PSP woke up from sleep: the UI
 * reopens the IR port on its own thread (the UART lost its configuration).
 */
void ui_notify_resume(void);

#endif
