#ifndef BEAMPSP_DIAG_KMOD_H
#define BEAMPSP_DIAG_KMOD_H

#include <psptypes.h>

/*
 * Kernel module inspection through ARK's kubridge (read-only).
 * Used to find firmware functions that are not exported to user mode.
 */

/* Log every file in a directory (e.g. "flash0:/kd"). */
void kmod_log_dir(const char *path);

/*
 * Walk the kernel module list and look for an exported function by NID.
 * Logs all module names; logs full export tables for modules whose name
 * contains one of the (case-insensitive) substrings in `verbose_match`.
 * Returns the function's kernel address, or 0 if not found.
 */
u32 kmod_find_export(u32 nid, const char *const *verbose_match, int verbose_count);

#endif
