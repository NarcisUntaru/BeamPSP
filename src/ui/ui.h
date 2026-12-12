#ifndef BEAMPSP_UI_UI_H
#define BEAMPSP_UI_UI_H

#include "../storage/library.h"

/*
 * Main UI loop: remote list -> button list -> send.
 * Returns when the user exits or *running becomes 0.
 */
void ui_run(Library *lib, volatile int *running);

#endif
