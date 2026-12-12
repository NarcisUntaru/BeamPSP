#ifndef BEAMPSP_UI_OSK_H
#define BEAMPSP_UI_OSK_H

/*
 * One-line text input with the system on-screen keyboard. Takes over the
 * screen while open; the caller redraws its own screen afterwards.
 * Non-ASCII characters are dropped. Returns 1 if confirmed, 0 if cancelled
 * or the keyboard could not start.
 */
int osk_input(const char *title, const char *initial, char *out, int size,
              volatile int *running);

#endif
