#ifndef BEAMPSP_STORAGE_LEARNED_H
#define BEAMPSP_STORAGE_LEARNED_H

#include "../ir/decode.h"
#include "../ir/timing.h"

/*
 * Buttons captured in learn mode are appended to one remote file
 * (remotes/learned.txt), named by the user or "Learned 01", "Learned 02",
 * ...; they can be renamed or moved to another remote file on a PC.
 */
#define LEARNED_FILE_NAME   "learned.txt"
#define LEARNED_RAW_CARRIER 38000  /* used when the carrier is unknown */

/*
 * Button value for the remote file: "samsung32 0x07 0x02" when decoded,
 * otherwise "raw <carrier> <durations>" (carrier 0 = 38 kHz). Returns the
 * length or -1 if it does not fit / there is nothing to save.
 */
int learned_format_value(char *out, int size, const IrDecoded *d, const IrTiming *t,
                         int carrier_hz);

/*
 * Make a typed name safe for the remote file: printable ASCII only, no
 * '=' / '#' / brackets, trimmed, at most REMOTE_NAME_MAX - 1 chars.
 * Returns the length (0 = nothing usable).
 */
int learned_clean_name(const char *in, char *out, int size);

/* Default name for the next learned button ("Learned NN"). */
void learned_next_name(const char *path, char *out, int size);

/*
 * Append a learned button to `path`, creating the file with a header if
 * needed. `name` NULL or empty = default name; a name already used gets a
 * " 2", " 3", ... suffix. The final name goes to `name_out`. Returns 0, or
 * -1 when the file cannot be written, -2 when the remote is full, -3 when
 * there is nothing to save.
 */
int learned_append(const char *path, const IrDecoded *d, const IrTiming *t, int carrier_hz,
                   const char *name, char *name_out, int name_size);

#endif
