#ifndef BEAMPSP_STORAGE_LEARNED_H
#define BEAMPSP_STORAGE_LEARNED_H

#include "../ir/decode.h"
#include "../ir/timing.h"

/*
 * Buttons captured in learn mode are appended to one remote file
 * (remotes/learned.txt), named "Learned 01", "Learned 02", ...; they can
 * be renamed or moved to another remote file on a PC.
 */
#define LEARNED_FILE_NAME   "learned.txt"
#define LEARNED_RAW_CARRIER 38000  /* the IrDA receiver cannot measure it */

/*
 * Button value for the remote file: "samsung32 0x07 0x02" when decoded,
 * otherwise "raw 38000 <durations>". Returns the length or -1 if it does
 * not fit / there is nothing to save.
 */
int learned_format_value(char *out, int size, const IrDecoded *d, const IrTiming *t);

/*
 * Append a learned button to `path`, creating the file with a header if
 * needed. The chosen name goes to `name_out`. Returns 0, or -1 when the
 * file cannot be written, -2 when the remote is full, -3 when there is
 * nothing to save.
 */
int learned_append(const char *path, const IrDecoded *d, const IrTiming *t,
                   char *name_out, int name_size);

#endif
